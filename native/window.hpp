#pragma once
#include "history.hpp"
#include "list.hpp"
#include "markdown.hpp"
#include "modal.hpp"
#include "store.hpp"
#include <QtWidgets>

struct Editor : QTextEdit {
  Markdown markdown{this};
  void insertFromMimeData(const QMimeData *) override;
  bool canInsertFromMimeData(const QMimeData *) const override;
};

class Window : public QWidget {
  Editor edit;
  Modal modal{&edit};
  History history{&edit, &modal};
  QCache<QString, History> buffers{96 * 1024};
  QString currentPath;
  Store store;
  QSettings state{QSettings::IniFormat, QSettings::UserScope, "quill", "state"};
  QSettings config{QSettings::IniFormat, QSettings::UserScope, "quill",
                   "config"};
  QLabel title, notice, stats;
  QVBoxLayout layout{this};
  QHBoxLayout footer;
  QFrame panel{this};
  QFrame searchBar;
  QHBoxLayout searchRow{&searchBar};
  QLabel searchPrefix, matchCount;
  QScrollArea *preferences = nullptr;
  QVBoxLayout popup{&panel};
  QLineEdit input;
  QListWidget results;
  QTimer autosave, fade, debounce;
  QFileSystemWatcher watcher;
  QString page, query;
  QList<QTextCursor> original, matches;
  int originalPrimary = 0, originalScroll = 0, matchIndex = 0;
  bool showStats = true;
  struct Row {
    QString label, id, hint;
  };
  QList<Row> items;
  QMap<QString, QString> keys;
  QColor bg, fg, accent, muted;
  bool loading = false, dirty = false, failed = false;
  int widthLimit = 720, margin = 40;
  QVariant setting(QString key, QVariant fallback) const;
  void theme();
  void arrange();
  void message(QString text, bool sticky = false);
  void settings();
  void display(QString type);
  void filter();
  void choose();
  void dismiss();
  void action(QString id);
  void changeList(Lists::Action action, QTextBlock clicked = {});
  void jump(int at);
  void find(bool reverse);
  void preview();
  void showMatch();
  QString selectionStats() const;
  void updateStats();
  void showTitle();
  void track();
  void checkFile();
  void remember();
  bool flush();
  void load(int pos = 0);
  void open(QString name, bool create = false);
  void directory(QString path, QString name = {});
  void duplicate(QString name);
  void paintEvent(QPaintEvent *) override;
  void resizeEvent(QResizeEvent *) override;
  void closeEvent(QCloseEvent *) override;
  bool eventFilter(QObject *, QEvent *) override;

public:
  explicit Window(QString initial);
};
