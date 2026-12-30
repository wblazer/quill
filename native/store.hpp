#pragma once

#include <QByteArray>
#include <QStringList>

class Store {
public:
  QString folder, path, error;

  bool setFolder(QString absoluteDir);
  bool open(QString relativeName);
  bool create(QString relativeName);
  QString text() const;
  bool save(QString text);
  bool changed() const;
  static QStringList list(QString absoluteDir);

private:
  QByteArray snapshot;
  QString content;
  QString newline = "\n";
  bool fail(QString message);
};
