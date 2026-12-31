#include "window.hpp"

int main(int argc, char **argv) {
  QTemporaryDir dir;
  if (!dir.isValid() || argc != 3)
    return 1;
  qputenv("HOME", dir.path().toUtf8());
  qputenv("XDG_CONFIG_HOME", dir.path().toUtf8());
  qputenv("QT_QPA_PLATFORM", "offscreen");
  QApplication app(argc, argv);
  auto path = dir.filePath("fixture.md");
  if (!QFile::copy(argv[1], path))
    return 1;
  Window window(path);
  window.show();
  QApplication::processEvents();
  auto edit = window.findChild<QTextEdit *>();
  if (!edit || !edit->hasFocus())
    return 1;
  for (auto token : QString::fromUtf8(argv[2]).split(' ')) {
    auto combo = QKeySequence(token)[0];
    auto text = token.size() == 1 ? token : token == "Space" ? " " : QString();
    QKeyEvent event(QEvent::KeyPress, combo.key(), combo.keyboardModifiers(), text);
    QApplication::sendEvent(QApplication::focusWidget(), &event);
    QApplication::processEvents();
  }
  QTextStream(stdout) << edit->toPlainText();
}
