#include "window.hpp"
#include <cassert>

static void type(int key, QString text = {}, Qt::KeyboardModifiers mods = {}) {
  QKeyEvent e(QEvent::KeyPress, key, mods, text);
  assert(QApplication::focusWidget());
  QApplication::sendEvent(QApplication::focusWidget(), &e);
  QApplication::processEvents();
}
static void pauseFor(int ms) {
  QEventLoop loop;
  QTimer::singleShot(ms, &loop, &QEventLoop::quit);
  loop.exec();
}
int main(int argc, char **argv) {
  if (qgetenv("QT_QPA_PLATFORM") != "offscreen")
    return 1;
  QTemporaryDir root;
  assert(root.isValid());
  qputenv("HOME", root.path().toUtf8());
  qputenv("XDG_CONFIG_HOME", root.path().toUtf8());
  QApplication app(argc, argv);
  app.setQuitOnLastWindowClosed(false);
  auto read = [&](QString path) {
    QFile f(root.filePath(path));
    assert(f.open(QFile::ReadOnly));
    return f.readAll();
  };
  auto snap = [&](QWidget &w, QString label) {
    if (argc == 2)
      assert(w.grab().save(QString(argv[1]) + "/" + label + ".png"));
  };
  {
    Window fresh({});
    assert(QFileInfo(root.filePath("notes")).isDir());
    assert(!QFileInfo::exists(root.filePath("Notes")));
    assert(fresh.close());
  }
  {
    assert(QDir(root.path()).mkdir("Notes"));
    Window explicitFolder(root.filePath("Notes"));
    assert(explicitFolder.close());
  }
  {
    Window reopened({});
    assert(reopened.close());
    QSettings state(QSettings::IniFormat, QSettings::UserScope, "quill", "state");
    assert(state.value("folder").toString() == root.filePath("Notes"));
  }
  {
    Window w(root.path());
    w.show();
    pauseFor(60);
    auto input = w.findChild<QLineEdit *>();
    auto edit = w.findChild<QTextEdit *>();
    assert(input && edit && edit->hasFocus() && !input->isVisible());
    type(Qt::Key_A, "a");
    type(Qt::Key_Return);
    type(Qt::Key_Z, {}, Qt::ControlModifier);
    assert(edit->toPlainText().isEmpty() && !input->isVisible());
    type(Qt::Key_K, {}, Qt::ControlModifier);
    assert(input->hasFocus());
    type(Qt::Key_Escape);
    assert(edit->hasFocus() && !input->isVisible());
    type(Qt::Key_Comma, {}, Qt::ControlModifier);
    auto fonts = w.findChild<QComboBox *>();
    assert(fonts && fonts->isVisible() && !fonts->isEditable());
    assert(fonts->count() == QFontDatabase::families().size());
    assert(w.findChildren<QSpinBox *>().size() == 5);
    for (auto box : w.findChildren<QSpinBox *>())
      assert(box->text() == QString::number(box->value()));
    assert(w.findChildren<QLabel *>("unit").size() == 5);
    type(Qt::Key_Escape);
    assert(edit->hasFocus() && !input->isVisible());
    type(Qt::Key_O, {}, Qt::ControlModifier);
    assert(input->hasFocus());
    input->setText("Field notes");
    type(Qt::Key_Return);
    assert(edit->hasFocus());
    assert(edit->cursorWidth() > 0);
    QString source =
        "# Tide tables\n\nBy six, the water had reached the last step. A "
        "little farther out, two cormorants were drying their wings in the "
        "sun.\n\n## Along the jetty\n\nThe path runs west for **three miles**, "
        "past the old salt works and the shallows where the boats come "
        "in.\n\n- Low tide at 08:12\n- West wind, 9 knots\n- 14 °C at the "
        "waterline\n";
    type(0, source);
    type(Qt::Key_Escape);
    assert(edit->cursorWidth() == 0);
    type(Qt::Key_V, "v");
    assert(edit->cursorWidth() == 0);
    type(Qt::Key_Escape);
    pauseFor(550);
    assert(read("Field notes.md") == source.toUtf8());
    snap(w, "writing");
    type(Qt::Key_K, {}, Qt::ControlModifier);
    snap(w, "commands");
    type(Qt::Key_Escape);
    type(Qt::Key_O, {}, Qt::ControlModifier | Qt::ShiftModifier);
    assert(w.findChild<QListWidget *>()->count() == 2);
    type(Qt::Key_Down);
    type(Qt::Key_Return);
    assert(edit->textCursor().selectionStart() == source.indexOf("##"));
    type(Qt::Key_I, "i");
    type(0, "café 🌱");
    type(Qt::Key_Escape);
    auto a = edit->toPlainText();
    assert(a.contains("café 🌱"));
    type(Qt::Key_U, "u");
    assert(edit->toPlainText() == source);
    type(Qt::Key_I, "i");
    type(0, "other");
    type(Qt::Key_Escape);
    auto b = edit->toPlainText();
    type(Qt::Key_K, {}, Qt::ControlModifier);
    input->setText("Earlier");
    type(Qt::Key_Return);
    assert(edit->toPlainText() == a);
    type(Qt::Key_K, {}, Qt::ControlModifier);
    input->setText("Later");
    type(Qt::Key_Return);
    assert(edit->toPlainText() == b);
    type(Qt::Key_O, {}, Qt::ControlModifier);
    input->setText("Another");
    type(Qt::Key_Return);
    assert(edit->toPlainText().isEmpty());
    type(Qt::Key_O, {}, Qt::ControlModifier);
    pauseFor(100);
    input->setText("Fld nt");
    type(Qt::Key_Return);
    assert(edit->toPlainText() == b);
    type(Qt::Key_U, "u");
    assert(edit->toPlainText() == source);
    type(Qt::Key_U, "U", Qt::ShiftModifier);
    assert(edit->toPlainText() == b);
    assert(w.close());
    assert(read("Field notes.md") == b.toUtf8());
  }
  {
    Window w({});
    w.show();
    pauseFor(60);
    auto edit = w.findChild<QTextEdit *>();
    assert(edit->toPlainText().contains("other"));
    auto replace = [&](QByteArray value) {
      QSaveFile file(root.filePath("Field notes.md"));
      assert(file.open(QFile::WriteOnly));
      file.write(value);
      assert(file.commit());
    };
    replace("Fresh");
    pauseFor(300);
    assert(edit->toPlainText() == "Fresh");
    type(Qt::Key_I, "i");
    type(0, "Local");
    replace("External");
    pauseFor(550);
    assert(!w.close());
    assert(read("Field notes.md") == "External");
    type(Qt::Key_K, {}, Qt::ControlModifier);
    auto input = w.findChild<QLineEdit *>();
    input->setText("Save a copy");
    type(Qt::Key_Return);
    input->setText("Recovered");
    type(Qt::Key_Return);
    assert(read("Recovered.md").contains("Local"));
    assert(w.close());
  }
}
