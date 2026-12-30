#include "modal.hpp"
#include "caret.hpp"
#include "list.hpp"
#include "core.h"

#include <QKeyEvent>
#include <QApplication>
#include <QClipboard>
#include <QMimeData>
#include <QPointer>
#include <QTextLayout>
#include <QRegularExpression>
#include <QScopedValueRollback>
#include <QScrollBar>
#include <QTextBlock>
#include <QTextBoundaryFinder>
#include <QTextEdit>
#include <algorithm>
#include <cwchar>

namespace {
using Cursor = QTextCursor;
using Cursors = QList<Cursor>;
enum Mode { Normal, Insert, Select };
constexpr int Alt = 0x110000, AltShift = 0x120000;
constexpr int MarkdownIndent = 2;
constexpr int Inside = 'm' * 256 + 'i', Around = 'm' * 256 + 'a';
constexpr int Surround = 'm' * 256 + 's', Unwrap = 'm' * 256 + 'd';

QString delimiters(QChar ch) {
  const QString pairs = "()[]{}<>";
  int i = pairs.indexOf(ch);
  return i < 0 ? QString(2, ch) : pairs.mid(i - i % 2, 2);
}

QString plain(const Cursor &c) { return c.selectedText().replace(QChar::ParagraphSeparator, '\n'); }

int lineEnd(const QTextBlock &block) { return block.position() + block.length() - 1; }

int firstText(const QTextBlock &block) {
  const QString text = block.text();
  int offset = 0;
  while (offset < text.size() && text[offset].isSpace())
    ++offset;
  return block.position() + offset;
}

int graphemes(const QString &text) {
  QTextBoundaryFinder finder(QTextBoundaryFinder::Grapheme, text);
  int count = 0;
  while (finder.toNextBoundary() >= 0)
    ++count;
  return count;
}

int column(const QTextBlock &block, int count) {
  const auto text = block.text();
  QTextBoundaryFinder finder(QTextBoundaryFinder::Grapheme, text);
  while (count-- > 0)
    if (finder.toNextBoundary() < 0)
      return lineEnd(block);
  return block.position() + finder.position();
}

int visualColumn(const QTextBlock &block, int limit, bool fromColumn) {
  const auto text = block.text();
  QTextBoundaryFinder finder(QTextBoundaryFinder::Grapheme, text);
  int col = 0, offset = 0;
  while (offset < text.size() && (fromColumn ? col : offset) < limit) {
    const int next = finder.toNextBoundary();
    if (next < 0)
      break;
    const auto ch = text.at(offset);
    const auto cp = ch.isHighSurrogate() && offset + 1 < next
                        ? QChar::surrogateToUcs4(ch, text.at(offset + 1))
                        : ch.unicode();
    const int width = ch == '\t' ? 4 - col % 4 : std::max(1, wcwidth(cp));
    if (fromColumn && col + width > limit)
      break;
    col += width;
    offset = next;
  }
  return fromColumn ? block.position() + offset : col;
}

struct Command {
  int prefix = 0;
  int key = 0;
  int count = 1;
  int reg = 0;
  QString text;
};
} // namespace

struct Modal::Engine {
  Modal *owner;
  QTextEdit *edit;
  quill_State state{};
  Cursors ranges;
  Cursors insertAnchors;
  QList<int> columns;
  QHash<int, QStringList> registers;
  bool updating = false;
  bool repeating = false;
  Command last;
  Command find;
  struct Input {
    QString text;
    Cursor::MoveOperation move = Cursor::NoMove;
  };
  QList<Input> typed;
  QHash<int, QPointer<const QMimeData>> clipboardData;
  int primary = 0;

  Engine(Modal *owner, QTextEdit *edit) : owner(owner), edit(edit) {}
  QTextDocument *doc() const { return edit->document(); }
  int end() const { return doc()->characterCount() - 1; }
  Cursor at(int p) const {
    Cursor c(doc());
    c.setPosition(std::clamp(p, 0, end()));
    return c;
  }
  Cursor span(int a, int b) const {
    auto c = at(a);
    c.setPosition(std::clamp(b, 0, end()), Cursor::KeepAnchor);
    return c;
  }
  int step(int p, int dir) const {
    auto c = at(p);
    c.movePosition(dir < 0 ? Cursor::PreviousCharacter : Cursor::NextCharacter);
    return c.position();
  }
  int head(const Cursor &c) const {
    return c.position() > c.anchor() ? step(c.position(), -1) : c.position();
  }
  int anchor(const Cursor &c) const {
    return c.position() < c.anchor() ? step(c.anchor(), -1) : c.anchor();
  }
  Cursor inclusive(int a, int b) const {
    return a <= b ? span(a, step(b, 1)) : span(step(a, 1), b);
  }
  Cursor point(int p) const { return inclusive(p, p); }

  void normalize() {
    if (ranges.size() < 2) {
      primary = 0;
      return;
    }
    const auto active = ranges.at(primary).selectionStart();
    std::sort(ranges.begin(), ranges.end(),
              [](auto &a, auto &b) { return a.selectionStart() < b.selectionStart(); });
    Cursors merged;
    for (const auto &c : std::as_const(ranges)) {
      if (!merged.empty() && (merged.last().selectionEnd() > c.selectionStart() ||
                              merged.last().selectionStart() == c.selectionStart())) {
        auto &prev = merged.last();
        const int stop = std::max(c.selectionEnd(), prev.selectionEnd());
        prev = prev.position() < prev.anchor() ? span(stop, prev.selectionStart())
                                                : span(prev.selectionStart(), stop);
      } else
        merged.append(c);
      if (c.selectionStart() == active)
        primary = merged.size() - 1;
    }
    ranges.swap(merged);
  }

  void sync() {
    if (updating)
      return;
    const auto c = edit->textCursor();
    if (!ranges.empty() && ranges[primary].document() == doc() &&
        ranges[primary].position() == c.position() && ranges[primary].anchor() == c.anchor())
      return;
    ranges = {c};
    columns.clear();
    insertAnchors.clear();
    primary = 0;
  }
  void paint() {
    QScopedValueRollback guard(updating, true);
    const int width = state.mode == Insert ? 1 : 0;
    if (edit->cursorWidth() != width) {
      edit->setCursorWidth(width);
      edit->viewport()->update();
    }
    normalize();
    QList<QTextEdit::ExtraSelection> extra;
    QTextCharFormat selection;
    selection.setBackground(edit->palette().highlight());
    selection.setForeground(edit->palette().highlightedText());
    for (int i = 0; i < ranges.size(); ++i) {
      const auto &c = ranges[i];
      if (c.hasSelection() && i != primary)
        extra.append({c, selection});
      if (edit->isReadOnly() || (state.mode == Insert && i == primary))
        continue;
      QTextCharFormat caret;
      QColor ink = edit->palette().text().color();
      if (i != primary)
        ink.setAlpha(175);
      caret.setBackground(ink);
      caret.setForeground(ink.lightness() > 128 ? QColor("#181818") : QColor("#fafafa"));
      caret.setProperty(state.mode == Insert ? InsertBar : HeadBlock, true);
      extra.append({point(head(c)), caret});
    }
    edit->setExtraSelections(extra);
    const auto actual = edit->textCursor();
    if (actual.position() != ranges[primary].position() ||
        actual.anchor() != ranges[primary].anchor())
      edit->setTextCursor(ranges[primary]);
    if (owner->selectionChanged)
      owner->selectionChanged();
  }

  int kind(int p, bool big) const {
    if (p >= end())
      return -1;
    const auto ch = doc()->characterAt(p);
    if (ch.isSpace())
      return 0;
    return big || ch.isLetterOrNumber() || ch == '_' ? 1 : 2;
  }
  void word(int &start, int &pos, int dir, bool big, bool toEnd) const {
    start = pos;
    auto newline = [&](int p) { return doc()->characterAt(p) == QChar::ParagraphSeparator; };
    int next = step(pos, dir);
    while (next != pos && next < end() && newline(next)) {
      pos = next;
      next = step(pos, dir);
    }
    if (newline(pos) && next == end() && dir > 0) {
      start = pos = end();
      return;
    }
    bool first = true;
    while (next != pos && next < end()) {
      if (newline(pos) || newline(next) ||
          !quill_word(kind(pos, big) == 0 ? 2 : 1, kind(pos, big), kind(next, big),
                      toEnd || dir < 0)) {
        if (!first)
          break;
        start = next;
      }
      first = false;
      pos = next;
      next = step(pos, dir);
    }
  }
  int paired(int p) const {
    const QString pairs = "()[]{}<>";
    int index = pairs.indexOf(doc()->characterAt(p));
    if (index < 0)
      return p;
    int dir = index % 2 ? -1 : 1, depth = 1;
    for (int i = p + dir; i >= 0 && i < end(); i += dir) {
      const auto ch = doc()->characterAt(i);
      if (ch == pairs[index])
        ++depth;
      if (ch == pairs[index + dir] && --depth == 0)
        return i;
    }
    return p;
  }
  Cursor object(const Cursor &c, const Command &cmd) const {
    const int p = head(c);
    const bool around = cmd.prefix != Inside;
    if (cmd.key == 'w' || cmd.key == 'W') {
      const bool big = cmd.key == 'W';
      int start = p, stop = step(p, 1);
      while (start > 0 && kind(step(start, -1), big) == kind(p, big))
        start = step(start, -1);
      while (stop < end() && kind(stop, big) == kind(p, big))
        stop = step(stop, 1);
      if (around) {
        while (stop < end() && kind(stop, big) == 0 &&
               doc()->characterAt(stop) != QChar::ParagraphSeparator)
          stop = step(stop, 1);
      }
      return span(start, stop);
    }
    if (cmd.key == 'p') {
      auto first = doc()->findBlock(p), lastBlock = first;
      while (first.previous().isValid() && !first.previous().text().trimmed().isEmpty())
        first = first.previous();
      while (lastBlock.next().isValid() && !lastBlock.next().text().trimmed().isEmpty())
        lastBlock = lastBlock.next();
      if (around)
        while (lastBlock.next().isValid() && lastBlock.next().text().trimmed().isEmpty())
          lastBlock = lastBlock.next();
      return span(first.position(), lineEnd(lastBlock) + int(around));
    }
    if (cmd.text.size() != 1)
      return {};
    auto pair = delimiters(cmd.text.front());
    int depth = 0, count = cmd.count;
    for (int i = p; i >= 0; --i) {
      const QChar ch = doc()->characterAt(i);
      if (ch == pair[0]) {
        if (depth > 0) {
          --depth;
          continue;
        }
        if (--count > 0)
          continue;
        int j = i + 1;
        if (pair[0] != pair[1])
          j = paired(i);
        else
          while (j < end() && doc()->characterAt(j) != pair[1])
            ++j;
        if (j <= i || j >= end() || j < p)
          return {};
        return span(i + int(!around), j + int(around));
      }
      if (ch == pair[1] && i < p)
        ++depth;
    }
    return {};
  }
  Cursor motion(const Cursor &c, const Command &cmd, int preferred = -1) const {
    int p = head(c), a = anchor(c);
    const int k = cmd.key, n = cmd.count, prefix = cmd.prefix;
    bool extend = state.mode == Select;
    const auto block = doc()->findBlock(p);
    if (prefix == 'g') {
      switch (k) {
      case 'g':
        p = doc()->findBlockByNumber(std::min(n, doc()->blockCount()) - 1).position();
        break;
      case 'e':
        p = end();
        break;
      case 'h':
        p = block.position();
        break;
      case 'l':
        p = std::max(block.position(), step(lineEnd(block), -1));
        break;
      case 's':
        p = firstText(block);
        break;
      case 'j':
      case 'k': {
        int row = std::clamp(block.blockNumber() + (k == 'j' ? n : -n), 0, doc()->blockCount() - 1);
        p = visualColumn(doc()->findBlockByNumber(row), preferred, true);
        break;
      }
      default:
        return c;
      }
    } else if (prefix == Inside || prefix == Around) {
      auto selection = object(c, cmd);
      return selection.isNull() ? c : selection;
    } else if (prefix == 'm' && k == 'm') {
      p = paired(p);
    } else if (prefix && QString("fFtT").contains(QChar(prefix))) {
      int dir = prefix == 'f' || prefix == 't' ? 1 : -1;
      auto t = at(p);
      if (dir > 0)
        t.setPosition(step(p, 1));
      for (int i = 0; i < n; ++i) {
        t = doc()->find(cmd.text, t,
                        QTextDocument::FindCaseSensitively |
                            (dir < 0 ? QTextDocument::FindBackward : QTextDocument::FindFlags()));
        if (t.isNull())
          return c;
      }
      if (!extend)
        a = p;
      extend = true;
      p = t.selectionStart();
      if (prefix == 't' || prefix == 'T')
        p = step(p, -dir);
    } else if ((prefix == '[' || prefix == ']') && k == 'h') {
      int dir = prefix == '[' ? -1 : 1;
      auto b = block;
      for (int j = 0; j < n; ++j) {
        do
          b = dir > 0 ? b.next() : b.previous();
        while (b.isValid() && !b.text().startsWith('#'));
        if (!b.isValid())
          break;
        p = b.position();
      }
    } else if (prefix)
      return c;
    else if (QString("wWbBeE").contains(QChar(k))) {
      bool back = k == 'b' || k == 'B', toEnd = k == 'e' || k == 'E';
      int start = p;
      for (int i = 0; i < n; ++i) {
        const int previous = p;
        word(start, p, back ? -1 : 1, QChar(k).isUpper(), toEnd);
        if (p == previous)
          break;
        if (!extend)
          a = start;
      }
      extend = true;
    } else if (k == 'x' || k == 'X') {
      auto first = doc()->findBlock(c.selectionStart());
      auto lastBlock = doc()->findBlock(std::max(c.selectionStart(), c.selectionEnd() - 1));
      int lines = k == 'X' ? 0 : n - 1;
      if (k == 'x' && c.selectionStart() == first.position() &&
          c.selectionEnd() > lineEnd(lastBlock))
        ++lines;
      while (lines-- && lastBlock.next().isValid())
        lastBlock = lastBlock.next();
      return span(first.position(), lineEnd(lastBlock) + 1);
    } else if (k == 'G') {
      p = doc()->findBlockByNumber(std::min(n, doc()->blockCount()) - 1).position();
    } else if (k == 'j' || k == 'k') {
      auto t = at(p);
      t.movePosition(k == 'j' ? Cursor::Down : Cursor::Up, Cursor::MoveAnchor, n);
      const auto target = t.block();
      if (block.layout()->lineCount() <= 1 && target.layout()->lineCount() <= 1)
        p = visualColumn(target, preferred, true);
      else
        p = t.position();
    } else if (k == 'h' || k == 'l') {
      auto t = at(p);
      t.movePosition(k == 'h' ? Cursor::PreviousCharacter : Cursor::NextCharacter,
                     Cursor::MoveAnchor, n);
      p = t.position();
    } else if (k == ';')
      extend = false;
    else if (k == '{' || k == '}') {
      auto b = block;
      for (int i = 0; i < n; ++i) {
        bool inText = false;
        while (b.isValid()) {
          b = k == '}' ? b.next() : b.previous();
          if (!b.isValid()) {
            p = k == '}' ? end() : 0;
            break;
          }
          p = b.position();
          if (!b.text().trimmed().isEmpty())
            inText = true;
          else if (inText)
            break;
        }
      }
    } else
      return c;
    quill_Span result;
    quill_span(&result, a, p, extend);
    return inclusive(result.anchor, result.head);
  }

  void invoke(const QString &name) {
    if (owner->action)
      owner->action(name);
  }

  Cursors matches(const Cursors &scope, const QRegularExpression &re, bool split) const {
    Cursors result;
    if (!re.isValid() || re.pattern().isEmpty())
      return result;
    for (const auto &c : scope) {
      const auto text = plain(c);
      auto matches = re.globalMatch(text);
      int offset = c.selectionStart(), prev = 0;
      while (matches.hasNext()) {
        const auto match = matches.next();
        int start = match.capturedStart(), stop = match.capturedEnd();
        if (split && start > prev)
          result.append(span(offset + prev, offset + start));
        if (!split && start < stop)
          result.append(span(offset + start, offset + stop));
        prev = stop;
      }
      if (split && prev < text.size())
        result.append(span(offset + prev, c.selectionEnd()));
    }
    return result;
  }

  void regex(const QString &pattern, bool split) {
    QRegularExpression re(pattern, QRegularExpression::UseUnicodePropertiesOption);
    auto result = matches(ranges, re, split);
    if (result.empty())
      return;
    primary = 0;
    ranges.swap(result);
    paint();
  }

  void change(const Command &cmd);
  void run(Command cmd);
  void leaveInsert() {
    quill_enter(&state, Normal);
    for (int i = 0; i < ranges.size(); ++i) {
      auto &c = ranges[i];
      if (insertAnchors.size() == ranges.size()) {
        const auto mark = insertAnchors[i].position();
        c = mark == c.position() ? point(mark) : span(mark, c.position());
      } else {
        c = point(c.position());
      }
    }
    insertAnchors.clear();
  }
  bool insert(Input input);
  bool key(QKeyEvent *event);
};

Modal::Modal(QTextEdit *edit) : QObject(edit), engine(std::make_unique<Engine>(this, edit)) {
  connect(edit, &QTextEdit::cursorPositionChanged, this, &Modal::refresh);
  reset();
}
Modal::~Modal() = default;
void Modal::reset() {
  quill_enter(&engine->state, Normal);
  engine->ranges.clear();
  refresh();
}
QList<QTextCursor> Modal::selections() const { return engine->ranges; }
QList<QTextCursor> Modal::insertSelections() const {
  auto ranges = engine->ranges;
  if (engine->insertAnchors.size() == ranges.size()) {
    for (int i = 0; i < ranges.size(); ++i) {
      const auto &mark = engine->insertAnchors[i];
      int pos = ranges[i].position();
      if (mark.keepPositionOnInsert())
        pos = engine->step(pos, 1);
      ranges[i] = engine->span(mark.position(), pos);
    }
  }
  return ranges;
}
int Modal::primaryIndex() const { return engine->primary; }
QString Modal::searchPattern() const { return engine->registers.value('/').value(0); }
void Modal::setSearchPattern(const QString &pattern) { engine->registers['/'] = {pattern}; }
void Modal::restore(const QList<QTextCursor> &selections, int primary) {
  engine->ranges = selections;
  engine->primary = primary;
  engine->columns.clear();
  engine->insertAnchors.clear();
  engine->paint();
}
void Modal::refresh() {
  if (engine->updating)
    return;
  engine->sync();
  engine->paint();
}
QString Modal::mode() const {
  switch (engine->state.mode) {
  case Insert:
    return "INSERT";
  case Select:
    return "SELECT";
  default:
    return "NORMAL";
  }
}
QList<QTextCursor> Modal::matches(const QList<QTextCursor> &scope, const QRegularExpression &re) const {
  return engine->matches(scope, re, false);
}
void Modal::regex(QString pattern, bool split) {
  engine->sync();
  engine->regex(pattern, split);
}
bool Modal::key(QKeyEvent *event) { return engine->key(event); }

void Modal::Engine::change(const Command &cmd) {
  const int k = cmd.prefix == 'r'                                ? 'r'
                : cmd.prefix == Surround || cmd.prefix == Unwrap ? cmd.prefix
                                                                 : cmd.key;
  if (edit->isReadOnly() && k != 'y')
    return;
  const bool yank = k == 'y' || k == 'd' || k == 'c';
  const bool paste = k == 'p' || k == 'P' || k == 'R';
  const bool clipboard = cmd.reg == '+' || cmd.reg == '*';
  const auto channel = cmd.reg == '*' ? QClipboard::Selection : QClipboard::Clipboard;
  if (paste && clipboard) {
    const auto data = QApplication::clipboard()->mimeData(channel);
    if (!data || !data->hasText() || data->hasImage()) {
      if (data && data->hasImage()) {
        if (k != 'R')
          edit->setTextCursor(at(k == 'p' ? ranges[primary].selectionEnd() : ranges[primary].selectionStart()));
        invoke("paste");
        owner->reset();
      }
      return;
    }
    if (clipboardData.value(cmd.reg) != data)
      registers[cmd.reg] = {data->text()};
  }
  if (paste && registers.value(cmd.reg).isEmpty())
    return;
  if (!repeating && k < 128 && QString("iaIAoOc").contains(QChar(k))) {
    last = cmd;
    typed.clear();
  }
  if (yank && cmd.reg != '_') {
    QStringList values;
    for (const auto &c : std::as_const(ranges))
      values.append(plain(c.hasSelection() ? c : point(c.position())));
    if (clipboard) {
      if (cmd.prefix == ' ' && cmd.text == "Y")
        values = {values.at(primary)};
      auto *mime = new QMimeData;
      mime->setText(values.join('\n'));
      clipboardData[cmd.reg] = mime;
      QApplication::clipboard()->setMimeData(mime, channel);
    }
    registers[cmd.reg] = values;
  }
  quill_enter(&state, k == Surround ? Normal : quill_mode(state.mode, k));
  if (state.mode == Insert) {
    insertAnchors.clear();
    if (k == 'i' || k == 'a') {
      for (const auto &c : std::as_const(ranges)) {
        const auto selected = c.hasSelection() ? c : point(c.position());
        auto mark = at(k == 'i' ? selected.selectionEnd() : selected.selectionStart());
        mark.setKeepPositionOnInsert(k == 'a');
        insertAnchors.append(mark);
      }
    }
  }
  if (k == 'y') {
    paint();
    return;
  }
  QScopedValueRollback guard(updating, true);
  auto group = at(0);
  group.beginEditBlock();
  QSet<int> lines;
  for (int i = ranges.size() - 1; i >= 0; --i) {
    auto &c = ranges[i];
    if (!c.hasSelection())
      c = point(c.position());
    const auto block = doc()->findBlock(head(c));
    const int start = c.selectionStart(), stop = c.selectionEnd();
    if (k == Surround) {
      const auto pair = delimiters(cmd.text.front());
      at(stop).insertText(pair.right(1));
      at(start).insertText(pair.left(1));
      c = span(start, stop + 2);
    } else if (k == Unwrap) {
      auto outer = object(c, cmd);
      if (outer.isNull() || outer.selectionEnd() - outer.selectionStart() < 2)
        continue;
      const int left = outer.selectionStart(), right = outer.selectionEnd() - 1;
      span(right, right + 1).removeSelectedText();
      span(left, left + 1).removeSelectedText();
      c = span(left, right - 1);
    } else if (k == 'i' || k == 'a')
      c = at(k == 'i' ? start : stop);
    else if (k == 'I' || k == 'A')
      c = at(k == 'I' ? firstText(block) : lineEnd(block));
    else if (k == 'o' || k == 'O') {
      const QString indent = block.text().left(firstText(block) - block.position());
      int p = k == 'o' ? lineEnd(block) : block.position();
      c = at(p);
      c.insertText((k == 'o' ? "\n" + indent : indent + "\n").repeated(cmd.count));
      const int first = p + indent.size() + (k == 'o');
      c = at(first);
      for (int j = 1; j < cmd.count; ++j)
        ranges.insert(i + j, at(first + j * (indent.size() + 1)));
      if (i < primary || (i == primary && k == 'o'))
        primary += cmd.count - 1;
    } else if (k == 'c' || k == 'd') {
      c.removeSelectedText();
      if (k == 'd')
        c = point(start);
    } else if (paste) {
      const auto values = registers.value(cmd.reg);
      QString value = values[std::min(i, int(values.size()) - 1)].repeated(cmd.count);
      if (k != 'R') {
        if (value.endsWith('\n')) {
          auto b = doc()->findBlock(k == 'p' ? std::max(start, stop - 1) : start);
          if (k == 'P')
            c = at(b.position());
          else if (b.next().isValid())
            c = at(b.next().position());
          else
            c = at(end());
        } else
          c = at(k == 'p' ? stop : start);
      }
      int p = c.selectionStart();
      c.insertText(value);
      c = span(p, c.position());
    } else if (k == '>' || k == '<' || k == 'J') {
      auto first = doc()->findBlock(start);
      auto b = doc()->findBlock(std::max(start, stop - 1));
      if (k == 'J' && b == first && b.next().isValid())
        b = b.next();
      while (b.isValid() && b.position() >= first.position()) {
        const int p = b.position();
        auto prev = b.previous();
        if (!lines.contains(p)) {
          lines.insert(p);
          if (k == '>')
            at(p).insertText(QString(MarkdownIndent * cmd.count, ' '));
          else if (k == '<') {
            int remove = std::min(MarkdownIndent * cmd.count, firstText(b) - p);
            span(p, p + remove).removeSelectedText();
          } else if (p > first.position())
            span(p - 1, firstText(b)).insertText(" ");
        }
        if (b == first)
          break;
        b = prev;
      }
    } else {
      QString value = plain(c);
      if (k == 'r') {
        value.clear();
        for (int pos = start; pos < stop; pos = step(pos, 1))
          value += cmd.text;
      } else if (k == '`')
        value = value.toLower();
      else if (k == Alt + Qt::Key_QuoteLeft)
        value = value.toUpper();
      else {
        QString switched;
        for (const auto ch : value.toUcs4()) {
          const auto cp = QChar::isUpper(ch) ? QChar::toLower(ch) : QChar::toUpper(ch);
          switched += QString::fromUcs4(&cp, 1);
        }
        value = switched;
      }
      c.insertText(value);
      c = span(start, c.position());
    }
  }
  group.endEditBlock();
  paint();
}

bool Modal::Engine::insert(Input input) {
  const auto &text = input.text;
  if (text.isEmpty() && input.move == Cursor::NoMove)
    return false;
  if (!repeating)
    typed.append(input);
  if (!repeating && ranges.size() == 1 && text != "\n")
    return false;
  QScopedValueRollback guard(updating, true);
  auto group = at(0);
  group.beginEditBlock();
  for (auto it = ranges.rbegin(); it != ranges.rend(); ++it) {
    if (input.move != Cursor::NoMove)
      it->movePosition(input.move);
    else if (text == "\b")
      it->deletePreviousChar();
    else if (text == "\x7f")
      it->deleteChar();
    else if (text != "\n" || !Lists::enter(*it))
      it->insertText(text);
  }
  group.endEditBlock();
  paint();
  return true;
}

void Modal::Engine::run(Command cmd) {
  const int k = cmd.key, pref = cmd.prefix;
  if (k != 'j' && k != 'k')
    columns.clear();
  if (pref == ' ') {
    static const QHash<int, QString> actions{{'w', "save"},     {'f', "open"}, {'b', "open"},
                                             {' ', "open"},     {'o', "open"}, {':', "commands"},
                                             {'?', "commands"}, {'y', "copy"}, {'Y', "copy"},
                                             {'p', "paste"},    {'P', "paste"}};
    if (actions.contains(k)) {
      if (k == 'p' || k == 'P' || k == 'y' || k == 'Y') {
        cmd.reg = '+';
        cmd.key = k == 'Y' ? 'y' : k;
        change(cmd);
      } else
        invoke(actions[k]);
    }
    return;
  }
  if (pref == 'r' || pref == Surround || pref == Unwrap) {
    if (cmd.text.isEmpty() || (pref != 'r' && cmd.text.size() != 1))
      return;
    if (pref == Unwrap && QString("wWp").contains(cmd.text))
      return;
    change(cmd);
    return;
  }
  if (pref && QString("ftFTm[]").contains(QChar(pref)))
    find = cmd;
  if (!pref) {
    static const QHash<int, QString> actions{{'u', "undo"},
                                             {'U', "redo"},
                                             {'/', "search"},
                                             {'n', "next"},
                                             {'N', "previous"},
                                             {':', "commandLine"},
                                             {'s', "selectRegex"},
                                             {'S', "splitRegex"},
                                             {Qt::Key_U + Alt, "earlier"},
                                             {Qt::Key_U + AltShift, "later"}};
    if (actions.contains(k)) {
      const int count = k >= Alt || QString("uUnN").contains(QChar(k)) ? cmd.count : 1;
      for (int i = 0; i < count; ++i)
        invoke(actions[k]);
      return;
    }
    if (k == '.') {
      if (last.key && !repeating) {
        QScopedValueRollback guard(repeating, true);
        for (int j = 0; j < cmd.count; ++j) {
          change(last);
          if (state.mode == Insert) {
            for (const auto &text : std::as_const(typed))
              insert(text);
            leaveInsert();
          }
        }
        paint();
      }
      return;
    }
    if (k == Alt + Qt::Key_C || k == Alt + Qt::Key_D) {
      cmd.key = k == Alt + Qt::Key_C ? 'c' : 'd';
      cmd.reg = '_';
      change(cmd);
      return;
    }
    if ((k < Alt && QString("iaIAoOcdyPpR><J`~").contains(QChar(k))) ||
        k == Alt + Qt::Key_QuoteLeft) {
      change(cmd);
      return;
    }
    if (k == 'v')
      quill_enter(&state, quill_mode(state.mode, k));
    else if (k == '%') {
      primary = 0;
      ranges = {span(0, end())};
    } else if (k == ',') {
      ranges = {ranges.at(primary)};
      primary = 0;
    } else if (k == ')' || k == '(')
      primary = (primary + (k == ')' ? 1 : -1) * (cmd.count % ranges.size()) + ranges.size()) % ranges.size();
    else if (k == '_') {
      for (auto &c : ranges) {
        int a = c.selectionStart(), b = c.selectionEnd();
        while (a < b && doc()->characterAt(a).isSpace())
          ++a;
        while (b > a && doc()->characterAt(b - 1).isSpace())
          --b;
        if (a < b)
          c = span(a, b);
      }
    } else if (k == Alt + Qt::Key_Semicolon) {
      for (auto &c : ranges)
        c = span(c.position(), c.anchor());
    } else if (k == AltShift + Qt::Key_Colon || k == AltShift + Qt::Key_Semicolon) {
      for (auto &c : ranges)
        c = span(c.selectionStart(), c.selectionEnd());
    } else if (k == Alt + Qt::Key_S) {
      regex("\\n", true);
      return;
    } else if (k == 'C' || k == AltShift + Qt::Key_C) {
      const auto c = ranges.at(primary);
      auto block = doc()->findBlock(c.selectionStart());
      const int offset = graphemes(block.text().left(c.selectionStart() - block.position()));
      const int width = graphemes(plain(c));
      for (int i = 0; i < cmd.count;) {
        block = k == 'C' ? block.next() : block.previous();
        if (!block.isValid())
          break;
        const int length = graphemes(block.text());
        if (length + int(block.next().isValid()) < offset + width)
          continue;
        ++i;
        int start = column(block, offset);
        int stop = offset + width > length ? lineEnd(block) + 1 : column(block, offset + width);
        ranges.append(start == stop ? point(start) : c.position() < c.anchor() ? span(stop, start)
                                                                                : span(start, stop));
        primary = ranges.size() - 1;
      }
    } else if (k == Alt + Qt::Key_Comma) {
      if (ranges.size() > 1) {
        ranges.removeAt(primary);
        primary = std::min(primary, int(ranges.size() - 1));
      }
    } else if (k == Alt + Qt::Key_Minus) {
      primary = 0;
      ranges = {span(ranges.first().selectionStart(), ranges.last().selectionEnd())};
    } else {
      if (k == Alt + Qt::Key_Period && find.prefix)
        cmd = find;
      else if (k >= Alt)
        return;
      if ((k == 'j' || k == 'k') && columns.size() != ranges.size()) {
        columns.clear();
        for (const auto &c : std::as_const(ranges)) {
          const auto pos = at(head(c));
          columns.append(visualColumn(pos.block(), pos.positionInBlock(), false));
        }
      }
      for (int i = 0; i < ranges.size(); ++i)
        ranges[i] = motion(ranges[i], cmd, columns.value(i, -1));
    }
  } else {
    for (auto &c : ranges) {
      const auto pos = at(head(c));
      c = motion(c, cmd, visualColumn(pos.block(), pos.positionInBlock(), false));
    }
  }
  paint();
}

bool Modal::Engine::key(QKeyEvent *event) {
  sync();
  int key = event->key();
  const auto mods = event->modifiers();
  if (key == Qt::Key_Escape || (key == Qt::Key_BracketLeft && mods.testFlag(Qt::ControlModifier))) {
    if (state.mode == Insert)
      leaveInsert();
    quill_enter(&state, quill_mode(state.mode, 27));
    paint();
    return true;
  }
  if (state.mode != Insert && mods == Qt::ControlModifier &&
      (key == Qt::Key_D || key == Qt::Key_U || key == Qt::Key_B || key == Qt::Key_F)) {
    const int rows = edit->viewport()->height() / std::max(1, edit->cursorRect().height());
    const int count = key == Qt::Key_D || key == Qt::Key_U ? rows / 2 : rows;
    const int top = edit->cursorRect().top();
    quill_enter(&state, state.mode);
    run({0, key == Qt::Key_D || key == Qt::Key_F ? 'j' : 'k', std::max(1, count), 0, {}});
    auto scroll = edit->verticalScrollBar();
    scroll->setValue(scroll->value() + edit->cursorRect().top() - top);
    edit->ensureCursorVisible();
    return true;
  }
  if (state.mode != Insert && mods == Qt::ControlModifier &&
      (key == Qt::Key_A || key == Qt::Key_X)) {
    quill_enter(&state, state.mode);
    return true;
  }
  if (mods.testFlag(Qt::ControlModifier) || mods.testFlag(Qt::MetaModifier))
    return false;
  QString text = event->text();
  if (key == Qt::Key_Return || key == Qt::Key_Enter)
    text = "\n";
  if (key == Qt::Key_Tab)
    text = "\t";
  if (key == Qt::Key_Backspace)
    text = "\b";
  if (key == Qt::Key_Delete)
    text = "\x7f";
  if (state.mode == Insert) {
    static const QHash<int, Cursor::MoveOperation> moves{
        {Qt::Key_Left, Cursor::Left}, {Qt::Key_Right, Cursor::Right},
        {Qt::Key_Up, Cursor::Up}, {Qt::Key_Down, Cursor::Down},
        {Qt::Key_Home, Cursor::StartOfLine}, {Qt::Key_End, Cursor::EndOfLine}};
    return insert({text, moves.value(key, Cursor::NoMove)});
  }
  if (key == Qt::Key_Shift || key == Qt::Key_Alt || key == Qt::Key_Control || key == Qt::Key_Meta)
    return false;
  int k = text.isEmpty() ? 0 : text.front().unicode();
  if (mods.testFlag(Qt::AltModifier)) {
    k = key + (mods.testFlag(Qt::ShiftModifier) ? AltShift : Alt);
  } else if (!state.prefix) {
    switch (key) {
    case Qt::Key_Left:
      k = 'h';
      break;
    case Qt::Key_Right:
      k = 'l';
      break;
    case Qt::Key_Down:
      k = 'j';
      break;
    case Qt::Key_Up:
      k = 'k';
      break;
    case Qt::Key_Delete:
    case Qt::Key_Backspace:
      k = 0;
      break;
    case Qt::Key_Home:
    case Qt::Key_End:
      state.prefix = 'g';
      k = key == Qt::Key_Home ? 'h' : 'l';
      break;
    case Qt::Key_PageUp:
    case Qt::Key_PageDown:
      return false;
    }
  }
  if (!k || (!state.prefix && k == 'G' && !state.count)) {
    quill_enter(&state, state.mode);
    return true;
  }
  if (!quill_feed(&state, k))
    return true;
  Command cmd{state.prefix, k, std::max(1, state.count), state.register_key == '"' ? 0 : state.register_key, text};
  quill_enter(&state, state.mode);
  run(cmd);
  return true;
}
