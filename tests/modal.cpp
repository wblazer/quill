#include "modal.hpp"
#include "caret.hpp"
#include <QApplication>
#include <QKeyEvent>
#include <QTextEdit>

int main(int argc, char **argv) {
  QApplication app(argc, argv);
  QTextEdit edit;
  Modal modal(&edit);
  QStringList actions;
  modal.action = [&](QString command) { actions.append(command); };

  auto load = [&](const QString &text) {
    edit.setPlainText(text);
    modal.reset();
  };
  auto press = [&](int key, QString text, Qt::KeyboardModifiers mods = {}) {
    QKeyEvent event(QEvent::KeyPress, key, mods, text);
    if (!modal.key(&event))
      QApplication::sendEvent(&edit, &event);
  };
  auto type = [&](const QString &keys) {
    for (const auto ch : keys) {
      if (ch == '\x1b')
        press(Qt::Key_Escape, {});
      else
        press(ch.toUpper().unicode(), ch, ch.isUpper() ? Qt::ShiftModifier : Qt::NoModifier);
    }
  };
  auto check = [&](bool ok, int line) {
    if (!ok)
      qFatal("modal test line %d: text=[%s] selection=[%s] cursor=%d mode=%s", line,
             qPrintable(edit.toPlainText()), qPrintable(edit.textCursor().selectedText()),
             edit.textCursor().position(), qPrintable(modal.mode()));
  };
#define VERIFY(expr) check((expr), __LINE__)
  auto heads = [&] {
    QList<int> result;
    for (const auto &extra : edit.extraSelections())
      if (extra.format.boolProperty(HeadBlock))
        result.append(extra.cursor.selectionStart());
    return result;
  };
  load("abcdef\nxy\nabcdef\n");
  type("2lv2l");
  VERIFY(heads() == QList<int>{4} && edit.textCursor().selectedText() == "cde");
  press(Qt::Key_Semicolon, ";", Qt::AltModifier);
  VERIFY(heads() == QList<int>{2} && edit.textCursor().selectedText() == "cde");
  type("ll");
  VERIFY(heads() == QList<int>{4} && edit.textCursor().selectedText() == "e");
  type("l");
  VERIFY(heads() == QList<int>{5} && edit.textCursor().selectedText() == "ef");
  press(Qt::Key_Semicolon, ";", Qt::AltModifier);
  press(Qt::Key_Colon, ":", Qt::AltModifier | Qt::ShiftModifier);
  VERIFY(heads() == QList<int>{5});
  type(";h");
  VERIFY(heads() == QList<int>{4} && edit.textCursor().selectedText() == "ef");
  type("\x1b");
  VERIFY(heads() == QList<int>{4} && modal.mode() == "NORMAL");
  type("jj");
  VERIFY(heads() == QList<int>{14});
  type("gg6l");
  VERIFY(heads() == QList<int>{6});
  type("l");
  VERIFY(heads() == QList<int>{7});
  type("h");
  VERIFY(heads() == QList<int>{6});
  type("gg2lvj");
  VERIFY(heads() == QList<int>{9} && edit.textCursor().selectionStart() == 2);
  load("abc");
  type("3l");
  VERIFY(heads() == QList<int>{3} && !edit.textCursor().hasSelection());
  type("ggv3l");
  VERIFY(heads() == QList<int>{2} && edit.textCursor().selectedText() == "abc");
  load("a👍🏽é🙂b\n");
  type("lv2l");
  VERIFY(heads() == QList<int>{7} && edit.textCursor().selectedText() == "👍🏽é🙂");
  press(Qt::Key_Semicolon, ";", Qt::AltModifier);
  VERIFY(heads() == QList<int>{1} && edit.extraSelections().first().cursor.selectedText() == "👍🏽");
  load("a🙂b\nabcdef\n");
  type("2lj");
  VERIFY(edit.textCursor().selectedText() == "d");
  load("# **test**\n");
  type("4lv3l");
  VERIFY(heads() == QList<int>{7} && edit.textCursor().selectedText() == "test");
  load("abcdef\nxyzuvw\n");
  type("2lv2h\x1b" "C");
  VERIFY(heads() == QList<int>({0, 7}) && modal.primaryIndex() == 1);
  type("(");
  VERIFY(modal.primaryIndex() == 0 && edit.textCursor().position() == 0);
  type("i");
  VERIFY(heads().isEmpty() && edit.cursorWidth() == 1);
  type("Z\x1b");
  VERIFY(heads() == QList<int>({1, 9}) && edit.textCursor().selectedText() == "abc");
  load("abcdef\n");
  type("2lv2laZ\x1b");
  VERIFY(heads() == QList<int>{5} && edit.textCursor().selectedText() == "cdeZ");
  load("red green blue\nnext");
  type("2w");
  VERIFY(edit.textCursor().selectedText() == "green ");
  type("w");
  VERIFY(edit.textCursor().selectedText() == "blue");
  type("w");
  VERIFY(edit.textCursor().selectedText() == "next");
  type("gg2e");
  VERIFY(edit.textCursor().selectedText() == " green");
  type("ggwwb");
  VERIFY(edit.textCursor().selectedText() == "green " && heads() == QList<int>{4});
  load("red green blue\n");
  type("4w");
  VERIFY(heads() == QList<int>{15});
  load("red green blue");
  type("w");
  VERIFY(edit.textCursor().selectedText() == "red ");
  type("w");
  VERIFY(edit.textCursor().selectedText() == "green ");
  type("cnew \x1b");
  VERIFY(edit.toPlainText() == "red new blue");
  VERIFY(modal.mode() == "NORMAL");
  type("ggv2l");
  VERIFY(edit.textCursor().selectedText() == "red");
  VERIFY(modal.mode() == "SELECT");
  type("\x1b\"ayge\"ap");
  VERIFY(edit.toPlainText() == "red new bluered");
  load("red\ngreen\nblue\n");
  type("2xd");
  VERIFY(edit.toPlainText() == "blue\n");
  type("P");
  VERIFY(edit.toPlainText() == "red\ngreen\nblue\n");
  type("gg2jgsA!\x1b");
  VERIFY(edit.toPlainText() == "red\ngreen\nblue!\n");
  type("gg.");
  VERIFY(edit.toPlainText() == "red!\ngreen\nblue!\n");
  load("a👍🏽é🙂b");
  type("ld");
  VERIFY(edit.toPlainText() == "aé🙂b");
  type("d");
  VERIFY(edit.toPlainText() == "a🙂b");
  type("r!");
  VERIFY(edit.toPlainText() == "a!b");
  load("one two one");
  type("%");
  modal.regex("one", false);
  type("c1\x1b");
  VERIFY(edit.toPlainText() == "1 two 1");
  type(",gg%");
  modal.regex("\\s+", true);
  type("~");
  VERIFY(edit.toPlainText() == "1 TWO 1");
  load("cat");
  type("%");
  modal.regex(".", false);
  type("r!");
  VERIFY(edit.toPlainText() == "!!!");
  load("a b c");
  type("%");
  modal.regex("[a-z]", false);
  type("y");
  type("R");
  VERIFY(edit.toPlainText() == "a b c");
  load("a b c\nd e f\ng h i\n");
  type("3xJ");
  VERIFY(edit.toPlainText() == "a b c d e f g h i\n");
  load("one\ntwo\nsix");
  type("2Ci- \x1b");
  VERIFY(edit.toPlainText() == "- one\n- two\n- six");
  type(",gg2f-");
  VERIFY(edit.textCursor().selectionEnd() == 13);
  load("1 (a(b)c) 2");
  type("2lmm");
  VERIFY(edit.textCursor().selectionStart() == 8);
  type("mi(");
  VERIFY(edit.textCursor().selectedText() == "a(b)c");
  type("md(");
  VERIFY(edit.toPlainText() == "1 a(b)c 2");
  type("ms[");
  VERIFY(edit.toPlainText() == "1 [a(b)c] 2");
  load("hello, World");
  type("2lmiw~");
  VERIFY(edit.toPlainText() == "HELLO, World");
  load("foo\nbar\nbaz");
  type("3G");
  VERIFY(edit.textCursor().selectionStart() == 8);
  press(Qt::Key_C, "C", Qt::ShiftModifier | Qt::AltModifier);
  type("r!");
  VERIFY(edit.toPlainText() == "foo\n!ar\n!az");
  load("aaX\n👍🏽éY\n🙂🙂Z");
  type("2l2Cr!");
  VERIFY(edit.toPlainText() == "aa!\n👍🏽é!\n🙂🙂!");
  load(QString("line\n").repeated(100));
  press(Qt::Key_D, {}, Qt::ControlModifier);
  VERIFY(edit.textCursor().blockNumber() > 0);
  press(Qt::Key_U, {}, Qt::ControlModifier);
  VERIFY(edit.textCursor().blockNumber() == 0);
  load("");
  type("ihello\x1b");
  VERIFY(edit.toPlainText() == "hello");
  type("uU");
  press(Qt::Key_U, "u", Qt::AltModifier);
  press(Qt::Key_U, "U", Qt::AltModifier | Qt::ShiftModifier);
  type("/nN:sS w f ?   o :");
  VERIFY(actions == QStringList({"undo", "redo", "earlier", "later", "search", "next", "previous",
                                 "commandLine", "selectRegex", "splitRegex", "save", "open",
                                 "commands", "open", "open", "commands"}));
  return 0;
}
