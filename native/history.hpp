#pragma once
#include <QDateTime>
#include <QTextEdit>

class History {
  struct Change {
    int at;
    QString before, after;
  };
  struct Point {
    int parent = -1, redo = -1, anchor = 0, pos = 0;
    QList<Change> changes;
    QDateTime time;
  };
  QTextEdit *edit;
  QList<Point> nodes;
  int head = 0;
  bool grouping = false;
  qsizetype bytes = 0;
  void remember();
  void apply(int index, bool forward);

public:
  QString text;
  explicit History(QTextEdit *e) : edit(e) { reset(); }
  void reset();
  void boundary();
  bool record(int at, int removed, int added);
  bool go(int index);
  int target(QString action) const;
  int position() const { return nodes[head].pos; }
  int cost() const { return qMax(1024, (bytes + text.size() * 2) / 1024); }
  QStringList labels() const;
};
