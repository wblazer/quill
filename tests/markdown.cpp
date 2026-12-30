#include "markdown.hpp"

#include <QAbstractTextDocumentLayout>
#include <QApplication>
#include <QClipboard>
#include <QDir>
#include <QImage>
#include <QMimeData>
#include <QScrollBar>
#include <QTemporaryDir>
#include <QTextBlock>
#include <QTextEdit>
#include <cassert>

int main(int argc, char **argv) {
  qputenv("QT_QPA_PLATFORM", "offscreen");
  QApplication app(argc, argv);
  QTemporaryDir dir;
  assert(dir.isValid());
  QTextEdit edit;
  Markdown markdown(&edit);
  edit.resize(480, 400);
  edit.show();
  const QString source = "# Title\n\n**bold** and _italic_\n- first\n- next\n";
  edit.setPlainText(source);
  edit.moveCursor(QTextCursor::End);
  app.processEvents();
  auto *doc = edit.document();
  auto *layout = doc->documentLayout();
  assert(doc->firstBlock().layout()->formats().size() > 0);
  auto height = layout->documentSize().height();
  auto revision = doc->revision();
  int changes = 0;
  QObject::connect(&edit, &QTextEdit::textChanged, [&] { ++changes; });
  QObject::connect(doc, &QTextDocument::contentsChange, [&] { ++changes; });
  markdown.theme(Qt::blue, Qt::gray);
  markdown.spacing(7);
  app.processEvents();
  assert(layout->documentSize().height() == height + 7 * doc->blockCount());
  assert(!changes && revision == doc->revision());
  assert(edit.toPlainText() == source && !doc->isModified() && !doc->isUndoAvailable());
  assert(edit.textCursor().atEnd());

  QImage image(100, 65, QImage::Format_RGB32);
  image.fill(QColor("#f80149"));
  QMimeData data;
  data.setImageData(image);
  QString error;
  markdown.error = [&](QString message) { error = message; };
  assert(markdown.pasteImage(&data));
  assert(!error.isEmpty() && edit.toPlainText() == source);
  markdown.setFile(dir.filePath("note.md"));
  height = layout->documentSize().height();
  assert(markdown.pasteImage(&data));
  app.processEvents();
  const auto files = QDir(dir.path()).entryList({"*.png"}, QDir::Files);
  assert(files.size() == 1 && QImage(dir.filePath(files[0])).size() == image.size());
  const QString pasted = source + "![](" + files[0] + ")";
  assert(edit.toPlainText() == pasted);
  assert(layout->documentSize().height() >= height + image.height());
  edit.insertPlainText("\nAfter");
  app.processEvents();
  const auto before = doc->lastBlock().previous();
  const auto preview = layout->blockBoundingRect(before);
  assert(preview.height() > image.height());
  assert(layout->blockBoundingRect(doc->lastBlock()).top() >= preview.bottom());
  auto rendered = edit.viewport()->grab().toImage();
  assert(rendered.pixelColor(int(preview.left()) + 10, int(preview.bottom()) - 20) ==
         image.pixelColor(0, 0));
  auto cursor = edit.textCursor();
  assert(edit.cursorForPosition(edit.cursorRect(cursor).center()).position() == cursor.position());
  edit.undo();
  assert(edit.toPlainText() == pasted);
  markdown.spacing(2);
  edit.undo();
  assert(edit.toPlainText() == source);
  edit.redo();
  assert(edit.toPlainText() == pasted);
  markdown.copy(true);
  auto *mime = app.clipboard()->mimeData();
  assert(mime->hasText() && mime->hasHtml());
  assert(mime->text().contains("bold and italic"));
  assert(mime->html().contains("<h1") && mime->html().contains("<li"));
  assert(mime->html().contains("font-style:italic"));
  assert(mime->html().contains("data:image/png;base64,"));
  assert(!mime->html().contains(dir.path()));
  assert(markdown.pasteImage(&data));
  assert(QDir(dir.path()).entryList({"*.png"}, QDir::Files).size() == 2);
  cursor = edit.textCursor();
  cursor.setPosition(0);
  cursor.setPosition(7, QTextCursor::KeepAnchor);
  edit.setTextCursor(cursor);
  markdown.copy(false);
  assert(app.clipboard()->text() == "Title");

  edit.setPlainText("```\n![](" + files[0] + ")\n```\nNext");
  assert(layout->blockBoundingRect(doc->findBlockByNumber(1)).height() < image.height());
  assert(QDir(dir.path()).mkdir("sub"));
  assert(QFile::link(dir.filePath(files[0]), dir.filePath("sub/link.png")));
  markdown.setFile(dir.filePath("sub/note.md"));
  edit.setPlainText("![unsafe](../" + files[0] +
                    ")\n![remote](https://example.org/image.png)\n![link](link.png)");
  markdown.copy(true);
  assert(!app.clipboard()->mimeData()->html().contains("<img"));
  assert(app.clipboard()->text().contains("unsafe"));
  edit.setPlainText("```\n![](example.png)\n```\n`![](inline.png)`");
  markdown.copy(true);
  assert(app.clipboard()->text().contains("![](example.png)"));
  assert(app.clipboard()->text().contains("![](inline.png)"));
  edit.setPlainText(QString("This is some text for wrapping. ").repeated(25) + "\nLast");
  app.processEvents();
  const auto firstHeight = layout->blockBoundingRect(doc->firstBlock()).height();
  edit.resize(230, 140);
  app.processEvents();
  assert(layout->blockBoundingRect(doc->firstBlock()).height() > firstHeight);
  edit.moveCursor(QTextCursor::End);
  edit.ensureCursorVisible();
  app.processEvents();
  assert(edit.verticalScrollBar()->value() > 0);
  assert(edit.viewport()->rect().contains(edit.cursorRect().center()));
  assert(edit.cursorForPosition(edit.cursorRect().center()).atEnd());
  edit.setPlainText(QString("A sample paragraph.\n").repeated(1000));
  edit.moveCursor(QTextCursor::Start);
  edit.insertPlainText("```\n");
  const auto penultimate = doc->lastBlock().previous();
  assert(!penultimate.layout()->formats().isEmpty());
  edit.undo();
  assert(penultimate.layout()->formats().isEmpty());
  const QString live = "### Harbor\n- **bold** and `code` [chart](https://example.org)\n"
                       "```cpp\nint depth = 8;\n```\nEnd";
  edit.setPlainText(live);
  edit.moveCursor(QTextCursor::End);
  app.processEvents();
  const auto heading = doc->firstBlock();
  const auto list = heading.next();
  const auto opening = list.next();
  const auto closing = opening.next().next();
  auto x = [](QTextBlock block, int pos) {
    return block.layout()->lineAt(0).cursorToX(pos);
  };
  auto move = [&](int anchor, int position) {
    QTextCursor c(doc);
    c.setPosition(anchor);
    c.setPosition(position, QTextCursor::KeepAnchor);
    edit.setTextCursor(c);
    app.processEvents();
    assert(edit.toPlainText() == live);
    assert(!doc->isModified() && !doc->isUndoAvailable());
  };
  assert(x(heading, 4) < 1);
  const int tick = list.text().indexOf('`');
  const auto folded = layout->blockBoundingRect(opening).height();
  assert(x(list, tick + 1) - x(list, tick) < 1);
  move(3, 3);
  assert(x(heading, 4) > 10);
  const int inside = live.indexOf("code");
  move(inside, inside);
  assert(x(heading, 4) < 1);
  assert(x(list, tick + 1) - x(list, tick) > 1);
  assert(x(list, 4) - x(list, 2) < 1);
  assert(edit.cursorForPosition(edit.cursorRect().center()).position() == inside);
  move(inside, live.indexOf("bold"));
  assert(x(list, 4) - x(list, 2) > 1);
  const int code = live.indexOf("depth");
  move(code, code);
  assert(layout->blockBoundingRect(opening).height() > folded);
  assert(layout->blockBoundingRect(closing).height() > folded);
  move(0, 0);
  assert(layout->blockBoundingRect(opening).height() == folded);
  assert(layout->blockBoundingRect(closing).height() == folded);
  return 0;
}
