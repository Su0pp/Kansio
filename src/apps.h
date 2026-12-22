#pragma once

#include <QHash>
#include <QObject>
#include <QQuickImageProvider>
#include <QVariant>
#include <QtQml/qqmlregistration.h>

// Installed applications and file associations, per the XDG specs:
//  - Desktop Entry spec (*.desktop in $XDG_DATA_HOME/applications and $XDG_DATA_DIRS/applications)
//  - MIME Applications Associations spec (mimeapps.list)
// Setting a default writes ~/.config/mimeapps.list, so xdg-open and other apps follow it.
class Apps : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

public:
    explicit Apps(QObject *parent = nullptr);

    // { name, comment, mime } for a file
    Q_INVOKABLE QVariantMap typeInfo(const QString &path) const;
    // Apps for this file's type, default first: [{ id, name, icon, isDefault }]
    Q_INVOKABLE QVariantList appsFor(const QString &path);
    // Every visible app, sorted by name.
    Q_INVOKABLE QVariantList allApps();
    // { id, name, icon } of the default app, or {} if none.
    Q_INVOKABLE QVariantMap defaultFor(const QString &path);
    // Makes `appId` the default for the type of `path`.
    Q_INVOKABLE bool setDefault(const QString &path, const QString &appId);
    // Opens the files with the given app. Returns false if it couldn't be started.
    Q_INVOKABLE bool launch(const QString &appId, const QStringList &paths);
    // Opens files with their default apps (grouped, so one app gets all its files at once),
    // the way Kansio itself resolves them, rather than through xdg-open/the portal, which can
    // ask again even when a default is set. Returns the files no app could take.
    Q_INVOKABLE QStringList openWithDefaults(const QStringList &paths);
    static Apps *instance();
    // The terminal's command and what goes before a program to run in it; {} if none is found.
    static QStringList terminalCommand();

signals:
    void message(const QString &text, bool isError);

private:
    struct App {
        QString id, file, name, comment, exec, icon;
        QStringList mimeTypes, categories;
        bool terminal = false;
        bool visible = true;
    };
    struct Assoc {
        QHash<QString, QStringList> defaults, added, removed;
    };

    void load();
    void loadAssociations();
    QString mimeOf(const QString &path) const;
    QStringList mimeChain(const QString &mime) const; // mime, aliases, ancestors
    QStringList candidates(const QString &mime) const; // app ids, best first
    // Does this app work with this kind of file at all (text, image, audio, video, …)?
    bool fits(const App &a, const QString &mime) const;
    static QString groupOf(const QString &mime);
    QString defaultId(const QString &mime) const;
    QVariantMap toMap(const App &a, bool isDefault) const;
    QStringList expandExec(const App &a, const QStringList &paths, QList<QStringList> *runs) const;

    QHash<QString, App> m_apps;
    Assoc m_assoc;
    qint64 m_loadedAt = 0;
};

// image://appicon/<name or absolute path> — icons from the user's icon theme.
class AppIconProvider : public QQuickImageProvider
{
public:
    AppIconProvider() : QQuickImageProvider(QQuickImageProvider::Image) {}
    QImage requestImage(const QString &id, QSize *size, const QSize &requestedSize) override;

    // Picks the icon theme from GTK/KDE settings when Qt has none (Hyprland & co).
    static void setupIconTheme();
};
