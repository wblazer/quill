#pragma once
#include "modal.hpp"
#include <QDateTime>
#include <QTextEdit>

class History {
  struct Change {
    int at;
    QString before, after;
  };
  struct Selection {
    QList<QPair<int, int>> ranges;
    int primary = 0;
    qsizetype cost() const { return ranges.size() * sizeof(QPair<int, int>); }
  };
  struct Point {
    int parent = -1, redo = -1;
    Selection before, after;
    QList<Change> changes;
    QDateTime time;
  };
  QTextEdit *edit;
  Modal *modal;
  Selection current;
  QList<Point> nodes;
  int head = 0;
  bool grouping = false;
  qsizetype bytes = 0;
  void apply(int index, bool forward);

public:
  QString text;
  History(QTextEdit *e, Modal *m) : edit(e), modal(m) { reset(); }
  void reset();
  void boundary(bool enteringInsert = false);
  bool record(int at, int removed, int added);
  bool go(int index);
  int target(QString action) const;
  int position() const { return current.ranges.value(current.primary).second; }
  int cost() const { return qMax(1024, (bytes + text.size() * 2) / 1024); }
  QStringList labels() const;
};
