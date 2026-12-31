#include "markdown.hpp"
#include "caret.hpp"
#include "list.hpp"

#include <QAbstractTextDocumentLayout>
#include <QApplication>
#include <QBuffer>
#include <QCache>
#include <QClipboard>
#include <QDir>
#include <QFile>
#include <QFontDatabase>
#include <QFontInfo>
#include <QImageReader>
#include <QMimeData>
#include <QPainter>
#include <QRegularExpression>
#include <QScrollBar>
#include <QTextBlock>
#include <QTextEdit>
#include <QTimer>
#include <QUrl>
#include <QUuid>
#include <algorithm>

namespace {

constexpr qint64 maxImagePixels = 32'000'000;

QString localFile(const QString &directory, const QString &reference) {
  const QUrl url(reference);
  if (directory.isEmpty() || !url.isRelative() || !url.authority().isEmpty())
    return {};
  const QString path = url.path(QUrl::FullyDecoded);
  if (QDir::isAbsolutePath(path))
    return {};
  const QFileInfo file(QDir(directory).filePath(path));
  const QString canonical = file.canonicalFilePath();
  if (!canonical.startsWith(directory.endsWith('/') ? directory : directory + '/') ||
      !file.isFile())
    return {};
  return canonical;
}

QImage localImage(const QString &canonical, bool thumbnail) {
  if (canonical.isEmpty())
    return {};
  QImageReader reader(canonical);
  reader.setAutoTransform(true);
  const QSize size = reader.size();
  if (size.isEmpty() || qint64(size.width()) * size.height() > maxImagePixels)
    return {};
  if (thumbnail && (size.width() > 1440 || size.height() > 720))
    reader.setScaledSize(size.scaled(1440, 720, Qt::KeepAspectRatio));
  return reader.read();
}

class CopyDocument : public QTextDocument {
  QVariant loadResource(int, const QUrl &) override { return {}; }
};

void inlineImages(QTextDocument &document, const QString &directory) {
  QList<QTextFragment> images;
  for (auto block = document.begin(); block.isValid(); block = block.next())
    for (auto it = block.begin(); !it.atEnd(); ++it)
      if (it.fragment().charFormat().isImageFormat())
        images.prepend(it.fragment());

  for (const auto &fragment : images) {
    auto format = fragment.charFormat().toImageFormat();
    QImage image = localImage(localFile(directory, format.name()), false);
    QTextCursor cursor(&document);
    cursor.setPosition(fragment.position());
    cursor.setPosition(fragment.position() + fragment.length(), QTextCursor::KeepAnchor);
    QBuffer png;
    png.open(QIODevice::WriteOnly);
    if (image.isNull() || !image.save(&png, "PNG")) {
      cursor.insertText(format.stringProperty(QTextFormat::ImageAltText), QTextCharFormat());
      continue;
    }
    format.setName("data:image/png;base64," + QString::fromLatin1(png.data().toBase64()));
    if (image.width() > 600) {
      format.setWidth(600);
      format.setHeight(image.height() * 600.0 / image.width());
    }
    cursor.setCharFormat(format);
  }
}

struct Preview {
  QString reference;
  QSize size;
  QRectF rect;
};

struct Row : Lists::Context {
  QList<Preview> previews;
  bool collapsed = false;
  int bullet = -1;
  int task = -1;
  bool checked = false;
  bool quote = false;
  qreal height = 0;
};

Row *row(const QTextBlock &block) { return static_cast<Row *>(block.userData()); }

QTextCharFormat colored(QColor color) {
  QTextCharFormat format;
  format.setForeground(color);
  return format;
}

} // namespace

class Markdown::Layout : public QAbstractTextDocumentLayout {
public:
  explicit Layout(QTextEdit *editor)
      : QAbstractTextDocumentLayout(editor->document()), editor(editor) {}

  QTextEdit *editor;
  QTimer selectionTimer;
  QList<QPair<int, int>> active;
  QString directory;
  QColor accent = QColor("#5689cc");
  QColor headingColor;
  QColor muted = QColor("#888888");
  int gap = 0;
  QSizeF size;
  QCache<QString, QImage> cache{32 * 1024 * 1024};

  void updateSelection() {
    QList<QPair<int, int>> next;
    auto include = [&](const QTextCursor &cursor) {
      int start = cursor.selectionStart();
      int end = qMax(start + 1, cursor.selectionEnd());
      auto first = document()->findBlock(start);
      auto last = document()->findBlock(end - 1);
      while (first.isValid() && row(first) && !row(first)->incomingFence.isEmpty()) {
        first = first.previous();
        if (first.isValid())
          start = first.position();
      }
      while (last.isValid() && row(last) && !row(last)->fence.isEmpty()) {
        last = last.next();
        if (last.isValid())
          end = last.position() + last.length();
      }
      next.append({start, end});
    };
    include(editor->textCursor());
    for (const auto &s : editor->extraSelections())
      include(s.cursor);
    std::sort(next.begin(), next.end());
    int count = 0;
    for (const auto range : std::as_const(next)) {
      if (count && next[count - 1].second >= range.first)
        next[count - 1].second = qMax(next[count - 1].second, range.second);
      else
        next[count++] = range;
    }
    next.resize(count);
    if (next == active)
      return;
    int from = document()->characterCount() - 1, to = 0;
    for (const auto &range : active + next) {
      from = qMin(from, range.first);
      to = qMax(to, range.second);
    }
    active = std::move(next);
    reflow(from, to, true);
  }

  QImage thumbnail(const QString &reference) {
    if (auto *cached = cache.object(reference))
      return *cached;
    auto image = localImage(localFile(directory, reference), true);
    if (!image.isNull())
      cache.insert(reference, new QImage(image), image.sizeInBytes());
    return image;
  }

  QSizeF documentSize() const override { return size; }
  int pageCount() const override { return 1; }
  QRectF frameBoundingRect(QTextFrame *) const override { return {{0, 0}, size}; }

  QRectF blockBoundingRect(const QTextBlock &block) const override {
    if (!block.isValid() || !row(block))
      return {};
    const auto origin = block.layout()->position();
    return {origin, QSizeF(size.width() - 2 * origin.x(), row(block)->height)};
  }

  QTextBlock blockAt(qreal y) const {
    int lo = 0, hi = document()->blockCount();
    while (lo + 1 < hi) {
      int mid = (lo + hi) / 2;
      if (document()->findBlockByNumber(mid).layout()->position().y() <= y)
        lo = mid;
      else
        hi = mid;
    }
    return document()->findBlockByNumber(lo);
  }

  int hitTest(const QPointF &point, Qt::HitTestAccuracy accuracy) const override {
    const auto block = blockAt(point.y());
    const auto *text = block.layout();
    const auto pos = point - text->position();
    for (int i = 0; i < text->lineCount(); ++i) {
      auto line = text->lineAt(i);
      if (accuracy == Qt::ExactHit && line.naturalTextRect().contains(pos))
        return block.position() + line.xToCursor(pos.x(), QTextLine::CursorOnCharacter);
      if (accuracy == Qt::FuzzyHit && pos.y() < line.y() + line.height() + gap / 2.0)
        return block.position() + line.xToCursor(pos.x());
    }
    return accuracy == Qt::ExactHit ? -1 : block.position() + block.length() - 1;
  }

  QRectF checkbox(const QTextBlock &block) const {
    auto *data = row(block);
    if (!data || data->task < 0)
      return {};
    auto *text = block.layout();
    auto line = text->lineForTextPosition(data->task);
    if (!line.isValid())
      return {};
    const auto side = line.height() * .67;
    return {text->position() + QPointF(line.cursorToX(data->task), line.y() + (line.height() - side) / 2),
            QSizeF(side, side)};
  }

  int blankWidth() const {
    return qMax(3, QFontMetrics(document()->defaultFont()).horizontalAdvance(u'i'));
  }

  void joinRows(QPainter *painter, const QTextBlock &block, int start, int end,
                const QBrush &background) const {
    const auto *text = block.layout();
    for (int i = 0; i < text->lineCount(); ++i) {
      const auto line = text->lineAt(i);
      const bool wrap = i + 1 < text->lineCount();
      const int boundary = wrap ? line.textStart() + line.textLength() : block.length();
      if (end <= boundary)
        break;
      if (start >= boundary)
        continue;
      const auto *next = wrap ? text : block.next().layout();
      if (!next || !next->lineCount())
        continue;
      const auto below = next->lineAt(wrap ? i + 1 : 0);
      const auto top = text->position().y() + line.y() + line.height();
      const auto bottom = next->position().y() + below.y();
      if (bottom <= top || bottom - top > gap + 1)
        continue;
      const auto left = text->position().x() + line.cursorToX(qMax(start, line.textStart()));
      const auto right = text->position().x() + line.cursorToX(line.textStart() + line.textLength())
                         + (wrap ? 0 : blankWidth());
      const auto x = next->position().x() + below.x();
      const auto length = qMin(end - boundary, below.textLength());
      const auto to = length ? next->position().x() + below.cursorToX(below.textStart() + length)
                             : x + blankWidth();
      const auto a = qMax(left, x), b = qMin(right, to);
      if (a < b) {
        painter->fillRect(QRectF(a, top, b - a, bottom - top), background);
      } else {
        const auto mid = (top + bottom) / 2;
        painter->fillRect(QRectF(left, top, right - left, mid - top), background);
        painter->fillRect(QRectF(x, mid, to - x, bottom - mid), background);
        painter->fillRect(QRectF(b - 1, mid - 1, a - b + 2, 2), background);
      }
    }
  }

  void draw(QPainter *painter, const PaintContext &context) override {
    painter->save();
    painter->setRenderHint(QPainter::SmoothPixmapTransform);
    painter->setPen(context.palette.color(QPalette::Text));
    int caret = context.cursorPosition;
    if (caret == -1 && editor->hasFocus() && !editor->isReadOnly())
      caret = editor->textCursor().position();
    for (auto block = blockAt(context.clip.top()); block.isValid(); block = block.next()) {
      const auto *text = block.layout();
      if (context.clip.isValid() && text->position().y() > context.clip.bottom())
        break;
      auto *data = row(block);
      if (data && data->inCode()) {
        QColor tint = accent;
        tint.setAlpha(20);
        painter->fillRect(blockBoundingRect(block), tint);
        if (data->collapsed)
          continue;
      }
      if (data && data->task >= 0) {
        auto box = checkbox(block);
        const QColor lavender("#b3a6cd");
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        painter->translate(box.topLeft());
        painter->scale(box.width(), box.height());
        painter->setPen(QPen(lavender, .09));
        painter->setBrush(data->checked ? QBrush(lavender) : Qt::NoBrush);
        painter->drawRoundedRect(QRectF(.05, .05, .9, .9), .21, .21);
        if (data->checked) {
          painter->setPen(QPen(QColor("#30283e"), .13, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
          painter->drawPolyline(QPolygonF{{.24, .52}, {.43, .71}, {.77, .31}});
        }
        painter->restore();
      }
      if (data && data->bullet >= 0 && text->lineCount()) {
        auto line = text->lineForTextPosition(data->bullet);
        if (line.isValid()) {
          const QPointF center = text->position() +
              QPointF(line.cursorToX(data->bullet) + 4, line.y() + line.ascent() * .72);
          painter->save();
          painter->setRenderHint(QPainter::Antialiasing);
          painter->setPen(Qt::NoPen);
          painter->setBrush(accent);
          painter->drawEllipse(center, 2.7, 2.7);
          painter->restore();
        }
      }
      if (data && data->quote)
        painter->fillRect(QRectF(text->position(), QSizeF(3, data->height)), muted);
      QList<QTextLayout::FormatRange> selections;
      QList<QTextLayout::FormatRange> heads;
      for (const auto &selection : context.selections) {
        int start = selection.cursor.selectionStart() - block.position();
        int end = selection.cursor.selectionEnd() - block.position();
        if (selection.format.boolProperty(HeadBlock) || selection.format.boolProperty(InsertBar)) {
          if (start >= 0 && start < block.length())
            heads.append({start, end - start, selection.format});
          continue;
        }
        if (start == end && selection.format.boolProperty(QTextFormat::FullWidthSelection) &&
            start >= 0 && start < block.length()) {
          const auto line = text->lineForTextPosition(start);
          if (line.isValid())
            selections.append({line.textStart(), line.textLength() + 1, selection.format});
        } else if (start == end && start == block.length() - 1 && !block.next().isValid()) {
          selections.append({start, 1, selection.format});
        } else if (end > 0 && start < block.length()) {
          if (gap && start != end)
            joinRows(painter, block, start, end, selection.format.background());
          selections.append({start, end - start, selection.format});
        }
      }
      for (const auto &head : heads) {
        if (!head.format.boolProperty(HeadBlock))
          continue;
        if (head.start < block.length() - 1) {
          selections.append(head);
        } else {
          for (auto &range : selections)
            range.length = qMin(range.length, head.start - range.start);
          selections.removeIf([](const auto &range) { return range.length <= 0; });
        }
      }
      if (block.length() == 1 && !selections.isEmpty() && text->lineCount()) {
        const auto line = text->lineAt(0);
        const auto pos = text->position() + QPointF(line.cursorToX(0), line.y());
        painter->fillRect(QRectF(pos, QSizeF(blankWidth(), line.height())),
                          selections.last().format.background());
        selections.clear();
      }
      text->draw(painter, {}, selections, context.clip);
      for (const auto &head : heads) {
        const bool bar = head.format.boolProperty(InsertBar);
        if (!bar && head.start < block.length() - 1)
          continue;
        const auto line = text->lineForTextPosition(head.start);
        if (line.isValid()) {
          const auto pos = text->position() + QPointF(line.cursorToX(head.start), line.y());
          const int width = bar ? 1 : blankWidth();
          painter->fillRect(QRectF(pos, QSizeF(width, line.height())), head.format.background());
        }
      }
      int cursor = caret - block.position();
      if (context.cursorPosition < -1 && text->preeditAreaPosition() >= 0)
        cursor = text->preeditAreaPosition() - context.cursorPosition - 2;
      if (editor->cursorWidth() > 0 && cursor >= 0 &&
          cursor < block.length() + text->preeditAreaText().size())
        text->drawCursor(painter, {}, cursor, editor->cursorWidth());
      if (row(block))
        for (const auto &preview : row(block)->previews) {
          const auto target = preview.rect.translated(text->position());
          if (!context.clip.isValid() || context.clip.intersects(target))
            painter->drawImage(target, thumbnail(preview.reference));
        }
    }
    painter->restore();
  }

  void refresh() { documentChanged(0, 0, document()->characterCount()); }

private:
  void highlight(QTextBlock block, Row &data) {
    const auto source = block.text();
    QList<QTextLayout::FormatRange> formats;
    auto add = [&](int start, int length, QTextCharFormat format) {
      formats.append({start, length, format});
    };
    auto touches = [&](int start, int end) {
      const auto it = std::lower_bound(active.cbegin(), active.cend(), block.position() + start,
                                       [](auto range, int pos) { return range.second <= pos; });
      return it != active.cend() && it->first < block.position() + end;
    };
    const bool onLine = touches(0, block.length());
    auto conceal = [&](int start, int length) {
      auto format = colored(Qt::transparent);
      format.setFontPointSize(1);
      format.setFontLetterSpacingType(QFont::PercentageSpacing);
      format.setFontLetterSpacing(.2);
      add(start, length, format);
    };
    const auto subtle = colored(muted);
    auto code = colored(accent);
    static const auto mono = QFontDatabase::systemFont(QFontDatabase::FixedFont).families();
    code.setFontFamilies(mono);
    QColor tint = accent;
    tint.setAlpha(22);
    code.setBackground(tint);
    static const QRegularExpression heading(R"(^ {0,3}(#{1,6})(?:\s+|$))");
    static const QRegularExpression quote(R"(^\s*(?:>\s*)+)");
    static const QRegularExpression spans(
        R"re((?<!\\)(?:(`+)(.+?)\1|(!?)\[([^\]]*)\]\((<[^>]+>|(?:[^()\s]|\([^()]*\))+)(?:\s+"[^"]*")?\)|(\*\*|__|~~|\*|_)(?=\S)(.+?)(?<!\s)\6))re");

    data.advance(source);
    if (!data.incomingFence.isEmpty()) {
      data.collapsed = data.fence.isEmpty() && !onLine;
      code.clearBackground();
      add(0, source.size(), data.fence.isEmpty() ? subtle : code);
    } else if (!data.fence.isEmpty()) {
      data.collapsed = !onLine;
      add(0, source.size(), subtle);
    } else {
      if (auto match = heading.match(source); match.hasMatch()) {
        auto title = colored(headingColor.isValid() ? headingColor : accent);
        title.setFontWeight(QFont::Bold);
        const qreal pt = QFontInfo(document()->defaultFont()).pointSizeF();
        constexpr qreal scale[] = {1.55, 1.32, 1.2, 1.12, 1.06, 1.0};
        title.setFontPointSize(pt * scale[match.capturedLength(1) - 1]);
        add(0, source.size(), title);
        if (!onLine)
          conceal(0, match.capturedLength());
        else if (!headingColor.isValid())
          add(0, match.capturedLength(), subtle);
      } else if (auto match = quote.match(source); match.hasMatch()) {
        auto italic = subtle;
        italic.setFontItalic(true);
        add(0, source.size(), italic);
        data.quote = !onLine;
        add(0, match.capturedLength(), colored(onLine ? accent : QColor(Qt::transparent)));
      } else if (Lists::Item item(source); !item.marker.isEmpty()) {
        if (!onLine && item.check >= 0) {
          data.task = item.indent.size();
          data.checked = item.checked;
          auto space = colored(Qt::transparent);
          QFontMetricsF metrics(document()->defaultFont());
          space.setFontLetterSpacingType(QFont::AbsoluteSpacing);
          space.setFontLetterSpacing(metrics.height() - metrics.horizontalAdvance(source[data.task]));
          add(data.task, 1, space);
          conceal(data.task + 1, item.body - data.task - 1);
          if (item.checked) {
            auto done = subtle;
            done.setFontStrikeOut(true);
            add(item.body, source.size() - item.body, done);
          }
        } else {
          auto marker = colored(accent);
          marker.setFontWeight(QFont::Bold);
          add(0, item.body, marker);
          if (!onLine && !item.numbered()) {
            data.bullet = item.indent.size();
            add(data.bullet, 1, colored(Qt::transparent));
          }
        }
      }
      auto matches = spans.globalMatch(source);
      while (matches.hasNext()) {
        auto match = matches.next();
        const bool reveal = touches(match.capturedStart(), match.capturedEnd());
        auto delimiters = [&](int group) {
          conceal(match.capturedStart(), match.capturedStart(group) - match.capturedStart());
          conceal(match.capturedEnd(group), match.capturedEnd() - match.capturedEnd(group));
        };
        if (match.hasCaptured(1)) {
          add(match.capturedStart(2), match.capturedLength(2), code);
          if (!reveal)
            delimiters(2);
        } else if (match.hasCaptured(4)) {
          add(match.capturedStart(), match.capturedLength(), subtle);
          auto link = colored(accent);
          link.setFontUnderline(true);
          add(match.capturedStart(4), match.capturedLength(4), link);
          if (match.captured(3) == "!") {
            QString path = match.captured(5);
            if (path.startsWith('<'))
              path = path.mid(1, path.size() - 2);
            auto image = thumbnail(path);
            if (!image.isNull()) {
              data.previews.append({path, image.size(), {}});
              if (!reveal)
                delimiters(4);
            }
          } else if (!reveal && match.capturedLength(4))
            delimiters(4);
        } else {
          const auto marker = match.captured(6);
          QTextCharFormat emphasis;
          if (marker == "~~")
            emphasis.setFontStrikeOut(true);
          else if (marker.size() == 2)
            emphasis.setFontWeight(QFont::Bold);
          else
            emphasis.setFontItalic(true);
          add(match.capturedStart(), marker.size(), subtle);
          add(match.capturedStart(7), match.capturedLength(7), emphasis);
          add(match.capturedEnd(7), marker.size(), subtle);
          if (!reveal)
            delimiters(7);
        }
      }
    }
    block.layout()->setFormats(formats);
  }

  void documentChanged(int from, int, int added) override {
    reflow(from, from + added, false);
  }

  void reflow(int from, int through, bool selectionOnly) {
    const qreal margin = document()->documentMargin();
    const qreal width = qMax(1., document()->textWidth() - 2 * margin);
    auto block = document()->findBlock(from);
    auto previous = block.previous();
    qreal y = previous.isValid() ? blockBoundingRect(previous).bottom() : margin;
    QString fence = previous.isValid() && row(previous) ? row(previous)->fence : QString();
    for (; block.isValid(); block = block.next()) {
      auto *text = block.layout();
      auto *data = row(block);
      const bool affected = block.position() <= through;
      if (!data || (affected && (!selectionOnly || !text->formats().isEmpty())) ||
          data->incomingFence != fence ||
          !text->lineCount()) {
        data = new Row;
        block.setUserData(data);
        data->fence = fence;
        highlight(block, *data);
        text->setTextOption(document()->defaultTextOption());
        const qreal inset = data->inCode() ? qMin(14., width / 8) : 0;
        text->beginLayout();
        while (true) {
          auto line = text->createLine();
          if (!line.isValid())
            break;
          line.setLineWidth(width - 2 * inset);
          line.setPosition({inset, data->height});
          data->height += qCeil(line.height()) + gap;
        }
        text->endLayout();
        if (data->collapsed)
          data->height = 8;
        block.setLineCount(text->lineCount());
        for (auto &preview : data->previews) {
          const auto original = preview.size;
          const auto scaled = original.scaled(qMin(int(width), original.width()),
                                              qMin(340, original.height()), Qt::KeepAspectRatio);
          preview.rect = QRectF(QPointF(0, data->height + 8), scaled);
          data->height += scaled.height() + 16;
        }
      } else if (!affected && text->position() == QPointF(margin, y)) {
        emit update();
        return;
      }
      text->setPosition({margin, y});
      y += data->height;
      fence = data->fence;
    }
    const QSizeF nextSize(width + margin * 2, y + margin);
    if (size != nextSize) {
      size = nextSize;
      emit documentSizeChanged(size);
    }
    emit update();
  }
};

Markdown::Markdown(QTextEdit *editor)
    : QObject(editor), editor(editor), layout(new Layout(editor)) {
  editor->setAcceptRichText(false);
  editor->document()->setDocumentLayout(layout);
  layout->selectionTimer.setSingleShot(true);
  connect(&layout->selectionTimer, &QTimer::timeout, this, [this] { layout->updateSelection(); });
  connect(editor, &QTextEdit::cursorPositionChanged, this, &Markdown::selectionChanged);
  connect(editor, &QTextEdit::selectionChanged, this, &Markdown::selectionChanged);
  connect(editor, &QTextEdit::textChanged, this, &Markdown::selectionChanged);
  selectionChanged();
}

void Markdown::selectionChanged() { layout->selectionTimer.start(0); }

QTextBlock Markdown::taskAt(QPointF point) const {
  point += QPointF(editor->horizontalScrollBar()->value(), editor->verticalScrollBar()->value());
  auto block = layout->blockAt(point.y());
  return layout->checkbox(block).contains(point) ? block : QTextBlock();
}

void Markdown::setFile(QString path) {
  layout->cache.clear();
  layout->directory = path.isEmpty() ? QString() : QFileInfo(path).dir().canonicalPath();
  layout->refresh();
}

void Markdown::theme(QColor accent, QColor muted, QColor heading) {
  layout->accent = accent;
  layout->headingColor = heading;
  layout->muted = muted;
  layout->refresh();
}

void Markdown::spacing(int extraPixels) {
  layout->gap = qMax(0, extraPixels);
  layout->refresh();
}

void Markdown::copy(bool whole) {
  const auto cursor = editor->textCursor();
  QString source = whole ? editor->toPlainText()
                         : cursor.selectedText().replace(QChar::ParagraphSeparator, '\n');
  if (source.isEmpty())
    return;
  CopyDocument document;
  document.setDefaultFont(QFont("Arial", 11));
  const QString emptyAlt = QUuid::createUuid().toString(QUuid::WithoutBraces);
  source.replace("![](", "![" + emptyAlt + "](");
  constexpr int md4cUnderline = 0x4000;
  auto features = QTextDocument::MarkdownFeatures::fromInt(
      (QTextDocument::MarkdownDialectGitHub & ~md4cUnderline) | QTextDocument::MarkdownNoHTML);
  document.setMarkdown(source, features);
  inlineImages(document, layout->directory);
  auto *mime = new QMimeData;
  mime->setHtml(document.toHtml().remove(emptyAlt));
  mime->setText(document.toPlainText().remove(emptyAlt).replace(QChar::ObjectReplacementCharacter,
                                                                "[Image]"));
  QApplication::clipboard()->setMimeData(mime);
}

bool Markdown::pasteImage(const QMimeData *data) {
  if (!data || !data->hasImage() || editor->isReadOnly())
    return false;
  const auto image = qvariant_cast<QImage>(data->imageData());
  if (image.isNull())
    return false;
  if (qint64(image.width()) * image.height() > maxImagePixels) {
    if (error)
      error(tr("Choose an image up to 32 megapixels."));
    return true;
  }
  if (layout->directory.isEmpty()) {
    if (error)
      error(tr("Save the note before pasting an image."));
    return true;
  }
  QString name = "image-" + QUuid::createUuid().toString(QUuid::Id128).left(12) + ".png";
  QFile file(QDir(layout->directory).filePath(name));
  if (!file.open(QIODevice::NewOnly | QIODevice::WriteOnly) || !image.save(&file, "PNG") ||
      !file.flush()) {
    if (file.isOpen())
      file.remove();
    if (error)
      error(tr("Could not save the pasted image."));
    return true;
  }
  file.close();
  editor->insertPlainText("![](" + name + ")");
  return true;
}
