#pragma once

#include <QMap>
#include <QRegularExpression>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <utility>

namespace Lists {

struct Context : QTextBlockUserData {
  QString incomingFence, fence;

  bool inCode() const { return !incomingFence.isEmpty() || !fence.isEmpty(); }

  void advance(const QString &source) {
    static const QRegularExpression boundary(R"(^ {0,3}(`{3,}|~{3,})(.*)$)");
    incomingFence = fence;
    auto match = boundary.match(source);
    if (!match.hasMatch())
      return;
    if (fence.isEmpty())
      fence = match.captured(1);
    else if (match.captured(1).startsWith(fence) && match.captured(2).trimmed().isEmpty())
      fence.clear();
  }
};

inline bool inCode(QTextBlock block) {
  if (auto *data = dynamic_cast<Context *>(block.userData()))
    return data->inCode();
  Context context;
  for (auto b = block.document()->begin(); b.isValid(); b = b.next()) {
    context.advance(b.text());
    if (b == block)
      break;
  }
  return context.inCode();
}

struct Item {
  QString indent, marker;
  int body = 0, check = -1;
  bool checked = false;

  explicit Item(const QString &source) {
    static const QRegularExpression prefix(
        R"(^([ \t]*)(?:([-+*]|[0-9]{1,9}[.)])[ \t]+(?:\[([ xX])\](?:[ \t]+|$))?)?)");
    auto match = prefix.match(source);
    indent = match.captured(1);
    marker = match.captured(2);
    body = match.capturedEnd();
    check = match.capturedStart(3);
    checked = check >= 0 && source[check] != ' ';
  }

  bool numbered() const { return marker.size() > 1; }
  int nextNumber() const { return marker.chopped(1).toInt() + 1; }
};

inline bool enter(QTextCursor &cursor) {
  auto block = cursor.document()->findBlock(cursor.selectionStart());
  const auto source = block.text();
  Item item(source);
  if (item.marker.isEmpty() || cursor.selectionStart() < block.position() + item.body ||
      cursor.selectionEnd() >= block.position() + block.length() || inCode(block))
    return false;
  if (item.body == source.size()) {
    cursor.setPosition(block.position() + item.indent.size());
    cursor.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
    cursor.removeSelectedText();
  } else {
    auto prefix = source.left(item.body);
    if (item.check >= 0)
      prefix[item.check] = ' ';
    if (item.numbered()) {
      const int digits = item.marker.size() - 1;
      prefix.replace(item.indent.size(), digits,
                     QString::number(item.nextNumber()).rightJustified(digits, '0'));
    }
    cursor.insertText('\n' + prefix);
  }
  return true;
}

enum Action { Cycle, Toggle };

inline void change(QList<QTextCursor> &ranges, Action action, QTextBlock clicked = {}) {
  if (ranges.isEmpty())
    return;
  struct Endpoint {
    QTextBlock block;
    int column, length;
    Endpoint(QTextDocument *doc, int pos)
        : block(doc->findBlock(pos)), column(pos - block.position()), length(block.length()) {}
    int position(bool selection) const {
      if (length == block.length() || (selection && column == 0))
        return block.position() + column;
      Item item(block.text());
      if (column < item.indent.size())
        return block.position() + column;
      return block.position() + qMax(item.body, column + block.length() - length);
    }
  };
  QList<QPair<Endpoint, Endpoint>> ends;
  for (const auto &c : std::as_const(ranges))
    ends.append({{c.document(), c.anchor()}, {c.document(), c.position()}});
  QMap<int, QTextBlock> rows;
  if (clicked.isValid())
    rows.insert(clicked.blockNumber(), clicked);
  else
    for (const auto &c : std::as_const(ranges)) {
      auto block = c.document()->findBlock(c.selectionStart());
      do {
        rows.insert(block.blockNumber(), block);
        block = block.next();
      } while (block.isValid() && block.position() < c.selectionEnd());
    }
  QTextCursor edit(ranges.first().document());
  edit.beginEditBlock();
  for (const auto &block : std::as_const(rows)) {
    if (inCode(block))
      continue;
    Item item(block.text());
    if (action == Toggle) {
      if (item.check >= 0) {
        edit.setPosition(block.position() + item.check);
        edit.setPosition(edit.position() + 1, QTextCursor::KeepAnchor);
        edit.insertText(item.checked ? " " : "x");
      }
      continue;
    }
    QString replacement;
    if (item.marker.isEmpty())
      replacement = "- ";
    else if (item.check < 0 && item.numbered())
      replacement = "- [ ] ";
    else if (item.check < 0) {
      Item previous(block.previous().isValid() ? block.previous().text() : QString());
      int number = previous.numbered() && previous.indent == item.indent
                       ? previous.nextNumber() : 1;
      replacement = QString::number(number) + ". ";
    }
    edit.setPosition(block.position() + item.indent.size());
    edit.setPosition(block.position() + item.body, QTextCursor::KeepAnchor);
    edit.insertText(replacement);
  }
  edit.endEditBlock();
  for (int i = 0; i < ranges.size(); ++i) {
    const auto &[anchor, head] = ends.at(i);
    bool selection = anchor.block != head.block || anchor.column != head.column;
    ranges[i].setPosition(anchor.position(selection));
    ranges[i].setPosition(head.position(selection), QTextCursor::KeepAnchor);
  }
}

}
