#pragma once

#include <QColor>
#include <QObject>
#include <functional>

class QMimeData;
class QTextBlock;
class QTextEdit;

class Markdown : public QObject {
public:
  explicit Markdown(QTextEdit *editor);
  void setFile(QString absoluteNotePath);
  void theme(QColor accent, QColor muted, QColor heading = {});
  void spacing(int extraPixels);
  void selectionChanged();
  void copy(bool whole);
  bool pasteImage(const QMimeData *data);
  QTextBlock taskAt(QPointF point) const;
  std::function<void(QString)> error;

private:
  class Layout;
  QTextEdit *editor;
  Layout *layout;
};
