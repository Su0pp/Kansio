#include "showinfolder.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrl>

#include <cstdio>

static const char *serviceName = "org.freedesktop.FileManager1";

ShowInFolder::ShowInFolder(QObject *parent)
    : QObject(parent)
{
    m_idle.setSingleShot(true);
    m_idle.setInterval(20 * 1000);
    connect(&m_idle, &QTimer::timeout, this, [this] {
        if (m_open > 0)
            return;
        // Name first, so a request arriving now starts a fresh process.
        QDBusConnection::sessionBus().unregisterService(QLatin1String(serviceName));
        QCoreApplication::quit();
    });
}

bool ShowInFolder::start()
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.registerObject(QStringLiteral("/org/freedesktop/FileManager1"), this, QDBusConnection::ExportScriptableSlots)
        || !bus.registerService(QLatin1String(serviceName))) {
        std::fprintf(stderr, "kansio: can't take %s: %s\n", serviceName,
                     bus.isConnected() ? "another file manager is running with it" : "no session bus");
        return false;
    }
    m_idle.start();
    return true;
}

void ShowInFolder::ShowFolders(const QStringList &uris, const QString &startupId) { open(QStringLiteral("--folders"), uris, startupId); }
void ShowInFolder::ShowItems(const QStringList &uris, const QString &startupId) { open(QStringLiteral("--select"), uris, startupId); }
void ShowInFolder::ShowItemProperties(const QStringList &uris, const QString &startupId) { open(QStringLiteral("--properties"), uris, startupId); }

void ShowInFolder::open(const QString &mode, const QStringList &uris, const QString &startupId)
{
    QStringList args{ mode };
    for (const QString &u : uris) {
        const QUrl url(u);
        if (url.isLocalFile())
            args << url.toLocalFile();
        else if (u.startsWith(QLatin1Char('/')) || u.startsWith(QLatin1String("trash:")))
            args << u;
    }
    if (args.size() < 2) {
        if (calledFromDBus())
            sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("Only files on this computer can be shown"));
        return;
    }
    auto *p = new QProcess(this);
    auto env = QProcessEnvironment::systemEnvironment();
    if (!startupId.isEmpty()) {
        // Lets the new window take the focus from the app that asked.
        env.insert(QStringLiteral("XDG_ACTIVATION_TOKEN"), startupId);
        env.insert(QStringLiteral("DESKTOP_STARTUP_ID"), startupId);
    }
    p->setProcessEnvironment(env);
    p->setProcessChannelMode(QProcess::ForwardedChannels);
    // Kept as a child, not detached: systemd and dbus-broker end everything a D-Bus
    // service started as soon as the service itself exits.
    ++m_open;
    auto done = [this, p] {
        p->deleteLater();
        if (--m_open == 0)
            m_idle.start();
    };
    connect(p, &QProcess::finished, this, done);
    connect(p, &QProcess::errorOccurred, this, [done](QProcess::ProcessError e) { if (e == QProcess::FailedToStart) done(); });
    p->start(QCoreApplication::applicationFilePath(), args);
}

// ---------------------------------------------------------------- the switch

QString ShowInFolder::serviceFile()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
        + QStringLiteral("/dbus-1/services/org.freedesktop.FileManager1.service");
}

bool ShowInFolder::isEnabled()
{
    QFile f(serviceFile());
    return f.open(QIODevice::ReadOnly) && f.readAll().contains("--file-manager");
}

bool ShowInFolder::setEnabled(bool on)
{
    const QString path = serviceFile();
    if (on) {
        // The installed Kansio if there is one, so a build folder can be deleted later.
        QString exe = QStandardPaths::findExecutable(QStringLiteral("kansio"));
        if (exe.isEmpty())
            exe = QCoreApplication::applicationFilePath();
        QDir().mkpath(QFileInfo(path).absolutePath());
        QSaveFile f(path);
        if (!f.open(QIODevice::WriteOnly))
            return false;
        exe.replace(QLatin1Char('\\'), QLatin1String("\\\\")).replace(QLatin1Char('"'), QLatin1String("\\\""));
        f.write(QStringLiteral("[D-BUS Service]\nName=org.freedesktop.FileManager1\nExec=\"%1\" --file-manager\n").arg(exe).toUtf8());
        if (!f.commit())
            return false;
    } else if (isEnabled() && !QFile::remove(path)) {
        return false;
    }
    QDBusConnection::sessionBus().asyncCall(QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.DBus"), QStringLiteral("/org/freedesktop/DBus"),
        QStringLiteral("org.freedesktop.DBus"), QStringLiteral("ReloadConfig")));
    return true;
}
