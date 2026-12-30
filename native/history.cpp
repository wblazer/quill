#include "history.hpp"
#include <QSet>

void History::reset() {
  text = edit->document()->toRawText();
  text.replace(QChar::ParagraphSeparator, '\n');
  head = 0;
  nodes = {Point{}};
  nodes.first().time = QDateTime::currentDateTime();
  bytes = 0;
  grouping = false;
  boundary();
}

void History::boundary(bool enteringInsert) {
  if (enteringInsert && grouping)
    return;
  current.ranges.clear();
  for (const auto &cursor : enteringInsert ? modal->insertSelections() : modal->selections())
    current.ranges.append({cursor.anchor(), cursor.position()});
  current.primary = modal->primaryIndex();
  if (grouping) {
    nodes[head].after = current;
    bytes += current.cost();
  }
  grouping = false;
}

bool History::record(int at, int removed, int added) {
  auto c = edit->textCursor();
  int end = edit->document()->characterCount() - 1;
  c.setPosition(qMin(at, end));
  c.setPosition(qMin(at + added, end), QTextCursor::KeepAnchor);
  Change d{at, text.mid(at, removed),
           c.selectedText().replace(QChar::ParagraphSeparator, '\n')};
  if (d.before == d.after)
    return false;
  text.replace(at, removed, d.after);
  if (!grouping) {
    if (nodes.size() > 20000 || bytes > 64 * 1024 * 1024) {
      nodes = {Point{}};
      head = 0;
      bytes = 0;
    }
    Point point;
    point.before = current;
    bytes += current.cost();
    point.parent = head;
    point.time = QDateTime::currentDateTime();
    nodes[head].redo = nodes.size();
    head = nodes.size();
    nodes.append(point);
    grouping = true;
  }
  bytes += (d.before.size() + d.after.size()) * 2 + sizeof(Change);
  auto &list = nodes[head].changes;
  if (!list.isEmpty() && d.before.isEmpty() &&
      list.last().at + list.last().after.size() == at)
    list.last().after += d.after;
  else
    list.append(d);
  return true;
}

void History::apply(int index, bool forward) {
  const auto &ds = nodes.at(index).changes;
  auto c = edit->textCursor();
  for (int i = 0; i < ds.size(); ++i) {
    const auto &d = ds.at(forward ? i : ds.size() - 1 - i);
    const auto &from = forward ? d.before : d.after;
    const auto &to = forward ? d.after : d.before;
    c.setPosition(d.at);
    c.setPosition(d.at + from.size(), QTextCursor::KeepAnchor);
    c.insertText(to);
    text.replace(d.at, from.size(), to);
  }
  nodes[nodes[index].parent].redo = index;
  head = forward ? index : nodes[index].parent;
  current = forward ? nodes[index].after : nodes[index].before;
}

bool History::go(int index) {
  if (index < 0 || index >= nodes.size() || index == head)
    return false;
  boundary();
  QSet<int> ancestors;
  for (int i = head; i >= 0; i = nodes[i].parent)
    ancestors.insert(i);
  QList<int> path;
  while (!ancestors.contains(index)) {
    path.append(index);
    index = nodes[index].parent;
  }
  while (head != index)
    apply(head, false);
  while (!path.empty())
    apply(path.takeLast(), true);
  auto c = edit->textCursor();
  QList<QTextCursor> cursors;
  for (const auto &[anchor, pos] : std::as_const(current.ranges)) {
    c.setPosition(anchor);
    c.setPosition(pos, QTextCursor::KeepAnchor);
    cursors.append(c);
  }
  if (modal->mode() != "SELECT")
    modal->reset();
  if (!cursors.isEmpty())
    modal->restore(cursors, current.primary);
  return true;
}

int History::target(QString action) const {
  if (action == "undo")
    return nodes[head].parent;
  if (action == "redo")
    return nodes[head].redo;
  return head + (action == "later" ? 1 : -1);
}

QStringList History::labels() const {
  QStringList result;
  for (int i = 0; i < nodes.size(); ++i) {
    auto &p = nodes.at(i);
    QString preview;
    if (i) {
      auto &d = p.changes.first();
      preview = d.after.isEmpty() ? "− " + d.before.left(44)
                                  : "+ " + d.after.left(44);
    }
    result << QString("%1 %2   %3   %4")
                  .arg(i == head ? "●" : "  ")
                  .arg(i)
                  .arg(i ? p.time.toString("HH:mm:ss") : "Opened")
                  .arg(preview.simplified());
  }
  return result;
}
