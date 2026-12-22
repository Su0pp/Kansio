#pragma once

#include <QString>
#include <QStringList>
#include <QVector>

// Recently used files, in the list GTK and other desktop apps share
// (~/.local/share/recently-used.xbel). Entries other apps wrote are kept as they are.
namespace Recent {

struct Item {
    QString path;
    qint64 when = 0; // ms since epoch: last opened or saved
};

QString file();
// Newest first, local files only. Doesn't check that they still exist.
QVector<Item> items();
// Settings → "Recent files": Kansio shows the list and adds what it opens.
bool enabled();
void add(const QStringList &paths);
void remove(const QStringList &paths);
void rename(const QString &from, const QString &to);
void clear();

}
