#include "markdown.hpp"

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
#include <QTextBlock>
#include <QTextEdit>
#include <QUrl>
#include <QUuid>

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

struct Row : QTextBlockUserData {
  QList<Preview> previews;
  QString incomingFence;
  QString fence;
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
  QString directory;
  QColor accent = QColor("#5689cc");
  QColor headingColor;
  QColor muted = QColor("#888888");
  int gap = 0;
  QSizeF size;
  QCache<QString, QImage> cache{32 * 1024 * 1024};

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

  void draw(QPainter *painter, const PaintContext &context) override {
    painter->save();
    painter->setRenderHint(QPainter::SmoothPixmapTransform);
    painter->setPen(context.palette.color(QPalette::Text));
    for (auto block = blockAt(context.clip.top()); block.isValid(); block = block.next()) {
      const auto *text = block.layout();
      if (context.clip.isValid() && text->position().y() > context.clip.bottom())
        break;
      QList<QTextLayout::FormatRange> selections;
      for (const auto &selection : context.selections) {
        int start = selection.cursor.selectionStart() - block.position();
        int end = selection.cursor.selectionEnd() - block.position();
        if (start == end && selection.format.boolProperty(QTextFormat::FullWidthSelection) &&
            start >= 0 && start < block.length()) {
          const auto line = text->lineForTextPosition(start);
          if (line.isValid())
            selections.append({line.textStart(), line.textLength() + 1, selection.format});
        } else if (start == end && start == block.length() - 1 && !block.next().isValid()) {
          selections.append({start, 1, selection.format});
        } else if (end > 0 && start < block.length()) {
          selections.append({start, end - start, selection.format});
        }
      }
      text->draw(painter, {}, selections, context.clip);
      int cursor = context.cursorPosition - block.position();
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
    const auto subtle = colored(muted);
    auto code = colored(accent);
    static const auto mono = QFontDatabase::systemFont(QFontDatabase::FixedFont).families();
    code.setFontFamilies(mono);
    QColor tint = accent;
    tint.setAlpha(22);
    code.setBackground(tint);
    static const QRegularExpression fence(R"(^ {0,3}(`{3,}|~{3,})(.*)$)");
    static const QRegularExpression heading(R"(^ {0,3}(#{1,6})(?:\s+|$))");
    static const QRegularExpression prefix(R"(^\s*(?:[-+*]|\d+[.)])\s+(?:\[[ xX]\]\s+)?)");
    static const QRegularExpression quote(R"(^\s*(?:>\s*)+)");
    static const QRegularExpression spans(
        R"re((?<!\\)(?:(`+)(.+?)\1|(!?)\[([^\]]*)\]\((<[^>]+>|(?:[^()\s]|\([^()]*\))+)(?:\s+"[^"]*")?\)|(\*\*|__|~~|\*|_)(?=\S)(.+?)(?<!\s)\6))re");

    const auto boundary = fence.match(source);
    if (!data.fence.isEmpty()) {
      if (boundary.hasMatch() && boundary.captured(1).startsWith(data.fence) &&
          boundary.captured(2).trimmed().isEmpty())
        data.fence.clear();
      add(0, source.size(), data.fence.isEmpty() ? subtle : code);
    } else if (boundary.hasMatch()) {
      data.fence = boundary.captured(1);
      add(0, source.size(), subtle);
    } else {
      if (auto match = heading.match(source); match.hasMatch()) {
        auto title = colored(headingColor.isValid() ? headingColor : accent);
        title.setFontWeight(QFont::Bold);
        const qreal pt = QFontInfo(document()->defaultFont()).pointSizeF();
        constexpr qreal scale[] = {1.55, 1.32, 1.2, 1.12, 1.06, 1.0};
        title.setFontPointSize(pt * scale[match.capturedLength(1) - 1]);
        add(0, source.size(), title);
        if (!headingColor.isValid())
          add(0, match.capturedLength(), subtle);
      } else if (auto match = quote.match(source); match.hasMatch()) {
        auto italic = subtle;
        italic.setFontItalic(true);
        add(0, source.size(), italic);
        add(0, match.capturedLength(), colored(accent));
      } else if (auto match = prefix.match(source); match.hasMatch()) {
        auto marker = colored(accent);
        marker.setFontWeight(QFont::Bold);
        add(0, match.capturedLength(), marker);
      }
      auto matches = spans.globalMatch(source);
      while (matches.hasNext()) {
        auto match = matches.next();
        if (match.hasCaptured(1)) {
          add(match.capturedStart(), match.capturedLength(), code);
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
            if (!image.isNull())
              data.previews.append({path, image.size(), {}});
          }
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
        }
      }
    }
    block.layout()->setFormats(formats);
  }

  void documentChanged(int from, int, int added) override {
    const qreal margin = document()->documentMargin();
    const qreal width = qMax(1., document()->textWidth() - 2 * margin);
    auto block = document()->findBlock(from);
    auto previous = block.previous();
    qreal y = previous.isValid() ? blockBoundingRect(previous).bottom() : margin;
    QString fence = previous.isValid() && row(previous) ? row(previous)->fence : QString();
    for (; block.isValid(); block = block.next()) {
      auto *text = block.layout();
      auto *data = row(block);
      if (!data || block.position() <= from + added || data->incomingFence != fence ||
          !text->lineCount()) {
        data = new Row;
        block.setUserData(data);
        data->incomingFence = data->fence = fence;
        highlight(block, *data);
        text->setTextOption(document()->defaultTextOption());
        text->beginLayout();
        while (true) {
          auto line = text->createLine();
          if (!line.isValid())
            break;
          line.setLineWidth(width);
          line.setPosition({0, data->height});
          data->height += qCeil(line.height()) + gap;
        }
        text->endLayout();
        block.setLineCount(text->lineCount());
        for (auto &preview : data->previews) {
          const auto original = preview.size;
          const auto scaled = original.scaled(qMin(int(width), original.width()),
                                              qMin(340, original.height()), Qt::KeepAspectRatio);
          preview.rect = QRectF(QPointF(0, data->height + 8), scaled);
          data->height += scaled.height() + 16;
        }
      } else if (text->position() == QPointF(margin, y)) {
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
