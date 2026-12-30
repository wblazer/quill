#include "store.hpp"

#include <QDir>
#include <QDirListing>
#include <QFile>
#include <QFileInfo>
#include <QScopeGuard>
#include <QUuid>

#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {

constexpr auto bom = "\xef\xbb\xbf";

bool validName(const QString &name) {
  if (!name.endsWith(".md", Qt::CaseInsensitive) || !name.isValidUtf16())
    return false;
  for (const auto &part : name.split('/')) {
    if (part.isEmpty() || part.startsWith('.') || part.trimmed().isEmpty())
      return false;
    for (QChar ch : part)
      if (ch.category() == QChar::Other_Control)
        return false;
  }
  return true;
}

struct Note {
  int dir = -1;
  QByteArray name;

  Note(const QString &folder, const QString &relative, bool create = false) {
    if (!folder.startsWith('/') || folder.contains(QChar::Null) || !validName(relative))
      return;
    const int flags = O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC;
    dir = ::open("/", flags);
    auto parts = QDir(folder).filePath(relative).split('/', Qt::SkipEmptyParts);
    name = QFile::encodeName(parts.takeLast());
    auto firstNew = parts.size() - relative.count('/');
    for (qsizetype i = 0; dir >= 0 && i < parts.size(); ++i) {
      const auto part = QFile::encodeName(parts[i]);
      int next = openat(dir, part, flags);
      if (next < 0 && errno == ENOENT && create && i >= firstNew) {
        if (mkdirat(dir, part, 0700) == 0 || errno == EEXIST)
          next = openat(dir, part, flags);
      }
      ::close(dir);
      dir = next;
    }
  }

  Note(const Note &) = delete;
  ~Note() {
    if (dir >= 0)
      ::close(dir);
  }

  bool read(QFile &file) const {
    int fd = openat(dir, name, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0)
      return false;
    struct stat info;
    if (fstat(fd, &info) == 0 && S_ISREG(info.st_mode) &&
        file.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle))
      return true;
    ::close(fd);
    return false;
  }
};

bool matches(QFile &file, const QByteArray &snapshot) {
  return file.readAll() == snapshot && file.error() == QFileDevice::NoError;
}

QString normalize(QString text) { return text.replace("\r\n", "\n").replace('\r', '\n'); }

}

bool Store::fail(QString message) {
  error = message;
  return false;
}

bool Store::setFolder(QString absoluteDir) {
  QFileInfo info(absoluteDir);
  if (!absoluteDir.startsWith('/') || absoluteDir.contains(QChar::Null) ||
      !absoluteDir.isValidUtf16() || !info.isDir() || !info.isReadable() || !info.isExecutable())
    return fail("Choose a readable folder.");
  const auto resolved = info.canonicalFilePath();
  if (resolved.isEmpty())
    return fail("Cannot resolve this folder.");
  folder = resolved;
  path.clear();
  snapshot.clear();
  content.clear();
  error.clear();
  return true;
}

QStringList Store::list(QString absoluteDir) {
  QStringList names;
  if (!absoluteDir.startsWith('/') || absoluteDir.contains(QChar::Null) ||
      !absoluteDir.isValidUtf16())
    return names;
  QDir root(absoluteDir);
  using Flag = QDirListing::IteratorFlag;
  for (const auto &entry : QDirListing(root.path(), Flag::Recursive | Flag::FilesOnly)) {
    const auto name = root.relativeFilePath(entry.filePath());
    if (validName(name) && !entry.isSymLink() && entry.isFile())
      names.append(name);
  }
  names.sort(Qt::CaseInsensitive);
  return names;
}

bool Store::open(QString relativeName) {
  Note note(folder, relativeName);
  QFile file;
  if (!note.read(file))
    return fail("Cannot open this Markdown note.");
  auto bytes = file.readAll();
  if (file.error() != QFileDevice::NoError)
    return fail(file.errorString());
  if (!bytes.isValidUtf8() || bytes.contains('\0'))
    return fail("This note is not UTF-8 text.");
  content = normalize(QString::fromUtf8(bytes));
  newline = bytes.contains("\r\n")                          ? "\r\n"
            : bytes.contains('\r') && !bytes.contains('\n') ? "\r"
                                                            : "\n";
  snapshot = std::move(bytes);
  path = QDir(folder).filePath(relativeName);
  error.clear();
  return true;
}

bool Store::create(QString relativeName) {
  Note note(folder, relativeName, true);
  if (note.dir < 0)
    return fail("Choose a .md name inside this folder.");
  int fd = openat(note.dir, note.name, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
  if (fd < 0)
    return fail(errno == EEXIST ? "This note already exists." : "Cannot create this note.");
  ::close(fd);
  fsync(note.dir);
  path = QDir(folder).filePath(relativeName);
  content.clear();
  newline = "\n";
  snapshot.clear();
  error.clear();
  return true;
}

QString Store::text() const { return content; }

bool Store::changed() const {
  if (path.isEmpty())
    return false;
  Note note(folder, QDir(folder).relativeFilePath(path));
  QFile file;
  return !note.read(file) || !matches(file, snapshot);
}

bool Store::save(QString text) {
  if (path.isEmpty())
    return fail("Open a note first.");
  if (!text.isValidUtf16() || text.contains(QChar::Null))
    return fail("Cannot save invalid text.");

  Note note(folder, QDir(folder).relativeFilePath(path));
  QFile current;
  const auto conflict = "Note changed on disk. Not saved.";
  if (!note.read(current))
    return fail(conflict);
  if (flock(current.handle(), LOCK_EX | LOCK_NB) != 0)
    return fail("This note is busy. Try again.");
  if (!matches(current, snapshot))
    return fail(conflict);

  text = normalize(text);
  if (text == content) {
    error.clear();
    return true;
  }
  struct stat info;
  if (fstat(current.handle(), &info) != 0 || !(info.st_mode & 0222) ||
      faccessat(note.dir, note.name, W_OK, AT_SYMLINK_NOFOLLOW) != 0)
    return fail("This note is read-only.");

  QString encoded = text;
  if (newline != "\n")
    encoded.replace("\n", newline);
  auto bytes = encoded.toUtf8();
  if (snapshot.startsWith(bom))
    bytes.prepend(bom);

  auto tmp = ".quill-" + QUuid::createUuid().toByteArray(QUuid::Id128);
  int fd = openat(note.dir, tmp, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
  if (fd < 0)
    return fail("Cannot create a temporary file here.");
  auto cleanup = qScopeGuard([&] {
    ::close(fd);
    unlinkat(note.dir, tmp, 0);
  });
  QFile output;
  if (!output.open(fd, QIODevice::WriteOnly) || output.write(bytes) != bytes.size() ||
      !output.flush() || fchmod(fd, info.st_mode & 0777) != 0 || fsync(fd) != 0)
    return fail("Cannot write this note. Check available space and permissions.");

  struct stat latest;
  if (!current.seek(0) || !matches(current, snapshot) ||
      fstatat(note.dir, note.name, &latest, AT_SYMLINK_NOFOLLOW) != 0 ||
      latest.st_dev != info.st_dev || latest.st_ino != info.st_ino ||
      latest.st_ctim.tv_sec != info.st_ctim.tv_sec ||
      latest.st_ctim.tv_nsec != info.st_ctim.tv_nsec)
    return fail(conflict);
  if (renameat(note.dir, tmp, note.dir, note.name) != 0)
    return fail("Cannot replace this note.");
  cleanup.dismiss();
  output.close();
  ::close(fd);
  fsync(note.dir);
  snapshot = std::move(bytes);
  content = std::move(text);
  error.clear();
  return true;
}
