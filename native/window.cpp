#include "window.hpp"
#include <QtConcurrent/QtConcurrentRun>

extern "C" size_t outline(const char *, size_t, void *,
                          void (*)(void *, size_t, const char *, size_t));

class TypefaceSelect : public QComboBox {
public:
  explicit TypefaceSelect(const QFont &font) {
    setAccessibleName("Typeface");
    setSizeAdjustPolicy(AdjustToMinimumContentsLengthWithIcon);
    setMinimumContentsLength(12);
    setMaxVisibleItems(8);
    auto list = new QListView;
    list->setUniformItemSizes(true);
    list->setMinimumWidth(280);
    list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setView(list);
    addItems(QFontDatabase::families());
    setCurrentText(font.family());
    if (currentText() != font.family())
      setCurrentText(QFontInfo(font).family());
  }

protected:
  void paintEvent(QPaintEvent *event) override {
    QComboBox::paintEvent(event);
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(palette().color(QPalette::ButtonText), 1.5,
                  Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.translate(width() - 17, height() / 2);
    p.drawPolyline(QPolygon{{-4, -2}, {0, 2}, {4, -2}});
  }
};

void Editor::insertFromMimeData(const QMimeData *d) {
  if (!markdown.pasteImage(d) && d->hasText())
    insertPlainText(d->text());
}
bool Editor::canInsertFromMimeData(const QMimeData *d) const {
  return d->hasText() || d->hasImage();
}

Window::Window(QString initial) {
  setAttribute(Qt::WA_TranslucentBackground);
  setWindowFlag(Qt::FramelessWindowHint);
  setMinimumSize(320, 250);
  resize(980, 760);
  title.setAlignment(Qt::AlignCenter);
  title.setTextFormat(Qt::PlainText);
  title.setObjectName("title");
  title.setFixedHeight(32);
  notice.setAlignment(Qt::AlignCenter);
  notice.setTextFormat(Qt::PlainText);
  notice.setFixedHeight(32);
  notice.setObjectName("notice");
  edit.setFrameShape(QFrame::NoFrame);
  edit.setObjectName("source");
  input.setObjectName("query");
  results.setObjectName("choices");
  edit.setAcceptRichText(false);
  edit.setUndoRedoEnabled(false);
  edit.setAutoFillBackground(false);
  edit.viewport()->setAutoFillBackground(false);
  edit.setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  edit.document()->setDocumentMargin(0);
  edit.setAccessibleName("Markdown");
  layout.setSpacing(16);
  layout.addWidget(&title);
  layout.addWidget(&edit, 1);
  stats.setObjectName("stats");
  stats.hide();
  footer.addWidget(&notice, 1);
  footer.addWidget(&stats);
  layout.addLayout(&footer);
  searchBar.setObjectName("searchBar");
  searchBar.setFixedHeight(notice.height());
  searchRow.setContentsMargins(10, 0, 10, 0);
  searchRow.setSpacing(6);
  searchRow.addWidget(&searchPrefix);
  matchCount.setObjectName("matches");
  searchRow.addWidget(&matchCount);
  layout.addWidget(&searchBar);
  searchBar.hide();
  panel.setObjectName("panel");
  popup.setContentsMargins(10, 8, 10, 10);
  popup.setSpacing(4);
  popup.addWidget(&input);
  popup.addWidget(&results);
  results.setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Ignored);
  results.setFocusPolicy(Qt::NoFocus);
  results.setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  results.setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  results.setUniformItemSizes(true);
  results.setTextElideMode(Qt::ElideMiddle);
  panel.hide();
  input.installEventFilter(this);
  edit.installEventFilter(this);
  edit.viewport()->installEventFilter(this);
  connect(&input, &QLineEdit::textChanged, this, [this] {
    if (searchBar.isVisible())
      preview();
    else
      filter();
  });
  connect(&input, &QLineEdit::returnPressed, this, [this] { choose(); });
  connect(&results, &QListWidget::itemClicked, this, [this] { choose(); });
  fade.setSingleShot(true);
  connect(&fade, &QTimer::timeout, &notice, &QLabel::clear);
  autosave.setSingleShot(true);
  connect(&autosave, &QTimer::timeout, this, [this] { flush(); });
  debounce.setSingleShot(true);
  connect(&debounce, &QTimer::timeout, this, [this] { checkFile(); });
  connect(&watcher, &QFileSystemWatcher::fileChanged, this,
          [this] { debounce.start(140); });
  connect(&watcher, &QFileSystemWatcher::directoryChanged, this,
          [this] { debounce.start(140); });
  connect(qApp, &QApplication::applicationStateChanged, this,
          [this](Qt::ApplicationState s) {
            if (s == Qt::ApplicationActive)
              checkFile();
            else
              flush();
          });
  connect(edit.document(), &QTextDocument::contentsChange, this,
          [this](int at, int removed, int added) {
            if (!loading && history.record(at, removed, added)) {
              dirty = true;
              autosave.start(450);
            }
          });
  edit.markdown.error = [this](QString s) { message(s); };
  modal.action = [this](QString s) { action(s); };
  modal.selectionChanged = [this] {
    edit.markdown.selectionChanged();
    updateStats();
  };
  theme();
  if (initial.isEmpty()) {
    QString folder = state.value("folder").toString();
    if (folder.isEmpty()) {
      folder = QDir::home().filePath("notes");
      QDir().mkpath(folder);
    }
    directory(folder, state.value("file").toString());
  } else {
    QFileInfo f(initial);
    if (f.isDir())
      directory(f.absoluteFilePath());
    else
      directory(f.absolutePath(), f.fileName());
  }
}

QVariant Window::setting(QString key, QVariant fallback) const {
  return state.value("overrides/" + key,
                     config.value("editor/" + key, fallback));
}

void Window::theme() {
  config.sync();
  showStats = setting("showStats", true).toBool();
  updateStats();
  auto color = [&](QString k, QString fallback) {
    QColor c(config.value("colors/" + k, fallback).toString());
    return c.isValid() ? c : QColor(fallback);
  };
  bg = color("background", "#181818");
  fg = color("text", "#d9d5cb");
  accent = color("accent", "#c4a67c");
  muted = color("muted", "#99968f");
  const QColor heading(config.value("colors/heading").toString());
  auto surface = color("surface", "#262625");
  auto hover = color("selection", "#41403b");
  bg.setAlphaF(qBound(.30, setting("opacity", .95).toDouble(), 1.0));
  widthLimit = qBound(300, setting("width", 720).toInt(), 2000);
  margin = qBound(8, setting("margin", 42).toInt(), 220);
  auto f = QFont(setting("font", "Sans Serif").toString());
  f.setPixelSize(qBound(10, setting("size", 20).toInt(), 72));
  edit.setFont(f);
  edit.setTabStopDistance(QFontMetricsF(f).horizontalAdvance(' ') * 4);
  QFont ui(config.value("editor/uiFont", "Sans Serif").toString());
  ui.setPixelSize(15);
  QApplication::setFont(ui);
  setFont(ui);
  setStyleSheet(QString(R"(
    QLineEdit#query, QListWidget#choices, QTextEdit#source {color:%1;background:transparent;border:none;selection-background-color:%2;selection-color:%1}
    QLabel#title {color:%7;font-size:14px;font-weight:500}
    QLabel#notice, QLabel#stats, #searchBar QLabel#matches {color:%4;font-size:14px}
    QFrame#panel {background:%5;border:1px solid %2;border-radius:16px}
    #panel QScrollArea {background:transparent}
    #panel QLabel {color:%1}
    #panel QLabel#unit {color:%3;font-size:14px}
    #panel QLabel#heading {font-size:18px;font-weight:500;padding-bottom:10px}
    #panel QComboBox, #panel QPushButton {background:%6;color:%1;border:1px solid transparent;border-radius:8px;min-height:32px;padding:0 10px}
    #panel QSpinBox {background:%6;color:%1;border-radius:8px;min-height:34px;selection-background-color:%2;selection-color:%1}
    #panel QSpinBox::up-button, #panel QSpinBox::down-button {width:0;height:0;border:none}
    #panel QSpinBox:focus {background:%2}
    #panel QComboBox {padding-right:26px}
    #panel QComboBox::drop-down {border:none;width:0}
    #panel QComboBox::down-arrow {image:none}
    #panel QPushButton {background:transparent;color:%3}
    #panel QPushButton#save, #panel QPushButton:hover {background:%2;color:%1}
    #panel QPushButton:focus, #panel QComboBox:focus {background:%2;border-color:%3;color:%1}
    #panel QComboBox QAbstractItemView {background:%5;color:%1;selection-background-color:%2;selection-color:%1;outline:none;border:1px solid %2;padding:4px}
    #panel QComboBox QAbstractItemView::item {padding:7px 10px;border-radius:6px}
    #panel QComboBox QAbstractItemView::item:selected {background:%2;color:%1}
    QLineEdit#query {padding:10px 12px;font-size:18px}
    QFrame#searchBar {background:%5;border-radius:6px}
    #searchBar QLabel {color:%4;font-size:17px}
    #searchBar QLineEdit#query {padding:0;font-size:15px}
    QListWidget#choices {outline:none}
    QListWidget#choices::item {padding:9px 12px;border-radius:8px}
    QListWidget#choices::item:selected {background:%2;color:%1}
  )")
                    .arg(fg.name(), hover.name(), muted.name(), accent.name(),
                         surface.name(), bg.name(),
                         heading.isValid() ? heading.name() : muted.name()));
  edit.markdown.theme(accent, muted, heading);
  edit.markdown.spacing(qBound(0, setting("spacing", 8).toInt(), 48));
  keys = {{"open", "Ctrl+O"},          {"commands", "Ctrl+K"},
          {"settings", "Ctrl+,"},      {"save", "Ctrl+S"},
          {"copyAll", "Ctrl+Shift+C"}, {"copy", "Ctrl+C"},
          {"paste", "Ctrl+V"},         {"search", "Ctrl+F"},
          {"undo", "Ctrl+Z"},          {"redo", "Ctrl+Shift+Z"},
          {"cycleList", "Ctrl+Shift+L"}, {"toggleTask", "Ctrl+Shift+Return"},
          {"outline", "Ctrl+Shift+O"}, {"close", "Ctrl+Q"}};
  config.beginGroup("keys");
  for (auto &id : config.childKeys())
    keys[id] = config.value(id).toString();
  config.endGroup();
  arrange();
  update();
}

void Window::arrange() {
  int x = qMax(qMin(margin, width() / 6), (width() - widthLimit) / 2);
  layout.setContentsMargins(x, qMin(28, height() / 22), x, 6);
  int w = qMin(600, width() - 32), y = qMin(116, height() / 6);
  int h;
  if (preferences) {
    h = preferences->widget()->sizeHint().height() + 20;
    y = qBound(8, (height() - h) / 2, y);
    h = qMin(h, height() - y - 8);
  } else {
    int rows = qMin(9, results.count());
    h = qMin(height() - y - 20, panel.sizeHint().height() + rows * results.sizeHintForRow(0));
  }
  panel.setGeometry((width() - w) / 2, y, w, h);
}
void Window::paintEvent(QPaintEvent *) {
  QPainter p(this);
  p.setCompositionMode(QPainter::CompositionMode_Source);
  p.fillRect(rect(), bg);
  if (store.path.isEmpty() && !panel.isVisible()) {
    p.setCompositionMode(QPainter::CompositionMode_SourceOver);
    p.setPen(muted);
    p.drawText(rect(), Qt::AlignCenter, keys.value("open"));
  }
}
void Window::resizeEvent(QResizeEvent *) { arrange(); }
void Window::message(QString s, bool sticky) {
  fade.stop();
  notice.setText(s);
  notice.setToolTip(s);
  if (!sticky)
    fade.start(3200);
}
void Window::showTitle() {
  auto name = QFileInfo(store.path).completeBaseName();
  title.setText(name);
  title.setToolTip(store.path);
  setWindowTitle(name.isEmpty() ? "Quill" : name + " — Quill");
}
void Window::track() {
  if (!store.path.isEmpty() && !watcher.files().contains(store.path))
    watcher.addPath(store.path);
}
void Window::checkFile() {
  if (store.path.isEmpty() || loading)
    return;
  if (store.changed()) {
    if (dirty) {
      flush();
      return;
    }
    int at = edit.textCursor().position();
    if (store.open(QDir(store.folder).relativeFilePath(store.path))) {
      load(at);
      message("Reloaded from disk");
    } else
      message("File unavailable · Save a copy with Ctrl+K", true);
  }
  track();
}
void Window::remember() {
  state.setValue("folder", store.folder);
  state.setValue("file", store.path.isEmpty()
                             ? QString()
                             : QDir(store.folder).relativeFilePath(store.path));
  state.setValue("position", edit.textCursor().position());
  state.sync();
}
bool Window::flush() {
  autosave.stop();
  if (!dirty)
    return true;
  if (history.text != store.text() && !store.save(history.text)) {
    failed = true;
    message(store.error + "  ·  Ctrl+K → Save a copy", true);
    return false;
  }
  if (failed)
    notice.clear();
  failed = dirty = false;
  track();
  remember();
  return true;
}
void Window::closeEvent(QCloseEvent *e) {
  if (!flush()) {
    e->ignore();
    return;
  }
  if (!store.folder.isEmpty())
    remember();
  e->accept();
}
void Window::load(int pos) {
  if (!original.isEmpty())
    dismiss();
  loading = true;
  if (!currentPath.isEmpty() && currentPath != store.path && !dirty) {
    history.boundary();
    buffers.insert(currentPath, new History(history), history.cost());
  }
  currentPath = store.path;
  autosave.stop();
  dirty = failed = false;
  notice.clear();
  if (!watcher.files().isEmpty())
    watcher.removePaths(watcher.files());
  if (!watcher.directories().isEmpty())
    watcher.removePaths(watcher.directories());
  if (!store.path.isEmpty())
    watcher.addPath(QFileInfo(store.path).absolutePath());
  track();
  edit.setReadOnly(store.path.isEmpty());
  edit.markdown.setFile(store.path);
  edit.setPlainText(store.text());
  std::unique_ptr<History> cached(buffers.take(currentPath));
  if (cached && cached->text == store.text()) {
    history = std::move(*cached);
    pos = history.position();
  } else
    history.reset();
  jump(pos);
  modal.reset();
  history.boundary();
  showTitle();
  remember();
  loading = false;
  dismiss();
}
void Window::open(QString name, bool create) {
  if (!flush())
    return;
  if (!create && QDir(store.folder).filePath(name) == store.path) {
    checkFile();
    return;
  }
  if (!(create ? store.create(name) : store.open(name))) {
    message(store.error);
    return;
  }
  load();
  if (create) {
    QKeyEvent insert(QEvent::KeyPress, Qt::Key_I, Qt::NoModifier, "i");
    modal.key(&insert);
  }
}
void Window::directory(QString path, QString name) {
  if (!flush())
    return;
  if (!store.setFolder(path)) {
    if (store.folder.isEmpty()) {
      edit.setReadOnly(true);
      display("commands");
    }
    message(store.error, true);
    return;
  }
  if (!name.isEmpty() && store.open(name)) {
    load(path == state.value("folder") && name == state.value("file")
             ? state.value("position").toInt()
             : 0);
  } else {
    auto error = store.error;
    load();
    if (!error.isEmpty())
      message(error);
  }
}
void Window::duplicate(QString name) {
  Store next;
  if (!next.setFolder(store.folder) || !next.create(name) ||
      !next.save(history.text)) {
    message(next.error, true);
    return;
  }
  store = next;
  load(edit.textCursor().position());
  message("Copy saved");
}

void Window::dismiss() {
  if (!original.isEmpty()) {
    modal.restore(original, originalPrimary);
    edit.verticalScrollBar()->setValue(originalScroll);
    original.clear();
  }
  if (page == "search" || page == "selectRegex") {
    matches.clear();
    searchBar.hide();
    popup.insertWidget(0, &input);
    input.show();
    notice.show();
  }
  page.clear();
  updateStats();
  panel.hide();
  if (preferences) {
    preferences->hide();
    preferences->deleteLater();
    preferences = nullptr;
    input.show();
    results.show();
    edit.setEnabled(true);
  }
  edit.setFocus();
  update();
}
void Window::display(QString type) {
  page = type;
  items.clear();
  input.clear();
  QString prompt;
  if (type == "open") {
    prompt = "Find or create a note";
    items.append({"Choose folder…", "folder", QDir(store.folder).dirName()});
    auto task = new QFutureWatcher<QStringList>(this);
    connect(task, &QFutureWatcherBase::finished, this,
            [this, task, dir = store.folder] {
              task->deleteLater();
              if (page != "open" || dir != store.folder)
                return;
              items.resize(1);
              for (auto &name : task->result())
                items.append({name.chopped(3), "file:" + name, {}});
              filter();
            });
    if (!store.folder.isEmpty())
      task->setFuture(QtConcurrent::run(Store::list, store.folder));
    else
      task->deleteLater();
  } else if (type == "commands" || type == "commandLine") {
    prompt = type == "commands" ? "Run a command" : ":";
    auto add = [&](QString label, QString id) {
      items.append({label, id, keys.value(id)});
    };
    add("Find or create note", "open");
    add("Choose folder…", "folder");
    add("Copy note for Google Docs", "copyAll");
    add("Writing settings", "settings");
    add("Go to heading", "outline");
    add("Find in note", "search");
    add("Selection word count", "wordCount");
    add(showStats ? "Hide contextual counts" : "Show contextual counts", "toggleStats");
    add("Cycle list style", "cycleList");
    add("Toggle task checked", "toggleTask");
    add("Next match", "next");
    add("Previous match", "previous");
    add("Save a copy…", "duplicate");
    add("Save note", "save");
    add("Undo history", "history");
    add("Undo", "undo");
    add("Redo", "redo");
    add("Earlier change", "earlier");
    add("Later change", "later");
    add("Copy selection", "copy");
    add("Paste text or image", "paste");
    add("Select matches", "selectRegex");
    add("Split selection", "splitRegex");
    add("Reload settings", "reload");
    add("Close window", "close");
  } else if (type == "outline") {
    auto data = history.text.toUtf8();
    auto count = outline(
        data.constData(), data.size(), this,
        [](void *context, size_t at, const char *s, size_t len) {
          auto w = static_cast<Window *>(context);
          w->items.append(
              {QString::fromUtf8(s, len), "jump:" + QString::number(at), {}});
        });
    prompt = QString("Headings   ·   %1 words").arg(count);
  } else if (type == "history") {
    auto labels = history.labels();
    for (int i = labels.size() - 1; i >= 0; --i)
      items.append({labels[i], "change:" + QString::number(i), {}});
    prompt = "Undo history";
  } else if (type == "search")
    prompt = "Find  ·  regular expression";
  else if (type == "duplicate")
    prompt = "Name the copy";
  else
    prompt = type == "selectRegex" ? "Select matches" : "Split on matches";
  input.setPlaceholderText(prompt);
  input.setAccessibleName(prompt);
  if (type == "search" || type == "selectRegex") {
    original = modal.selections();
    originalPrimary = modal.primaryIndex();
    originalScroll = edit.verticalScrollBar()->value();
    searchPrefix.setText(type == "search" ? "/" : "s");
    matchCount.clear();
    stats.hide();
    results.clear();
    notice.hide();
    searchRow.insertWidget(1, &input, 1);
    input.show();
    searchBar.show();
  } else {
    filter();
    panel.raise();
    panel.show();
  }
  input.setFocus();
}

static int score(QStringView name, QStringView term) {
  if (term.isEmpty())
    return 0;
  auto i = name.indexOf(term, 0, Qt::CaseInsensitive);
  if (i >= 0)
    return i + name.size() - term.size();
  int pos = 0;
  for (auto ch : term) {
    pos = name.indexOf(ch, pos, Qt::CaseInsensitive);
    if (pos < 0)
      return -1;
    ++pos;
  }
  return 10000 + pos;
}
void Window::filter() {
  auto term = input.text().trimmed();
  results.clear();
  QVector<QPair<int, int>> matches;
  bool exact = false;
  auto note =
      term.endsWith(".md", Qt::CaseInsensitive) ? term.chopped(3) : term;
  for (int i = 0; i < items.size(); ++i) {
    auto &row = items.at(i);
    if (page == "open" && row.id.startsWith("file:") &&
        !row.label.compare(note, Qt::CaseInsensitive))
      exact = true;
    int rank = score(row.label, page == "open" ? note : term);
    if (rank >= 0)
      matches.append({row.id == "folder" && page == "open" ? 100000 : rank, i});
  }
  std::partial_sort(matches.begin(), matches.begin() + qMin(80, matches.size()),
                    matches.end());
  auto append = [&](Row row) {
    auto item = new QListWidgetItem(row.label, &results);
    item->setData(Qt::UserRole, row.id);
    if (!row.hint.isEmpty()) {
      auto hint = new QLabel(row.hint);
      hint->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
      hint->setStyleSheet("color:" + muted.name() +
                          ";padding-right:14px;font-size:13px;");
      hint->setAttribute(Qt::WA_TransparentForMouseEvents);
      results.setItemWidget(item, hint);
    }
  };
  bool create =
      page == "open" && !term.isEmpty() && !exact && !store.folder.isEmpty();
  for (int i = 0; i < qMin(80, matches.size()); ++i)
    append(items.at(matches[i].second));
  if (create)
    append({"Create “" + note + "”", "create:" + note + ".md", "Shift+Enter"});
  results.setCurrentRow(0);
  arrange();
}
void Window::choose() {
  auto type = page;
  auto value = input.text();
  auto id = results.currentItem()
                ? results.currentItem()->data(Qt::UserRole).toString()
                : QString();
  if (type == "commandLine") {
    static const QMap<QString, QString> aliases = {
        {"w", "save"},          {"q", "close"},     {"wq", "close"},
        {"earlier", "earlier"}, {"later", "later"}, {"undo", "undo"},
        {"redo", "redo"},       {"open", "open"}};
    id = aliases.value(value, id);
  }
  if (type == "search" || type == "selectRegex") {
    if (value.isEmpty() && type == "search")
      input.setText(modal.searchPattern());
    if (matches.isEmpty()) {
      if (input.text().isEmpty())
        dismiss();
      return;
    }
    modal.setSearchPattern(input.text());
    original.clear();
    dismiss();
    return;
  }
  if (type == "splitRegex") {
    dismiss();
    modal.regex(value, true);
    return;
  }
  if (type == "duplicate" && !value.trimmed().isEmpty()) {
    dismiss();
    value = value.trimmed();
    duplicate(value.endsWith(".md", Qt::CaseInsensitive) ? value
                                                         : value + ".md");
    return;
  }
  if (id.isEmpty())
    return;
  dismiss();
  action(id);
}
void Window::jump(int at) {
  auto c = edit.textCursor();
  c.setPosition(qBound(0, at, edit.document()->characterCount() - 1));
  edit.setTextCursor(c);
  edit.ensureCursorVisible();
  modal.refresh();
}
QString Window::selectionStats() const {
  const auto ranges = modal.selections();
  static const QRegularExpression word(R"([\p{L}\p{N}][\p{L}\p{M}\p{N}]*(?:['’][\p{L}\p{M}\p{N}]+)*)");
  int count = 0;
  for (const auto &range : ranges) {
    auto words = word.globalMatch(range.selectedText());
    while (words.hasNext()) {
      words.next();
      ++count;
    }
  }
  const auto total = QString::number(count) + (count == 1 ? " word" : " words");
  if (ranges.size() <= 1)
    return total;
  return QString("Selection %1/%2  ·  %3").arg(modal.primaryIndex() + 1).arg(ranges.size()).arg(total);
}

void Window::updateStats() {
  const bool visible = showStats && page != "search" && page != "selectRegex" &&
                       (modal.mode() == "SELECT" || modal.selections().size() > 1);
  if (visible)
    stats.setText(selectionStats());
  stats.setVisible(visible);
}

static QRegularExpression patternFor(const QString &value) {
  QRegularExpression::PatternOptions options = QRegularExpression::UseUnicodePropertiesOption;
  if (value == value.toLower())
    options |= QRegularExpression::CaseInsensitiveOption;
  return QRegularExpression(value, options);
}

static QTextCursor wholeNote(QTextDocument *doc) {
  QTextCursor cursor(doc);
  cursor.select(QTextCursor::Document);
  return cursor;
}

static int nextMatch(const QList<QTextCursor> &hits, const QTextCursor &from, bool reverse) {
  if (reverse) {
    for (int i = hits.size() - 1; i >= 0; --i)
      if (hits[i].selectionEnd() <= from.selectionStart())
        return i;
    return hits.size() - 1;
  }
  for (int i = 0; i < hits.size(); ++i)
    if (hits[i].selectionStart() >= from.selectionEnd() &&
        hits[i].selectionStart() > from.selectionStart())
      return i;
  return 0;
}

void Window::preview() {
  const bool scoped = page == "selectRegex";
  const auto re = patternFor(input.text());
  matches = modal.matches(scoped ? original : QList<QTextCursor>{wholeNote(edit.document())}, re);
  if (matches.isEmpty()) {
    modal.restore(original, originalPrimary);
    edit.verticalScrollBar()->setValue(originalScroll);
    matchCount.setText(input.text().isEmpty() ? "" : re.isValid() ? "No matches" : "Invalid pattern");
    return;
  }
  matchIndex = scoped ? 0 : nextMatch(matches, original.at(originalPrimary), false);
  showMatch();
}

void Window::showMatch() {
  if (page == "selectRegex")
    modal.restore(matches, matchIndex);
  else
    modal.restore({matches.at(matchIndex)}, 0);
  edit.ensureCursorVisible();
  matchCount.setText(showStats ? QString("%1/%2").arg(matchIndex + 1).arg(matches.size()) : "");
}

void Window::find(bool reverse) {
  const auto query = modal.searchPattern();
  if (query.isEmpty())
    return;
  const auto hits = modal.matches({wholeNote(edit.document())}, patternFor(query));
  if (hits.isEmpty()) {
    message("No matches");
    return;
  }
  const int index = nextMatch(hits, edit.textCursor(), reverse);
  if (modal.mode() == "SELECT") {
    auto selections = modal.selections();
    selections.append(hits.at(index));
    modal.restore(selections, selections.size() - 1);
  } else
    modal.restore({hits.at(index)}, 0);
  edit.ensureCursorVisible();
  if (showStats)
    message(QString("%1/%2").arg(index + 1).arg(hits.size()));
}
void Window::changeList(Lists::Action action, QTextBlock clicked) {
  if (store.path.isEmpty() || edit.isReadOnly())
    return;
  history.boundary();
  auto ranges = modal.selections();
  const auto primary = modal.primaryIndex();
  Lists::change(ranges, action, clicked);
  modal.restore(ranges, primary);
  history.boundary();
}

void Window::action(QString id) {
  if (id == "close") {
    close();
    return;
  }
  if (id == "folder") {
    if (!flush())
      return;
    auto dir =
        QFileDialog::getExistingDirectory(this, "Choose folder", store.folder);
    if (!dir.isEmpty())
      directory(dir);
    return;
  }
  if (id == "settings") {
    settings();
    return;
  }
  if (id == "reload") {
    theme();
    return;
  }
  if (id.startsWith("file:")) {
    open(id.mid(5));
    return;
  }
  if (id.startsWith("create:")) {
    open(id.mid(7), true);
    return;
  }
  if (id == "open" || id == "commands" || id == "commandLine") {
    display(id);
    return;
  }
  if (store.path.isEmpty())
    return;
  if (id.startsWith("jump:")) {
    jump(id.mid(5).toInt());
    return;
  }
  if (id == "undo" || id == "redo" || id == "earlier" || id == "later" ||
      id.startsWith("change:")) {
    loading = true;
    if (history.go(id.startsWith("change:") ? id.mid(7).toInt()
                                            : history.target(id))) {
      dirty = true;
      autosave.start(450);
    } else
      message("No further change");
    loading = false;
    return;
  }
  if (id == "wordCount")
    message(selectionStats());
  else if (id == "toggleStats") {
    showStats = !showStats;
    state.setValue("overrides/showStats", showStats);
    updateStats();
  } else if (id == "save") {
    flush();
  } else if (id == "cycleList" || id == "toggleTask")
    changeList(id == "cycleList" ? Lists::Cycle : Lists::Toggle);
  else if (id == "copyAll" || id == "copy")
    edit.markdown.copy(id == "copyAll");
  else if (id == "paste")
    edit.paste();
  else if (id == "next" || id == "previous")
    find(id == "previous");
  else
    display(id);
}

bool Window::eventFilter(QObject *object, QEvent *event) {
  if (event->type() == QEvent::MouseButtonPress && object == edit.viewport()) {
    if (searchBar.isVisible())
      dismiss();
    auto mouse = static_cast<QMouseEvent *>(event);
    if (mouse->button() == Qt::LeftButton && !edit.isReadOnly()) {
      auto block = edit.markdown.taskAt(mouse->position());
      if (block.isValid()) {
        changeList(Lists::Toggle, block);
        return true;
      }
    }
  }
  if (event->type() != QEvent::KeyPress)
    return false;
  auto e = static_cast<QKeyEvent *>(event);
  auto key = e->key();
  if (e->modifiers() &
      (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)) {
    for (auto it = keys.cbegin(); it != keys.cend(); ++it) {
      if (!it.value().isEmpty() &&
          QKeySequence(it.value()) == QKeySequence(e->keyCombination())) {
        if (object == &input && it.key() != "commands" && it.key() != "open" &&
            it.key() != "settings")
          return false;
        history.boundary();
        dismiss();
        action(it.key());
        modal.refresh();
        return true;
      }
    }
  }
  if (object == &input) {
    if (page == "open" && (key == Qt::Key_Return || key == Qt::Key_Enter) &&
        e->modifiers() & Qt::ShiftModifier) {
      if (results.count()) {
        results.setCurrentRow(results.count() - 1);
        if (results.currentItem()
                ->data(Qt::UserRole)
                .toString()
                .startsWith("create:"))
          choose();
      }
      return true;
    }
    if (key == Qt::Key_Escape) {
      dismiss();
      return true;
    }
    if (key == Qt::Key_Up || key == Qt::Key_Down || key == Qt::Key_Tab) {
      if (searchBar.isVisible() && !matches.isEmpty()) {
        matchIndex = (matchIndex + matches.size() + (key == Qt::Key_Up ? -1 : 1)) % matches.size();
        showMatch();
        return true;
      }
      int count = results.count();
      if (count)
        results.setCurrentRow(
            (results.currentRow() + count + (key == Qt::Key_Up ? -1 : 1)) %
            count);
      return true;
    }
    return false;
  }
  if (store.path.isEmpty())
    return true;
  const bool inserting = modal.mode() == "INSERT";
  if (!inserting)
    history.boundary();
  bool handled = modal.key(e);
  if (modal.mode() != "INSERT")
    history.boundary();
  else if (!inserting)
    history.boundary(true);
  return handled;
}

void Window::settings() {
  page = "settings";
  input.hide();
  results.hide();
  edit.setEnabled(false);
  preferences = new QScrollArea;
  preferences->setWidgetResizable(true);
  preferences->setFrameShape(QFrame::NoFrame);
  popup.addWidget(preferences);
  auto body = new QWidget;
  preferences->setWidget(body);
  preferences->viewport()->setAutoFillBackground(false);
  body->setAutoFillBackground(false);
  auto form = new QGridLayout(body);
  form->setContentsMargins(12, 10, 12, 8);
  form->setHorizontalSpacing(6);
  form->setVerticalSpacing(10);
  form->setColumnStretch(0, 1);
  auto heading = new QLabel("Writing settings");
  heading->setObjectName("heading");
  form->addWidget(heading, 0, 0, 1, 5);
  form->addWidget(new QLabel("Typeface"), 1, 0);
  auto fonts = new TypefaceSelect(edit.font());
  form->addWidget(fonts, 1, 1, 1, 4);
  QMap<QString, QSpinBox *> controls;
  auto add = [&](QString name, QString key, int lo, int hi, int value) {
    int row = form->rowCount();
    form->addWidget(new QLabel(name), row, 0);
    auto box = new QSpinBox;
    box->setFrame(false);
    box->setAccessibleName(name);
    box->setAlignment(Qt::AlignCenter);
    box->setRange(lo, hi);
    box->setValue(value);
    auto unit = new QLabel(key == "opacity" ? "%" : "px");
    unit->setObjectName("unit");
    unit->setAlignment(Qt::AlignCenter);
    unit->setFixedWidth(24);
    box->setAccessibleDescription(unit->text());
    form->addWidget(box, row, 2);
    form->addWidget(unit, row, 3);
    for (bool up : {false, true}) {
      auto step = new QPushButton(up ? "+" : "−");
      step->setAccessibleName((up ? "Increase " : "Decrease ") + name);
      step->setFocusPolicy(Qt::ClickFocus);
      step->setAutoRepeat(true);
      step->setFixedWidth(32);
      connect(step, &QPushButton::clicked, box,
              up ? &QSpinBox::stepUp : &QSpinBox::stepDown);
      form->addWidget(step, row, up ? 4 : 1);
    }
    controls[key] = box;
  };
  add("Text size", "size", 10, 72, edit.font().pixelSize());
  add("Line spacing", "spacing", 0, 48, setting("spacing", 8).toInt());
  add("Column width", "width", 300, 2000, widthLimit);
  add("Side margins", "margin", 8, 220, margin);
  add("Opacity", "opacity", 30, 100, qRound(bg.alphaF() * 100));
  auto actions = new QHBoxLayout;
  actions->setSpacing(12);
  actions->setContentsMargins(0, 10, 0, 0);
  form->addLayout(actions, form->rowCount(), 0, 1, 5);
  auto reset = new QPushButton("Defaults");
  auto cancel = new QPushButton("Cancel");
  auto save = new QPushButton("Save");
  save->setObjectName("save");
  actions->addWidget(reset);
  actions->addStretch();
  actions->addWidget(cancel);
  actions->addWidget(save);
  connect(cancel, &QPushButton::clicked, this, &Window::dismiss);
  connect(reset, &QPushButton::clicked, this, [this] {
    state.remove("overrides");
    dismiss();
    theme();
  });
  connect(save, &QPushButton::clicked, this, [this, fonts, controls] {
    state.setValue("overrides/font", fonts->currentText());
    for (auto it = controls.begin(); it != controls.end(); ++it)
      state.setValue("overrides/" + it.key(), it.key() == "opacity"
                                                  ? it.value()->value() / 100.
                                                  : it.value()->value());
    state.sync();
    dismiss();
    theme();
  });
  new QShortcut(QKeySequence::Cancel, preferences, [this] { dismiss(); });
  new QShortcut(QKeySequence::Save, preferences, [save] { save->click(); });
  panel.raise();
  panel.show();
  arrange();
  fonts->setFocus();
}
