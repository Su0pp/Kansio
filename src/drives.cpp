#include "drives.h"

#include <QSettings>
#include <QUrl>
#include "fshelper.h"

#include <QDBusArgument>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>
#include <QStorageInfo>
#include <memory>
#include <functional>
#include <algorithm>

namespace {

const QString kService = QStringLiteral("org.freedesktop.UDisks2");
const QString kRoot = QStringLiteral("/org/freedesktop/UDisks2");
const QString kBlock = QStringLiteral("org.freedesktop.UDisks2.Block");
const QString kFs = QStringLiteral("org.freedesktop.UDisks2.Filesystem");
const QString kCrypt = QStringLiteral("org.freedesktop.UDisks2.Encrypted");
const QString kDrive = QStringLiteral("org.freedesktop.UDisks2.Drive");

using Props = QVariantMap;
using Ifaces = QHash<QString, Props>;
using Objects = QHash<QString, Ifaces>;

// 'ay' (NUL-terminated) -> QString
QString byteString(const QVariant &v)
{
    QByteArray b;
    if (v.canConvert<QDBusArgument>()) {
        const QDBusArgument a = v.value<QDBusArgument>();
        a >> b;
    } else {
        b = v.toByteArray();
    }
    return QString::fromUtf8(b.constData());
}

// 'aay' -> list of strings
QStringList byteStrings(const QVariant &v)
{
    QStringList out;
    if (!v.canConvert<QDBusArgument>())
        return out;
    const QDBusArgument a = v.value<QDBusArgument>();
    a.beginArray();
    while (!a.atEnd()) {
        QByteArray b;
        a >> b;
        out << QString::fromUtf8(b.constData());
    }
    a.endArray();
    return out;
}

QString objPath(const QVariant &v)
{
    if (v.canConvert<QDBusObjectPath>())
        return v.value<QDBusObjectPath>().path();
    return v.toString();
}

QString sizeText(qint64 b)
{
    if (b <= 0)
        return {};
    const char *u[] = {"B", "kB", "MB", "GB", "TB", "PB"};
    double v = double(b);
    int i = 0;
    while (v >= 1000 && i < 5) { v /= 1000; ++i; }
    // Disk sizes read nicer rounded: 31.9 GB -> 32 GB
    return QStringLiteral("%1 %2").arg(QString::number(v, 'f', v < 10 && i > 0 ? 1 : 0), QLatin1String(u[i]));
}

bool isSystemMount(const QString &mp)
{
    static const QStringList exact{"/", "/boot", "/boot/efi", "/efi", "/home", "/var", "/usr",
                                   "/nix", "/opt", "/srv", "/tmp", "/root"};
    return exact.contains(mp) || mp.startsWith(QLatin1String("/snap/"))
        || mp.startsWith(QLatin1String("/var/lib/snapd")) || mp.startsWith(QLatin1String("/boot/"))
        || mp.startsWith(QLatin1String("/nix/"));
}

Objects parseObjects(const QDBusArgument &arg)
{
    Objects out;
    arg.beginMap();
    while (!arg.atEnd()) {
        QDBusObjectPath path;
        arg.beginMapEntry();
        arg >> path;
        Ifaces ifaces;
        arg.beginMap();
        while (!arg.atEnd()) {
            QString name;
            Props props;
            arg.beginMapEntry();
            arg >> name >> props;
            arg.endMapEntry();
            ifaces.insert(name, props);
        }
        arg.endMap();
        arg.endMapEntry();
        out.insert(path.path(), ifaces);
    }
    arg.endMap();
    return out;
}

} // namespace

Drives::Drives(QObject *parent)
    : QAbstractListModel(parent)
    , m_bus(qEnvironmentVariable("KANSIO_UDISKS_BUS") == QLatin1String("session")
                ? QDBusConnection::sessionBus() : QDBusConnection::systemBus())
{
    m_debounce.setSingleShot(true);
    m_debounce.setInterval(120);
    connect(&m_debounce, &QTimer::timeout, this, &Drives::refresh);
    m_gioDebounce.setSingleShot(true);
    m_gioDebounce.setInterval(150);
    connect(&m_gioDebounce, &QTimer::timeout, this, &Drives::gioCollect);
    gioInit();

    if (m_bus.isConnected()) {
        m_bus.connect(kService, kRoot, QStringLiteral("org.freedesktop.DBus.ObjectManager"),
                      QStringLiteral("InterfacesAdded"), this, SLOT(scheduleRefresh()));
        m_bus.connect(kService, kRoot, QStringLiteral("org.freedesktop.DBus.ObjectManager"),
                      QStringLiteral("InterfacesRemoved"), this, SLOT(scheduleRefresh()));
        // Mount points, cleartext devices etc. change through PropertiesChanged on any object.
        m_bus.connect(kService, QString(), QStringLiteral("org.freedesktop.DBus.Properties"),
                      QStringLiteral("PropertiesChanged"), this, SLOT(scheduleRefresh()));
    }
    refresh();
}

void Drives::scheduleRefresh()
{
    m_debounce.start();
}

QVariant Drives::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_rows.size())
        return {};
    const Row &r = m_rows.at(index.row());
    switch (role) {
    case IdRole: return r.id;
    case NameRole: return r.name;
    case DetailRole: return r.detail;
    case KindRole: return r.kind;
    case MountPointRole: return r.mountPoint;
    case MountedRole: return r.mounted;
    case TotalRole: return r.total;
    case FreeRole: return r.free;
    case CanEjectRole: return r.canEject;
    case LockedRole: return r.locked;
    case BusyRole: return m_busy.contains(r.id);
    case DeviceRole: return r.device;
    }
    return {};
}

QHash<int, QByteArray> Drives::roleNames() const
{
    return {{IdRole, "driveId"}, {NameRole, "name"}, {DetailRole, "detail"}, {KindRole, "kind"},
            {MountPointRole, "mountPoint"}, {MountedRole, "mounted"}, {TotalRole, "total"},
            {FreeRole, "free"}, {CanEjectRole, "canEject"}, {LockedRole, "locked"},
            {BusyRole, "busy"}, {DeviceRole, "device"}};
}

int Drives::indexOf(const QString &id) const
{
    for (int i = 0; i < m_rows.size(); ++i)
        if (m_rows.at(i).id == id)
            return i;
    return -1;
}

QVariantMap Drives::get(const QString &id) const
{
    const int i = indexOf(id);
    if (i < 0)
        return {};
    const Row &r = m_rows.at(i);
    return {{"driveId", r.id}, {"name", r.name}, {"detail", r.detail}, {"kind", r.kind},
            {"mountPoint", r.mountPoint}, {"mounted", r.mounted}, {"canEject", r.canEject},
            {"locked", r.locked}, {"busy", m_busy.contains(r.id)}, {"device", r.device}};
}

QString Drives::mountPointFor(const QString &path) const
{
    QString best;
    for (const Row &r : m_rows)
        if (r.mounted && (path == r.mountPoint || path.startsWith(r.mountPoint + QLatin1Char('/')))
            && r.mountPoint.size() > best.size())
            best = r.mountPoint;
    return best;
}

void Drives::setBusy(const QString &id, bool busy)
{
    if (busy)
        m_busy.insert(id);
    else
        m_busy.remove(id);
    const int i = indexOf(id);
    if (i >= 0)
        emit dataChanged(index(i), index(i), {BusyRole});
}

// ---------------------------------------------------------------- listing

void Drives::refresh()
{
    scheduleGio();
    if (!m_bus.isConnected()) {
        if (m_available) {
            m_available = false;
            emit availableChanged();
        }
        return;
    }
    QDBusMessage msg = QDBusMessage::createMethodCall(kService, kRoot,
        QStringLiteral("org.freedesktop.DBus.ObjectManager"), QStringLiteral("GetManagedObjects"));
    auto *w = new QDBusPendingCallWatcher(m_bus.asyncCall(msg, 10000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusMessage reply = w->reply();
        if (reply.type() == QDBusMessage::ErrorMessage || reply.arguments().isEmpty()) {
            if (m_available) {
                m_available = false;
                emit availableChanged();
            }
            return;
        }
        onObjects(reply.arguments().first());
    });
}

void Drives::onObjects(const QVariant &reply)
{
    const Objects objects = parseObjects(reply.value<QDBusArgument>());
    QList<Row> rows;
    QSet<QString> mergedBacking; // encrypted blocks already shown through their cleartext

    // Pass 1: unlocked encrypted volumes (show the cleartext filesystem under the backing id)
    for (auto it = objects.cbegin(); it != objects.cend(); ++it) {
        const Props bp = it->value(kBlock);
        if (bp.isEmpty())
            continue;
        const QString backing = objPath(bp.value(QStringLiteral("CryptoBackingDevice")));
        if (!backing.isEmpty() && backing != QLatin1String("/"))
            mergedBacking.insert(backing);
    }

    for (auto it = objects.cbegin(); it != objects.cend(); ++it) {
        const QString path = it.key();
        const Ifaces &ifs = it.value();
        if (!ifs.contains(kBlock))
            continue;
        const Props bp = ifs.value(kBlock);
        if (bp.value(QStringLiteral("HintIgnore")).toBool())
            continue;
        const bool hasFs = ifs.contains(kFs);
        const bool isCrypt = ifs.contains(kCrypt);
        if (!hasFs && !isCrypt)
            continue;
        if (bp.value(QStringLiteral("IdType")).toString() == QLatin1String("swap"))
            continue;

        Row r;
        const QString backing = objPath(bp.value(QStringLiteral("CryptoBackingDevice")));
        const bool isCleartext = !backing.isEmpty() && backing != QLatin1String("/");
        if (isCrypt && mergedBacking.contains(path))
            continue; // shown via its cleartext device

        const QStringList mps = hasFs ? byteStrings(ifs.value(kFs).value(QStringLiteral("MountPoints"))) : QStringList();
        bool system = false;
        for (const QString &mp : mps)
            system |= isSystemMount(mp);
        if (system)
            continue;

        // Physical drive info (for cleartext devices, from the encrypted backing block)
        const Props origin = isCleartext ? objects.value(backing).value(kBlock) : bp;
        const QString drivePath = objPath(origin.value(QStringLiteral("Drive")));
        const Props dp = objects.value(drivePath).value(kDrive);

        r.id = isCleartext ? backing : path;
        r.cleartext = isCleartext ? path : (isCrypt ? objPath(ifs.value(kCrypt).value(QStringLiteral("CleartextDevice"))) : QString());
        r.encrypted = isCleartext || isCrypt;
        r.locked = isCrypt && !isCleartext && (r.cleartext.isEmpty() || r.cleartext == QLatin1String("/"));
        r.drive = drivePath;
        r.device = byteString(bp.value(QStringLiteral("PreferredDevice")));
        if (r.device.isEmpty())
            r.device = byteString(bp.value(QStringLiteral("Device")));
        r.mounted = !mps.isEmpty();
        r.mountPoint = mps.value(0);

        const bool loop = r.device.startsWith(QLatin1String("/dev/loop"));
        if (loop && !r.mounted)
            continue;
        const QString bus = dp.value(QStringLiteral("ConnectionBus")).toString();
        const bool removable = dp.value(QStringLiteral("Removable")).toBool()
            || dp.value(QStringLiteral("MediaRemovable")).toBool() || bus == QLatin1String("usb")
            || bus == QLatin1String("sdio");
        const bool optical = dp.value(QStringLiteral("Optical")).toBool();
        const QString label = bp.value(QStringLiteral("IdLabel")).toString();
        const QString originLabel = origin.value(QStringLiteral("IdLabel")).toString();
        // Unlabelled, unmounted internal partitions (recovery, EFI, ...) are noise.
        if (origin.value(QStringLiteral("HintSystem")).toBool() && !removable && !r.mounted
            && label.isEmpty() && originLabel.isEmpty() && !r.locked)
            continue;

        const qint64 size = origin.value(QStringLiteral("Size")).toLongLong();
        QString name = bp.value(QStringLiteral("HintName")).toString();
        if (name.isEmpty()) name = label;
        if (name.isEmpty()) name = originLabel;
        if (name.isEmpty() && removable)
            name = (dp.value(QStringLiteral("Vendor")).toString() + QLatin1Char(' ')
                    + dp.value(QStringLiteral("Model")).toString()).simplified();
        if (name.isEmpty())
            name = sizeText(size) + QStringLiteral(" Volume");
        r.name = name;

        QStringList detail;
        if (size > 0) detail << sizeText(size);
        if (bus == QLatin1String("usb")) detail << QStringLiteral("USB");
        else if (bus == QLatin1String("sdio")) detail << QStringLiteral("SD card");
        else if (optical) detail << QStringLiteral("Disc");
        if (r.encrypted) detail << QStringLiteral("Encrypted");
        r.detail = detail.join(QStringLiteral(" · "));

        r.kind = r.locked ? QStringLiteral("encrypted") : optical ? QStringLiteral("optical")
               : removable ? QStringLiteral("usb") : QStringLiteral("drive");
        r.canEject = !drivePath.isEmpty() && drivePath != QLatin1String("/")
            && (dp.value(QStringLiteral("Ejectable")).toBool()
                || (removable && dp.value(QStringLiteral("CanPowerOff")).toBool()));

        if (r.mounted) {
            const QStorageInfo si(r.mountPoint);
            if (si.isValid() && si.isReady()) {
                r.total = si.bytesTotal();
                r.free = si.bytesAvailable();
            }
        }
        rows << r;
    }

    std::sort(rows.begin(), rows.end(), [](const Row &a, const Row &b) {
        // Removable media first, then by name
        const bool ar = a.kind == QLatin1String("usb") || a.kind == QLatin1String("optical");
        const bool br = b.kind == QLatin1String("usb") || b.kind == QLatin1String("optical");
        if (ar != br)
            return ar;
        return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
    });

    bool sameIds = rows.size() == m_rows.size();
    for (int i = 0; sameIds && i < rows.size(); ++i)
        sameIds = rows[i].id == m_rows[i].id;
    m_udisksRows = rows;
    publish();
    if (!m_available) {
        m_available = true;
        emit availableChanged();
    }
}

void Drives::publish()
{
    QList<Row> rows = m_udisksRows;
    rows << m_gioRows; // phones and shares after the drives
    QHash<QString, QString> names;
    for (const Row &r : std::as_const(m_gioRows))
        if (r.mounted && !r.mountPoint.isEmpty())
            names.insert(r.mountPoint, r.name);
    FsHelper::setVolumeNames(names);
    bool sameIds = rows.size() == m_rows.size();
    for (int i = 0; sameIds && i < rows.size(); ++i)
        sameIds = rows[i].id == m_rows[i].id;
    if (sameIds) {
        m_rows = rows;
        if (!m_rows.isEmpty())
            emit dataChanged(index(0), index(m_rows.size() - 1));
    } else {
        beginResetModel();
        m_rows = rows;
        endResetModel();
        emit countChanged();
    }
}

// ---------------------------------------------------------------- actions

QString Drives::friendlyError(const QString &name, const QString &msg)
{
    if (name.endsWith(QLatin1String(".DeviceBusy")) || msg.contains(QLatin1String("target is busy")))
        return QStringLiteral("It's in use. Close anything using files on it and try again.");
    if (name.endsWith(QLatin1String(".NotAuthorizedDismissed")))
        return QStringLiteral("Cancelled");
    if (name.contains(QLatin1String("NotAuthorized")))
        return QStringLiteral("Not allowed. Is a polkit agent (e.g. hyprpolkitagent) running?");
    if (name.endsWith(QLatin1String(".NoReply")) || name.endsWith(QLatin1String(".Timeout")))
        return QStringLiteral("The drive didn't respond");
    return msg.isEmpty() ? name : msg;
}

void Drives::callAsync(const QString &path, const QString &iface, const QString &method,
                       const QVariantList &args, std::function<void(const QVariantList &)> ok,
                       std::function<void(const QString &, const QString &)> fail)
{
    QDBusMessage msg = QDBusMessage::createMethodCall(kService, path, iface, method);
    msg.setArguments(args);
    msg.setInteractiveAuthorizationAllowed(true); // let polkit ask for a password if needed
    // Long timeout: the user may be typing a polkit password.
    auto *w = new QDBusPendingCallWatcher(m_bus.asyncCall(msg, 120000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [ok, fail](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusMessage reply = w->reply();
        if (reply.type() == QDBusMessage::ErrorMessage)
            fail(reply.errorName(), reply.errorMessage());
        else
            ok(reply.arguments());
    });
}

void Drives::mount(const QString &id)
{
    if (id.startsWith(QLatin1String("gio:"))) {
        gioMount(id);
        return;
    }
    const int i = indexOf(id);
    if (i < 0)
        return;
    const Row r = m_rows.at(i);
    if (r.locked) {
        emit passwordNeeded(id, r.name, false);
        return;
    }
    if (r.mounted) {
        emit mounted(id, r.mountPoint);
        return;
    }
    const QString target = r.encrypted ? r.cleartext : r.id;
    setBusy(id, true);
    callAsync(target, kFs, QStringLiteral("Mount"), {QVariant::fromValue(QVariantMap())},
        [this, id](const QVariantList &out) {
            setBusy(id, false);
            refresh();
            emit mounted(id, out.value(0).toString());
        },
        [this, id, r](const QString &name, const QString &msg) {
            setBusy(id, false);
            if (name.endsWith(QLatin1String(".AlreadyMounted"))) {
                refresh();
                return;
            }
            emit message(QStringLiteral("Couldn't mount “%1”: %2").arg(r.name, friendlyError(name, msg)), true);
        });
}

void Drives::unmount(const QString &id)
{
    if (id.startsWith(QLatin1String("gio:"))) {
        gioUnmount(id, false);
        return;
    }
    const int i = indexOf(id);
    if (i < 0 || !m_rows.at(i).mounted)
        return;
    const Row r = m_rows.at(i);
    const QString target = r.encrypted ? r.cleartext : r.id;
    setBusy(id, true);
    callAsync(target, kFs, QStringLiteral("Unmount"), {QVariant::fromValue(QVariantMap())},
        [this, id, r](const QVariantList &) {
            setBusy(id, false);
            refresh();
            emit unmounted(id, r.mountPoint);
        },
        [this, id, r](const QString &name, const QString &msg) {
            setBusy(id, false);
            emit message(QStringLiteral("Couldn't unmount “%1”: %2").arg(r.name, friendlyError(name, msg)), true);
        });
}

void Drives::unlock(const QString &id, const QString &passphrase)
{
    const int i = indexOf(id);
    if (i < 0)
        return;
    const Row r = m_rows.at(i);
    setBusy(id, true);
    callAsync(r.id, kCrypt, QStringLiteral("Unlock"), {passphrase, QVariant::fromValue(QVariantMap())},
        [this, id, r](const QVariantList &out) {
            const QString clear = out.value(0).value<QDBusObjectPath>().path();
            // Mount the unlocked filesystem straight away.
            callAsync(clear, kFs, QStringLiteral("Mount"), {QVariant::fromValue(QVariantMap())},
                [this, id](const QVariantList &o) {
                    setBusy(id, false);
                    refresh();
                    emit mounted(id, o.value(0).toString());
                },
                [this, id, r](const QString &name, const QString &msg) {
                    setBusy(id, false);
                    refresh();
                    emit message(QStringLiteral("Unlocked “%1” but couldn't mount it: %2")
                                     .arg(r.name, friendlyError(name, msg)), true);
                });
        },
        [this, id, r](const QString &name, const QString &msg) {
            setBusy(id, false);
            const QString lower = msg.toLower();
            if (lower.contains(QLatin1String("passphrase")) || lower.contains(QLatin1String("no key"))
                || lower.contains(QLatin1String("wrong")) || lower.contains(QLatin1String("incorrect")))
                emit passwordNeeded(id, r.name, true);
            else
                emit message(QStringLiteral("Couldn't unlock “%1”: %2").arg(r.name, friendlyError(name, msg)), true);
        });
}

void Drives::eject(const QString &id)
{
    if (id.startsWith(QLatin1String("gio:"))) {
        gioUnmount(id, true);
        return;
    }
    const int i = indexOf(id);
    if (i < 0)
        return;
    const Row r = m_rows.at(i);
    if (r.drive.isEmpty() || r.drive == QLatin1String("/")) {
        unmount(id);
        return;
    }

    // Everything on the same physical drive: unmount, then lock encrypted ones.
    struct Step { QString path, iface, method; QVariantList args; };
    auto steps = std::make_shared<QList<Step>>();
    for (const Row &o : std::as_const(m_rows)) {
        if (o.drive != r.drive)
            continue;
        if (o.mounted)
            steps->append({o.encrypted ? o.cleartext : o.id, kFs, QStringLiteral("Unmount"),
                           {QVariant::fromValue(QVariantMap())}});
        if (o.encrypted && !o.locked)
            steps->append({o.id, kCrypt, QStringLiteral("Lock"), {QVariant::fromValue(QVariantMap())}});
    }
    setBusy(id, true);
    const QString name = r.name, drive = r.drive;
    auto run = std::make_shared<std::function<void()>>();
    *run = [this, steps, run, id, name, drive]() {
        if (steps->isEmpty()) {
            powerOff(drive, name);
            setBusy(id, false);
            return;
        }
        const Step s = steps->takeFirst();
        callAsync(s.path, s.iface, s.method, s.args,
            [run](const QVariantList &) { (*run)(); },
            [this, id, name](const QString &n, const QString &m) {
                setBusy(id, false);
                refresh();
                emit message(QStringLiteral("Couldn't eject “%1”: %2").arg(name, friendlyError(n, m)), true);
            });
    };
    (*run)();
}

void Drives::powerOff(const QString &driveId, const QString &name)
{
    // Prefer PowerOff (USB sticks, external disks: "safe to remove"); Eject for discs.
    QDBusMessage get = QDBusMessage::createMethodCall(kService, driveId,
        QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"));
    get.setArguments({kDrive, QStringLiteral("CanPowerOff")});
    const QDBusMessage reply = m_bus.call(get, QDBus::Block, 3000);
    const bool canPowerOff = reply.type() == QDBusMessage::ReplyMessage
        && reply.arguments().value(0).value<QDBusVariant>().variant().toBool();
    callAsync(driveId, kDrive, canPowerOff ? QStringLiteral("PowerOff") : QStringLiteral("Eject"),
              {QVariant::fromValue(QVariantMap())},
        [this, driveId, name](const QVariantList &) {
            refresh();
            emit ejected(driveId, name);
            emit message(QStringLiteral("“%1” can be safely removed").arg(name), false);
        },
        [this, name](const QString &n, const QString &m) {
            refresh();
            // Unmounted fine but the drive refused to power off: still safe to unplug.
            emit message(QStringLiteral("“%1” is unmounted and safe to remove (%2)").arg(name, friendlyError(n, m)), false);
        });
}

// ---------------------------------------------------------------- recent servers

namespace {
const char *recentKey = "network/recentServers";

// "sftp://me:secret@host/" -> "sftp://me@host/": a password never goes to disk here.
QString withoutPassword(const QString &uri)
{
    QUrl u(uri);
    if (!u.isValid())
        return uri;
    u.setPassword(QString());
    return u.toString();
}
}

QVariantList Drives::recentServers() const
{
    QVariantList out;
    for (const QString &uri : QSettings().value(QLatin1String(recentKey)).toStringList()) {
        const QUrl u(uri);
        QString label = u.host();
        if (u.port() > 0)
            label += QLatin1Char(':') + QString::number(u.port());
        if (!u.userName().isEmpty())
            label = u.userName() + QLatin1Char('@') + label;
        const QString path = u.path();
        if (path.size() > 1)
            label += path.endsWith(QLatin1Char('/')) ? path.chopped(1) : path;
        out << QVariantMap{ {"uri", uri}, {"label", label}, {"scheme", u.scheme()} };
    }
    return out;
}

void Drives::rememberServer(const QString &uri)
{
    const QString clean = withoutPassword(uri);
    QSettings st;
    QStringList list = st.value(QLatin1String(recentKey)).toStringList();
    list.removeAll(clean);
    list.prepend(clean);
    while (list.size() > 10)
        list.removeLast();
    st.setValue(QLatin1String(recentKey), list);
    emit recentServersChanged();
}

void Drives::forgetServer(const QString &uri)
{
    QSettings st;
    QStringList list = st.value(QLatin1String(recentKey)).toStringList();
    list.removeAll(uri);
    st.setValue(QLatin1String(recentKey), list);
    emit recentServersChanged();
}
