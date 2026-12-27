#pragma once

#include <QAbstractListModel>
#include <QDBusConnection>
#include <QDBusObjectPath>
#include <QHash>
#include <QSet>
#include <QTimer>
#include <QtQml/qqmlregistration.h>
#include <functional>

// Drives and partitions from UDisks2 (the service GNOME/KDE/Thunar use to mount
// things without root). Lists removable media and non-system partitions,
// mounted or not, and can mount, unmount, unlock (LUKS) and safely remove them.
// Phones (Android over MTP, iPhone over AFC), cameras (PTP) and mounted network shares
// come from GVfs through GIO, as in Nautilus and Thunar; they are browsed through GVfs's
// FUSE folder (/run/user/UID/gvfs/…). Their ids start with "gio:".
class Drives : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    Q_PROPERTY(bool available READ available NOTIFY availableChanged)
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    // Built with GIO, so servers can be connected to (through GVfs).
    Q_PROPERTY(bool canConnect READ canConnect CONSTANT)
    Q_PROPERTY(bool connecting READ connecting NOTIFY connectingChanged)

public:
    enum Roles {
        IdRole = Qt::UserRole + 1, NameRole, DetailRole, KindRole, MountPointRole, MountedRole,
        TotalRole, FreeRole, CanEjectRole, LockedRole, BusyRole, DeviceRole
    };

    explicit Drives(QObject *parent = nullptr);

    int rowCount(const QModelIndex &p = {}) const override { return p.isValid() ? 0 : m_rows.size(); }
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    bool available() const { return m_available; }
    int count() const { return m_rows.size(); }

    Q_INVOKABLE QVariantMap get(const QString &id) const;
    Q_INVOKABLE void mount(const QString &id);
    Q_INVOKABLE void unmount(const QString &id);
    // Unmounts everything on the physical drive, locks it if encrypted, then powers it off.
    Q_INVOKABLE void eject(const QString &id);
    Q_INVOKABLE void unlock(const QString &id, const QString &passphrase);
    Q_INVOKABLE void refresh();
    // Mount point of the drive that contains `path`, or "".
    Q_INVOKABLE QString mountPointFor(const QString &path) const;

    // ---- Network servers (GVfs: smb, sftp, ftp, ftps, dav, davs, nfs, afp)
    bool canConnect() const;
    bool connecting() const { return !m_connectUri.isEmpty(); }
    // Connects (asking for a login through loginNeeded() when the server wants one), then
    // serverConnected() with the folder to open. Already connected: straight to it.
    Q_INVOKABLE void connectToServer(const QString &uri);
    Q_INVOKABLE void cancelConnect();
    // remember: 0 never, 1 until logout, 2 in the keyring
    Q_INVOKABLE void answerLogin(int request, const QString &user, const QString &domain,
                                 const QString &password, bool anonymous, int remember);
    // choice: index into the choices, or -1 to give up
    Q_INVOKABLE void answerQuestion(int request, int choice);
    // [{uri, label}] most recent first; passwords are never stored here.
    Q_INVOKABLE QVariantList recentServers() const;
    Q_INVOKABLE void forgetServer(const QString &uri);

signals:
    void availableChanged();
    void countChanged();
    void mounted(const QString &id, const QString &mountPoint);
    void unmounted(const QString &id, const QString &oldMountPoint);
    void ejected(const QString &id, const QString &name);
    void passwordNeeded(const QString &id, const QString &name, bool retry);
    void message(const QString &text, bool isError);
    void connectingChanged();
    void loginNeeded(int request, const QString &uri, const QString &message, const QString &user,
                     const QString &domain, bool needUser, bool needDomain, bool needPassword,
                     bool anonymousOk, bool canSave, bool retry);
    void questionAsked(int request, const QString &message, const QStringList &choices);
    // The server took back its question (timed out, or the connection dropped).
    void promptsClosed();
    void serverConnected(const QString &uri, const QString &path);
    void serverFailed(const QString &uri, const QString &message);
    void recentServersChanged();

private slots:
    void scheduleRefresh();
    void scheduleGioRefresh() { scheduleGio(); }

private:
    struct Row {
        QString id;          // UDisks block object path
        QString name, detail, kind, device, mountPoint;
        QString drive;       // UDisks drive object path ("/" if none)
        QString cleartext;   // encrypted: unlocked device object path, "/" when locked
        qint64 total = 0, free = 0;
        bool mounted = false, canEject = false, locked = false, busy = false, encrypted = false;
        bool gio = false;
    };

    void onObjects(const QVariant &reply);
    // Shows UDisks rows and GVfs rows together.
    void publish();
    // GVfs (drives_gio.cpp); all no-ops when built without GIO.
    void gioInit();
    void gioCollect();
    void gioMount(const QString &id);
    void gioUnmount(const QString &id, bool eject);
    void scheduleGio();
    QList<Row> m_udisksRows, m_gioRows;
    void *m_gioMonitor = nullptr;
    QTimer m_gioDebounce;
    int indexOf(const QString &id) const;
    void setBusy(const QString &id, bool busy);
    void callAsync(const QString &path, const QString &iface, const QString &method,
                   const QVariantList &args, std::function<void(const QVariantList &)> ok,
                   std::function<void(const QString &name, const QString &msg)> fail);
    void powerOff(const QString &driveId, const QString &name);
    static QString friendlyError(const QString &name, const QString &msg);

    QDBusConnection m_bus;
    bool m_available = false;
    QList<Row> m_rows;
    QSet<QString> m_busy;
    QTimer m_debounce;
    QHash<QString, QString> m_pendingNavigate; // cleartext / block id -> original row id

    // Connecting to a server (drives_gio.cpp)
    void rememberServer(const QString &uri);
public:
    // Used by the GIO callbacks in drives_gio.cpp.
    void serverAsk(void *op, const QString &message, const QString &user, const QString &domain, int flags);
    void serverQuestion(void *op, const QString &message, const QStringList &choices);
    void serverAborted(void *op);
    void serverFinished(bool ok, bool cancelled, const QString &error, const QString &path);
private:
    QString m_connectUri;
    void *m_connectOp = nullptr;      // GMountOperation
    void *m_connectCancel = nullptr;  // GCancellable
    int m_request = 0;
    int m_asks = 0;
};
