#include "store.hpp"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include <csignal>
#include <sys/file.h>
#include <sys/resource.h>
#include <sys/stat.h>

#define CHECK(expr)                                                                                \
  do {                                                                                             \
    if (!(expr))                                                                                   \
      qFatal("store.cpp:%d: %s", __LINE__, #expr);                                                 \
  } while (false)

static void writeFile(QString path, QByteArray bytes) {
  QFile file(path);
  CHECK(file.open(QIODevice::WriteOnly));
  CHECK(file.write(bytes) == bytes.size());
  CHECK(file.flush());
}

static QByteArray readFile(QString path) {
  QFile file(path);
  CHECK(file.open(QIODevice::ReadOnly));
  return file.readAll();
}

int main() {
  QTemporaryDir temp(QDir::current().filePath(".store-tests-XXXXXX"));
  CHECK(temp.isValid());
  const auto root = temp.filePath("notes");
  const auto outside = temp.filePath("outside.md");
  CHECK(QDir().mkpath(root));
  writeFile(outside, "outside");

  Store store;
  CHECK(!store.changed() && !store.save("missing") && !store.create("missing.md"));
  CHECK(!store.setFolder("notes") && !store.setFolder(outside));
  CHECK(store.setFolder(root) && store.error.isEmpty());
  CHECK(store.create("Work/été/日.MD"));
  const auto path = root + "/Work/été/日.MD";
  CHECK(store.path == path && store.text().isEmpty() && !store.changed());
  CHECK(store.save("first\n") && readFile(path) == "first\n");
  CHECK(!store.create("Work/été/日.MD") && readFile(path) == "first\n");
  CHECK(!store.setFolder(root + "/missing"));
  CHECK(store.path == path && store.text() == "first\n" && store.folder == root);

  CHECK(QFile::link(temp.path(), root + "/link"));
  CHECK(QFile::link(outside, root + "/link.md"));
  CHECK(QFile::link(temp.filePath("missing.md"), root + "/dangling.md"));
  CHECK(QDir().mkpath(root + "/.git"));
  writeFile(root + "/.git/note.md", "hidden");
  writeFile(root + "/skip.txt", "");
  for (auto name : QStringList{"", "x", "skip.txt", outside, "../outside.md", "Work/../new.md",
                               "x//y.md", ".git/note.md", ".md", "link/outside.md", "link/new.md",
                               "link.md", "dangling.md", QString::fromUtf8("bad\0.md", 7)}) {
    CHECK(!store.open(name) && !store.create(name));
    CHECK(store.path == path && store.text() == "first\n");
  }
  CHECK(!QFile::exists(temp.filePath("new.md")));
  CHECK(!QFile::exists(temp.filePath("missing.md")));
  CHECK(readFile(outside) == "outside");
  CHECK(Store::list("notes").isEmpty());
  CHECK(Store::list(root) == QStringList{"Work/été/日.MD"});
  CHECK(mkfifo(QFile::encodeName(root + "/pipe.md"), 0600) == 0);
  CHECK(!store.open("pipe.md"));
  CHECK(Store::list(root) == QStringList{"Work/été/日.MD"});

  const auto crlf = root + "/a.md";
  writeFile(crlf, "\xef\xbb\xbf"
                  "one\r\n二\r\n");
  CHECK(store.open("a.md") && store.error.isEmpty());
  CHECK(store.text() == "one\n二\n" && !store.changed());
  CHECK(::chmod(QFile::encodeName(crlf), 0640) == 0);
  QFile old(crlf);
  CHECK(old.open(QIODevice::ReadOnly));
  CHECK(store.save("two\n三\n"));
  CHECK(old.readAll() == "\xef\xbb\xbf"
                         "one\r\n二\r\n");
  CHECK(readFile(crlf) == "\xef\xbb\xbf"
                          "two\r\n三\r\n");
  struct stat mode;
  CHECK(::stat(QFile::encodeName(crlf), &mode) == 0 && (mode.st_mode & 0777) == 0640);
  CHECK(store.text() == "two\n三\n" && !store.changed());
  CHECK(store.save("") && readFile(crlf) == "\xef\xbb\xbf");
  CHECK(store.save("ok\n") && readFile(crlf) == "\xef\xbb\xbf"
                                                "ok\r\n");

  writeFile(root + "/bad.md", "bad\xf0\x9f");
  CHECK(!store.open("bad.md"));
  writeFile(root + "/bad.md", QByteArray("bad\0text", 8));
  CHECK(!store.open("bad.md"));
  CHECK(!store.save(QString(QChar(0xd800))));
  CHECK(store.text() == "ok\n" && store.path == crlf);
  CHECK((Store::list(root) == QStringList{"a.md", "bad.md", "Work/été/日.MD"}));

  Store peer;
  CHECK(peer.setFolder(root) && peer.open("a.md"));
  CHECK(store.save("no\n") && peer.changed() && !peer.save("mine\n"));
  CHECK(peer.text() == "ok\n" && !peer.error.isEmpty());
  CHECK(readFile(crlf) == "\xef\xbb\xbf"
                          "no\r\n");
  writeFile(crlf, "external");
  CHECK(store.changed() && !store.save("other") && readFile(crlf) == "external");
  CHECK(store.open("a.md") && store.text() == "external" && !store.changed());
  QFile locked(crlf);
  CHECK(locked.open(QIODevice::ReadOnly) && flock(locked.handle(), LOCK_EX | LOCK_NB) == 0);
  CHECK(!store.save("other") && readFile(crlf) == "external");
  locked.close();
  CHECK(::chmod(QFile::encodeName(crlf), 0444) == 0);
  CHECK(!store.save("other") && readFile(crlf) == "external");
  CHECK(QFile::remove(crlf));
  CHECK(store.changed() && !store.save("other") && !QFile::exists(crlf));
  CHECK(QFile::link(outside, crlf));
  CHECK(store.changed() && !store.save("other") && readFile(outside) == "outside");
  CHECK(store.open("Work/été/日.MD"));
  CHECK(QDir(root).rename("Work", "renamed"));
  CHECK(QFile::link(root + "/renamed", root + "/Work"));
  CHECK(store.changed() && !store.save("other") && readFile(path) == "first\n");
  CHECK(store.create("fresh.md") && store.save("plain\n"));
  CHECK(readFile(root + "/fresh.md") == "plain\n");
  struct rlimit saved;
  CHECK(getrlimit(RLIMIT_FSIZE, &saved) == 0);
  auto limit = saved;
  limit.rlim_cur = 1024;
  auto previous = std::signal(SIGXFSZ, SIG_IGN);
  CHECK(previous != SIG_ERR && setrlimit(RLIMIT_FSIZE, &limit) == 0);
  bool wrote = store.save(QString(32768, 'x'));
  CHECK(setrlimit(RLIMIT_FSIZE, &saved) == 0 && std::signal(SIGXFSZ, previous) != SIG_ERR);
  CHECK(!wrote && !store.error.isEmpty() && !store.changed() && store.text() == "plain\n");
  CHECK(readFile(root + "/fresh.md") == "plain\n");
  CHECK(store.save("") && readFile(root + "/fresh.md").isEmpty());
  CHECK(QDir(root).entryList({".quill-*"}, QDir::Hidden | QDir::Files).isEmpty());
  CHECK(store.setFolder(root) && store.path.isEmpty() && store.text().isEmpty());
}
