#include "window.hpp"

int main(int argc, char **argv) {
  if (argc > 1 && QByteArray(argv[1]) == "--help") {
    puts("Usage: quill [folder | note.md]\nCtrl+O  Notes    Ctrl+K  Commands   "
         " Ctrl+,  Settings");
    return 0;
  }
  QApplication app(argc, argv);
  app.setApplicationName("Quill");
  app.setDesktopFileName("io.github.quill.Editor");
  Window window(app.arguments().value(1));
  window.show();
  return app.exec();
}
