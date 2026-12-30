#include "window.hpp"
#include "caret.hpp"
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
    auto choices = w.findChild<QListWidget *>("choices");
    auto top = input->mapTo(&w, QPoint());
    auto first = choices->viewport()->mapTo(&w, QPoint());
    for (auto term : {"undo", "undoh", "undohz", "undoh", "undo"}) {
      input->setText(term);
      QApplication::processEvents();
      assert(input->mapTo(&w, QPoint()) == top);
      if (choices->count())
        assert(choices->viewport()->mapTo(&w, choices->visualItemRect(choices->item(0)).topLeft()) == first);
    }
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
  {
    QFile file(root.filePath("List.md"));
    assert(file.open(QFile::WriteOnly));
    file.write("  first\n  second\nend");
    file.close();
    Window w(file.fileName());
    w.show();
    pauseFor(60);
    auto edit = w.findChild<QTextEdit *>();
    auto c = edit->textCursor();
    c.setPosition(0);
    c.setPosition(edit->document()->lastBlock().position(), QTextCursor::KeepAnchor);
    edit->setTextCursor(c);
    const auto mods = Qt::ControlModifier | Qt::ShiftModifier;
    type(Qt::Key_L, {}, mods);
    assert(edit->toPlainText() == "  - first\n  - second\nend");
    type(Qt::Key_L, {}, mods);
    assert(edit->toPlainText() == "  1. first\n  2. second\nend");
    type(Qt::Key_K, {}, Qt::ControlModifier);
    w.findChild<QLineEdit *>()->setText("Cycle list");
    type(Qt::Key_Return);
    QString tasks = "  - [ ] first\n  - [ ] second\nend";
    assert(edit->toPlainText() == tasks);
    type(Qt::Key_Return, {}, mods);
    assert(edit->toPlainText() == "  - [x] first\n  - [x] second\nend");
    type(Qt::Key_Z, {}, Qt::ControlModifier);
    assert(edit->toPlainText() == tasks);
    edit->moveCursor(QTextCursor::End);
    pauseFor(10);
    auto text = edit->document()->firstBlock().layout();
    auto line = text->lineAt(0);
    auto point = text->position() + QPointF(line.cursorToX(2) + line.height() / 3, line.height() / 2);
    QMouseEvent click(QEvent::MouseButtonPress, point, point, Qt::LeftButton,
                      Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(edit->viewport(), &click);
    assert(edit->toPlainText() == "  - [x] first\n  - [ ] second\nend");
    assert(edit->textCursor().atEnd());
    type(Qt::Key_Z, {}, Qt::ControlModifier);
    assert(edit->toPlainText() == tasks);
    assert(w.close());
  }
  {
    QFile file(root.filePath("Directions.md"));
    assert(file.open(QFile::WriteOnly));
    file.write("abcdef\r\nxyzuvw\r\n");
    file.close();
    Window w(file.fileName());
    w.show();
    pauseFor(60);
    auto edit = w.findChild<QTextEdit *>();
    auto heads = [&] {
      QList<int> result;
      for (const auto &s : edit->extraSelections())
        if (s.format.boolProperty(HeadBlock))
          result.append(s.cursor.selectionStart());
      return result;
    };
    auto keys = [](QString text) {
      for (auto ch : text)
        type(ch.toUpper().unicode(), ch, ch.isUpper() ? Qt::ShiftModifier : Qt::NoModifier);
    };
    keys("2lv2l");
    type(Qt::Key_Escape);
    keys("C");
    assert(heads() == QList<int>({4, 11}));
    keys("cZ");
    type(Qt::Key_Escape);
    assert(edit->toPlainText() == "abZf\nxyZw\n");
    assert(heads() == QList<int>({3, 8}));
    keys("u");
    assert(heads() == QList<int>({4, 11}));
    assert(edit->textCursor().selectedText() == "zuv");
    keys("hU");
    assert(heads() == QList<int>({3, 8}));
    keys("u,gg2lv2h");
    type(Qt::Key_Escape);
    keys("du");
    assert(edit->textCursor().selectedText() == "abc" && edit->textCursor().position() == 0);
    keys("gg2lv2l");
    type(Qt::Key_Escape);
    keys("iZ");
    type(Qt::Key_Escape);
    keys("u");
    assert(edit->textCursor().selectedText() == "cde" && heads() == QList<int>{2});
    keys("aZ");
    type(Qt::Key_Escape);
    keys("u");
    assert(edit->textCursor().selectedText() == "cdef" && heads() == QList<int>{5});
    assert(w.close());
    assert(read("Directions.md") == "abcdef\r\nxyzuvw\r\n");
  }
  {
    QFile file(root.filePath("Supplies.md"));
    assert(file.open(QFile::WriteOnly));
    file.write("- [x] tea\r\n");
    file.close();
    Window w(file.fileName());
    w.show();
    pauseFor(60);
    auto edit = w.findChild<QTextEdit *>();
    auto title = w.findChild<QLabel *>("title");
    type(Qt::Key_A, "A", Qt::ShiftModifier);
    type(Qt::Key_Return, "\r");
    assert(edit->textCursor().positionInBlock() == 6);
    type(0, "coffee");
    assert(title->text() == "Supplies");
    type(Qt::Key_Escape);
    pauseFor(550);
    assert(title->text() == "Supplies");
    assert(read("Supplies.md") == "- [x] tea\r\n- [ ] coffee\r\n");
    type(Qt::Key_U, "u");
    assert(edit->toPlainText() == "- [x] tea\n");
    type(Qt::Key_U, "U", Qt::ShiftModifier);
    assert(edit->toPlainText() == "- [x] tea\n- [ ] coffee\n");
    type(Qt::Key_S, {}, Qt::ControlModifier);
    assert(w.findChild<QLabel *>("notice")->text().isEmpty());
    assert(w.close());
  }
  {
    QFile note(root.filePath("Blank.md"));
    assert(note.open(QFile::WriteOnly));
    note.write("first\n\nlast\n");
    note.close();
    Window w(note.fileName());
    w.show();
    pauseFor(60);
    auto edit = w.findChild<QTextEdit *>();
    type(Qt::Key_Escape);
    auto inkWidth = [&](int row) {
      pauseFor(40);
      auto image = w.screen()->grabWindow(w.winId()).toImage();
      assert(!image.isNull());
      auto rect = edit->cursorRect(QTextCursor(edit->document()->findBlockByNumber(row)));
      auto pos = edit->viewport()->mapTo(&w, rect.topLeft());
      int y = pos.y() + rect.height() / 2;
      int width = 0;
      for (int x = pos.x(); x < pos.x() + 24; ++x)
        width += image.pixelColor(x, y) != image.pixelColor(pos.x() + 25, y);
      return width;
    };
    const int compact = qMax(3, QFontMetrics(edit->font()).horizontalAdvance('i'));
    for (int row : {1, 3}) {
      auto current = [&] {
        return edit->document()->findBlock(edit->textCursor().selectionStart()).blockNumber();
      };
      for (int i = current(); i < row; ++i)
        type(Qt::Key_J, "j");
      assert(current() == row);
      assert(inkWidth(row) == compact);
      type(Qt::Key_V, "v");
      assert(inkWidth(row) == compact);
      type(Qt::Key_Escape);
      type(Qt::Key_I, "i");
      assert(inkWidth(row) == 1);
      pauseFor(QApplication::cursorFlashTime() / 2);
      assert(inkWidth(row) == 1);
      type(Qt::Key_Escape);
      assert(inkWidth(row) > 1);
      type(Qt::Key_A, "a");
      assert(inkWidth(row) <= 1);
      type(Qt::Key_Escape);
    }
    assert(w.close());
  }
  {
    QFile note(root.filePath("Search.md"));
    assert(note.open(QFile::WriteOnly));
    note.write("start tide\n" + QByteArray("line\n").repeated(40) + "tide");
    note.close();
    Window w(note.fileName());
    w.show();
    pauseFor(60);
    auto edit = w.findChild<QTextEdit *>();
    auto input = w.findChild<QLineEdit *>("query");
    auto panel = w.findChild<QFrame *>("panel");
    auto checkPrompt = [&] {
      assert(input->hasFocus() && !panel->isVisible());
      int top = input->mapTo(&w, QPoint()).y();
      assert(top > edit->geometry().bottom() && w.height() - top < 48);
    };
    auto checkEmptyRegister = [&] {
      for (bool select : {false, true}) {
        if (select)
          type(Qt::Key_V, "v");
        auto cursor = edit->textCursor();
        for (auto key : {"n", "N"}) {
          type(Qt::Key_N, key, key[0] == 'N' ? Qt::ShiftModifier : Qt::NoModifier);
          assert(edit->hasFocus() && !input->isVisible());
          assert(edit->textCursor().position() == cursor.position());
          assert(edit->textCursor().anchor() == cursor.anchor());
        }
        type(Qt::Key_Escape);
      }
    };
    checkEmptyRegister();
    type(Qt::Key_F, {}, Qt::ControlModifier);
    checkPrompt();
    type(0, "tide");
    type(Qt::Key_Escape);
    checkEmptyRegister();
    type(Qt::Key_Slash, "/");
    checkPrompt();
    type(0, "ti.e");
    auto matchCount = w.findChild<QLabel *>("matches");
    assert(matchCount->text() == "1/2");
    type(Qt::Key_Down);
    assert(matchCount->text() == "2/2");
    type(Qt::Key_Up);
    type(Qt::Key_Return);
    assert(edit->hasFocus() && !input->isVisible());
    assert(edit->textCursor().selectedText() == "tide");
    assert(edit->textCursor().selectionStart() == 6);
    type(Qt::Key_N, "n");
    auto last = edit->textCursor();
    assert(last.selectedText() == "tide" && last.selectionStart() > 6);
    type(Qt::Key_F, {}, Qt::ControlModifier);
    checkPrompt();
    assert(edit->cursorRect().top() >= 0);
    assert(edit->cursorRect().bottom() < edit->viewport()->height());
    type(0, "line");
    assert(matchCount->text() == "1/40");
    type(Qt::Key_Escape);
    assert(edit->hasFocus() && !input->isVisible());
    assert(edit->textCursor().selectionStart() == last.selectionStart());
    type(Qt::Key_N, "N", Qt::ShiftModifier);
    assert(edit->textCursor().selectionStart() == 6);
    type(Qt::Key_K, {}, Qt::ControlModifier);
    assert(panel->isVisible() && panel->isAncestorOf(input));
    type(Qt::Key_Escape);
    assert(w.close());
  }
  {
    QFile note(root.filePath("Words.md"));
    assert(note.open(QFile::WriteOnly));
    note.write("café bleu\ncafé vert\ncafé noir\n");
    note.close();
    Window w(note.fileName());
    w.show();
    pauseFor(60);
    auto edit = w.findChild<QTextEdit *>();
    auto count = w.findChild<QLabel *>("matches");
    auto stats = w.findChild<QLabel *>("stats");
    auto input = w.findChild<QLineEdit *>("query");
    assert(!stats->isVisible());
    type(Qt::Key_Percent, "%");
    type(Qt::Key_S, "s");
    input->setText("[");
    assert(count->text() == "Invalid pattern");
    input->setText("missing");
    assert(count->text() == "No matches");
    input->setText("café");
    assert(count->text() == "1/3");
    type(Qt::Key_Escape);
    assert(edit->textCursor().selectionEnd() == edit->toPlainText().size());
    type(Qt::Key_S, "s");
    input->setText("café");
    type(Qt::Key_Return);
    assert(stats->isVisible() && stats->text() == "Selection 1/3  ·  3 words");
    type(Qt::Key_ParenRight, ")", Qt::ShiftModifier);
    assert(stats->text().startsWith("Selection 2/3") && edit->textCursor().selectionStart() == 10);
    type(Qt::Key_ParenLeft, "(", Qt::ShiftModifier);
    assert(edit->textCursor().selectionStart() == 0);
    type(Qt::Key_Comma, ",", Qt::AltModifier);
    assert(stats->text() == "Selection 1/2  ·  2 words");
    type(Qt::Key_S, "s");
    input->setText("bleu");
    assert(count->text() == "No matches");
    type(Qt::Key_Escape);
    type(Qt::Key_Comma, ",");
    assert(!stats->isVisible() && edit->textCursor().selectionStart() == 10);
    type(Qt::Key_V, "v");
    assert(stats->isVisible() && stats->text() == "1 word");
    type(Qt::Key_K, {}, Qt::ControlModifier);
    input->setText("Hide contextual counts");
    type(Qt::Key_Return);
    assert(!stats->isVisible());
    type(Qt::Key_F, {}, Qt::ControlModifier);
    input->setText("noir");
    assert(count->text().isEmpty());
    type(Qt::Key_Return);
    assert(edit->textCursor().selectedText() == "noir");
    type(Qt::Key_K, {}, Qt::ControlModifier);
    input->setText("Selection word count");
    type(Qt::Key_Return);
    assert(w.findChild<QLabel *>("notice")->text() == "1 word");
    assert(w.close());
  }
}
