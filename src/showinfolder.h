#pragma once

#include <QDBusContext>
#include <QObject>
#include <QStringList>
#include <QTimer>

// "Show in folder" from browsers, chat apps and the desktop portal: they all call
// org.freedesktop.FileManager1. D-Bus starts `kansio --file-manager` for that, a small
// process without a window that opens a Kansio window per request with the files selected,
// and leaves once those windows are closed.
class ShowInFolder : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.FileManager1")
public:
    explicit ShowInFolder(QObject *parent = nullptr);
    bool start();

    // The switch in Settings: a D-Bus service file in the user's own folder, which goes
    // before the ones other file managers install.
    static QString serviceFile();
    static bool isEnabled();
    static bool setEnabled(bool on);

public slots:
    Q_SCRIPTABLE void ShowFolders(const QStringList &uris, const QString &startupId);
    Q_SCRIPTABLE void ShowItems(const QStringList &uris, const QString &startupId);
    Q_SCRIPTABLE void ShowItemProperties(const QStringList &uris, const QString &startupId);

private:
    void open(const QString &mode, const QStringList &uris, const QString &startupId);
    int m_open = 0;
    QTimer m_idle;
};
