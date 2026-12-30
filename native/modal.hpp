#pragma once

#include <QObject>
#include <QTextCursor>
#include <functional>
#include <memory>

class QTextEdit;
class QKeyEvent;

class Modal : public QObject {
public:
  explicit Modal(QTextEdit *);
  ~Modal() override;
  bool key(QKeyEvent *);
  void reset();
  void refresh();
  QList<QTextCursor> selections() const;
  QList<QTextCursor> insertSelections() const;
  int primaryIndex() const;
  void restore(const QList<QTextCursor> &, int primary);
  QString mode() const;
  QString searchPattern() const;
  void setSearchPattern(const QString &);
  QList<QTextCursor> matches(const QList<QTextCursor> &, const QRegularExpression &) const;
  void regex(QString pattern, bool split);
  std::function<void(QString)> action;
  std::function<void()> selectionChanged;

private:
  struct Engine;
  std::unique_ptr<Engine> engine;
};
