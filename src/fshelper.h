#pragma once

#include <QObject>
#include <QSettings>
#include <QVariant>
#include <QtQml/qqmlregistration.h>

// Small filesystem / formatting helpers exposed to QML as the `Fs` singleton.
class FsHelper : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Fs)
    QML_SINGLETON

    Q_PROPERTY(QString homePath READ homePath CONSTANT)

public:
    explicit FsHelper(QObject *parent = nullptr);

    QString homePath() const;

    // Sidebar sections. Each entry: { name, path, kind }
    Q_INVOKABLE QVariantList places() const;
    Q_INVOKABLE QVariantList bookmarks() const;
    // Each entry: { name, path, kind, total, free }
    Q_INVOKABLE QVariantList drives() const;

    Q_INVOKABLE QString normalize(const QString &path) const { return normalizePath(path); }
    Q_INVOKABLE QString parent(const QString &path) const { return parentPath(path); }
    Q_INVOKABLE bool isDir(const QString &path) const;
    Q_INVOKABLE QString prettyPath(const QString &path) const;
    Q_INVOKABLE QString fileName(const QString &path) const;
    // Breadcrumbs for the path bar: [{ name, path, kind }]
    Q_INVOKABLE QVariantList crumbs(const QString &path) const;

    Q_INVOKABLE QString formatSize(qint64 bytes) const;
    Q_INVOKABLE QString formatDate(qint64 msecs) const;
    Q_INVOKABLE QString formatDateLong(qint64 msecs) const;

    Q_INVOKABLE void openPath(const QString &path) const { openPathStatic(path); }
    Q_INVOKABLE void copyText(const QString &text) const;

    Q_INVOKABLE QVariant setting(const QString &key, const QVariant &fallback) const;
    Q_INVOKABLE void setSetting(const QString &key, const QVariant &value);

    static QString normalizePath(const QString &path);
    static QString parentPath(const QString &path);
    static void openPathStatic(const QString &path);
    // Absolute path -> kind ("home", "desktop", "documents", ...)
    static QHash<QString, QString> specialFolders();

private:
    mutable QSettings m_settings;
};
