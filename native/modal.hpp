#pragma once

#include <QObject>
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
  QString mode() const;
  void regex(QString pattern, bool split);
  std::function<void(QString)> action;
  std::function<void()> selectionChanged;

private:
  struct Engine;
  std::unique_ptr<Engine> engine;
};
