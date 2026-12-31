#include "caret.hpp"
#include "markdown.hpp"

#include <QApplication>
#include <QScrollBar>
#include <QTextBlock>
#include <QTextEdit>
#include <cassert>

int main(int argc, char **argv) {
  QApplication app(argc, argv);
  QTextEdit edit;
  Markdown markdown(&edit);
  edit.resize(320, 250);
  edit.setFont(QFont("DejaVu Sans", 16));
  auto palette = edit.palette();
  const QColor highlight("#51496b"), ink("#f4efff"), base("#201e24");
  palette.setColor(QPalette::Highlight, highlight);
  palette.setColor(QPalette::HighlightedText, ink);
  palette.setColor(QPalette::Base, base);
  palette.setColor(QPalette::Text, ink);
  edit.setPalette(palette);
  edit.setCursorWidth(0);
  markdown.spacing(12);
  edit.show();
  auto *doc = edit.document();
  auto range = [&](int a, int b) {
    QTextCursor cursor(doc);
    cursor.setPosition(a);
    cursor.setPosition(b, QTextCursor::KeepAnchor);
    return cursor;
  };
  QTextCharFormat head;
  head.setProperty(HeadBlock, true);
  head.setBackground(ink);
  head.setForeground(base);
  auto capture = [&] {
    app.processEvents();
    return edit.viewport()->grab().toImage();
  };
  edit.setPlainText("something\n\n\nthing\n\n");
  edit.setTextCursor(range(0, 19));
  edit.setExtraSelections({{range(18, 19), head}});
  auto image = capture();
  auto checkGap = [&](int block, int line, int column, QColor color) {
    const auto *layout = doc->findBlockByNumber(block).layout();
    const auto row = layout->lineAt(line);
    const int y = qRound(layout->position().y() + row.y() + row.height())
                  - edit.verticalScrollBar()->value();
    const int x = qRound(layout->position().x()) + column;
    for (int i = 0; i < 12; ++i)
      assert(image.pixelColor(x, y + i) == color);
  };
  for (int i = 0; i < 4; ++i)
    checkGap(i, 0, 1, highlight);
  checkGap(4, 0, 1, base);
  const auto pos = doc->findBlockByNumber(4).layout()->position().toPoint();
  assert(image.pixelColor(pos + QPoint(1, 2)) == ink);

  edit.setTextCursor(range(19, 0));
  edit.setExtraSelections({{range(0, 1), head}});
  image = capture();
  for (int i = 0; i < 4; ++i)
    checkGap(i, 0, 1, highlight);

  QTextCharFormat secondary;
  secondary.setBackground(highlight);
  edit.setTextCursor(range(0, 10));
  edit.setExtraSelections({{range(10, 12), secondary}});
  image = capture();
  checkGap(0, 0, 1, base);
  checkGap(1, 0, 1, highlight);
  checkGap(2, 0, 1, base);

  edit.setExtraSelections({});
  edit.setPlainText("something\nsomething");
  edit.setTextCursor(range(2, 16));
  image = capture();
  const auto row = doc->firstBlock().layout()->lineAt(0);
  checkGap(0, 0, 1, base);
  checkGap(0, 0, qRound(row.cursorToX(3)), highlight);
  checkGap(0, 0, qRound(row.cursorToX(8)), base);

  edit.setPlainText(QString("something ").repeated(120));
  edit.selectAll();
  capture();
  auto *layout = doc->firstBlock().layout();
  assert(layout->lineCount() > 4);
  edit.verticalScrollBar()->setValue(qRound(layout->lineAt(3).y()));
  image = capture();
  assert(edit.verticalScrollBar()->value() > 0);
  checkGap(0, 3, 1, highlight);

  edit.setFont(QFont("DejaVu Sans Mono", 16));
  edit.setPlainText("\n\n\n\n");
  const int width = qMax(3, QFontMetrics(doc->defaultFont()).horizontalAdvance(u'i'));
  for (bool reverse : {false, true}) {
    edit.setTextCursor(reverse ? range(4, 0) : range(0, 4));
    const int active = reverse ? 0 : 3;
    edit.setExtraSelections({{range(active, active + 1), head}});
    image = capture();
    for (int i = 0; i < 4; ++i) {
      const auto *layout = doc->findBlockByNumber(i).layout();
      const auto pos = layout->position().toPoint();
      const int height = qRound(layout->lineAt(0).height());
      for (int y = 0; y < height + 12; ++y) {
        const QColor fill = y < height ? (i == active ? ink : highlight)
                                       : (i == 3 ? base : highlight);
        for (int x = -1; x <= width; ++x)
          assert(image.pixelColor(pos + QPoint(x, y)) == (x < 0 || x == width ? base : fill));
      }
    }
  }
}
