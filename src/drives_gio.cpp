// Phones, cameras and network shares through GVfs (GIO), alongside the UDisks2 drives.
//
// GVfs runs volume monitors for MTP (Android), AFC (iPhone/iPad) and gPhoto2 (cameras) and
// mounts them on request; gvfsd-fuse makes every GVfs mount a normal folder under
// /run/user/UID/gvfs/, which is what Kansio browses. Block devices are left to UDisks2.
//
// GLib's main loop is Qt's event loop on Linux (the glib event dispatcher), so GIO signals
// and async callbacks arrive on the GUI thread.

#include "drives.h"

#include <QUrl>

#ifdef KANSIO_HAVE_GIO

// GIO's headers use `signals` as a struct member name; Qt defines it as a keyword.
#pragma push_macro("signals")
#undef signals
#include <algorithm>
#include <gio/gio.h>
#pragma pop_macro("signals")

#include <QPointer>

namespace {

QString str(char *s)
{
    // Takes ownership of a g_malloc'd string.
    const QString out = s ? QString::fromUtf8(s) : QString();
    g_free(s);
    return out;
}

QString iconNames(GIcon *icon)
{
    if (!icon)
        return {};
    QString names;
    if (G_IS_THEMED_ICON(icon)) {
        const gchar *const *n = g_themed_icon_get_names(G_THEMED_ICON(icon));
        for (; n && *n; ++n)
            names += QString::fromUtf8(*n) + QLatin1Char(' ');
    }
    g_object_unref(icon);
    return names;
}

// "phone" / "camera" / "network", from the URI scheme and the icon GVfs picked.
QString kindFor(const QString &uri, const QString &icons)
{
    if (uri.startsWith(QLatin1String("afc:")) || icons.contains(QLatin1String("apple")))
        return QStringLiteral("iphone");
    if (uri.startsWith(QLatin1String("mtp:")) || icons.contains(QLatin1String("phone")))
        return QStringLiteral("phone");
    if (uri.startsWith(QLatin1String("gphoto2:")) || icons.contains(QLatin1String("camera")))
        return QStringLiteral("camera");
    if (icons.contains(QLatin1String("media-player")) || icons.contains(QLatin1String("multimedia")))
        return QStringLiteral("phone");
    return QStringLiteral("network");
}

QString detailFor(const QString &kind, const QString &uri)
{
    if (kind == QLatin1String("iphone")) return QStringLiteral("iPhone / iPad");
    if (kind == QLatin1String("phone")) return QStringLiteral("Phone");
    if (kind == QLatin1String("camera")) return QStringLiteral("Camera");
    const QString scheme = uri.section(QLatin1Char(':'), 0, 0).toUpper();
    return scheme.isEmpty() ? QStringLiteral("Network") : scheme + QStringLiteral(" share");
}

QString mountUri(GMount *m)
{
    GFile *root = g_mount_get_root(m);
    const QString uri = str(g_file_get_uri(root));
    g_object_unref(root);
    return uri;
}

QString mountPath(GMount *m)
{
    GFile *root = g_mount_get_root(m);
    const QString path = str(g_file_get_path(root)); // the FUSE folder, if gvfsd-fuse runs
    g_object_unref(root);
    return path;
}

// The volume or mount behind a "gio:" id, looked up fresh each time (no stale pointers).
struct Found {
    GVolume *volume = nullptr;
    GMount *mount = nullptr;
    ~Found()
    {
        if (volume) g_object_unref(volume);
        if (mount) g_object_unref(mount);
    }
};

QString volumeKey(GVolume *v)
{
    GFile *act = g_volume_get_activation_root(v);
    QString key;
    if (act) {
        key = str(g_file_get_uri(act));
        g_object_unref(act);
    }
    if (key.isEmpty()) key = str(g_volume_get_identifier(v, G_VOLUME_IDENTIFIER_KIND_UUID));
    if (key.isEmpty()) key = str(g_volume_get_name(v));
    return QStringLiteral("gio:") + key;
}

void find(GVolumeMonitor *mon, const QString &id, Found &f)
{
    GList *vols = g_volume_monitor_get_volumes(mon);
    for (GList *l = vols; l; l = l->next) {
        GVolume *v = G_VOLUME(l->data);
        if (!f.volume && volumeKey(v) == id) {
            f.volume = G_VOLUME(g_object_ref(v));
            f.mount = g_volume_get_mount(v);
        }
    }
    g_list_free_full(vols, g_object_unref);
    if (f.volume)
        return;
    GList *mounts = g_volume_monitor_get_mounts(mon);
    for (GList *l = mounts; l; l = l->next) {
        GMount *m = G_MOUNT(l->data);
        if (!f.mount && QStringLiteral("gio:") + mountUri(m) == id)
            f.mount = G_MOUNT(g_object_ref(m));
    }
    g_list_free_full(mounts, g_object_unref);
}

QString friendly(const QString &kind, GError *err)
{
    QString msg = err ? QString::fromUtf8(err->message) : QString();
    if (kind == QLatin1String("iphone") && (msg.contains(QLatin1String("lockdown"), Qt::CaseInsensitive)
                                            || msg.contains(QLatin1String("pair"), Qt::CaseInsensitive)
                                            || msg.contains(QLatin1String("trust"), Qt::CaseInsensitive)))
        return QStringLiteral("unlock the iPhone and tap “Trust”, then try again");
    if (kind == QLatin1String("phone") && msg.contains(QLatin1String("Unable to open MTP device"), Qt::CaseInsensitive))
        return QStringLiteral("unlock the phone and choose “File transfer” in its USB notification, then try again");
    if (err && g_error_matches(err, G_IO_ERROR, G_IO_ERROR_BUSY))
        return QStringLiteral("something is still using it (close files opened from it)");
    return msg;
}

struct Pending {
    QPointer<Drives> self;
    QString id, name, kind, oldPath;
    bool eject = false;
};

void onSignal(GVolumeMonitor *, gpointer, gpointer self)
{
    // volume/mount added, removed or changed: re-list shortly.
    QMetaObject::invokeMethod(static_cast<QObject *>(self), "scheduleGioRefresh", Qt::QueuedConnection);
}

} // namespace

void Drives::gioInit()
{
    if (qEnvironmentVariableIsSet("KANSIO_NO_GVFS"))
        return;
    GVolumeMonitor *mon = g_volume_monitor_get();
    m_gioMonitor = mon;
    for (const char *sig : { "volume-added", "volume-removed", "volume-changed",
                             "mount-added", "mount-removed", "mount-changed" })
        g_signal_connect(mon, sig, G_CALLBACK(onSignal), this);
    connect(this, &QObject::destroyed, this, [mon]() { g_object_unref(mon); });
    gioCollect();
}

void Drives::scheduleGio()
{
    if (m_gioMonitor)
        m_gioDebounce.start();
}

void Drives::gioCollect()
{
    auto *mon = static_cast<GVolumeMonitor *>(m_gioMonitor);
    if (!mon)
        return;
    QList<Row> rows;
    QSet<QString> seen;

    GList *vols = g_volume_monitor_get_volumes(mon);
    for (GList *l = vols; l; l = l->next) {
        GVolume *v = G_VOLUME(l->data);
        // Block devices (USB sticks, partitions: /dev/sdb1, /dev/nvme…) are UDisks2's.
        // Phones and cameras also have a "unix device", but it's the USB port
        // (/dev/bus/usb/…), so those stay.
        const QString dev = str(g_volume_get_identifier(v, G_VOLUME_IDENTIFIER_KIND_UNIX_DEVICE));
        if (qEnvironmentVariableIsSet("KANSIO_DEBUG_GVFS"))
            qInfo("gvfs volume: %s (device %s)", qPrintable(volumeKey(v)), qPrintable(dev));
        if (!dev.isEmpty() && !dev.startsWith(QLatin1String("/dev/bus/usb/")))
            continue;
        Row r;
        r.gio = true;
        r.id = volumeKey(v);
        r.name = str(g_volume_get_name(v));
        GFile *act = g_volume_get_activation_root(v);
        const QString uri = act ? str(g_file_get_uri(act)) : QString();
        if (act) g_object_unref(act);
        r.kind = kindFor(uri, iconNames(g_volume_get_icon(v)));
        r.detail = detailFor(r.kind, uri);
        r.canEject = g_volume_can_eject(v);
        if (GMount *m = g_volume_get_mount(v)) {
            r.mounted = true;
            r.mountPoint = mountPath(m);
            r.canEject = r.canEject || g_mount_can_unmount(m);
            seen.insert(mountUri(m));
            g_object_unref(m);
        } else {
            r.canEject = false;
        }
        if (!seen.contains(r.id)) {
            seen.insert(r.id);
            rows << r;
        }
    }
    g_list_free_full(vols, g_object_unref);

    // Mounts without a volume: network shares (smb, sftp, …) and phones mounted directly.
    GList *mounts = g_volume_monitor_get_mounts(mon);
    for (GList *l = mounts; l; l = l->next) {
        GMount *m = G_MOUNT(l->data);
        if (qEnvironmentVariableIsSet("KANSIO_DEBUG_GVFS"))
            qInfo("gvfs mount: %s", qPrintable(mountUri(m)));
        if (g_mount_is_shadowed(m))
            continue;
        GVolume *v = g_mount_get_volume(m);
        if (v) {
            g_object_unref(v);
            continue;
        }
        const QString uri = mountUri(m);
        if (uri.startsWith(QLatin1String("file:")) || seen.contains(uri))
            continue;
        Row r;
        r.gio = true;
        r.id = QStringLiteral("gio:") + uri;
        r.name = str(g_mount_get_name(m));
        r.kind = kindFor(uri, iconNames(g_mount_get_icon(m)));
        r.detail = detailFor(r.kind, uri);
        r.mounted = true;
        r.mountPoint = mountPath(m);
        r.canEject = g_mount_can_unmount(m);
        seen.insert(uri);
        rows << r;
    }
    g_list_free_full(mounts, g_object_unref);

    std::sort(rows.begin(), rows.end(), [](const Row &a, const Row &b) {
        const bool an = a.kind == QLatin1String("network"), bn = b.kind == QLatin1String("network");
        if (an != bn) return bn; // devices before shares
        return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
    });
    if (qEnvironmentVariableIsSet("KANSIO_DEBUG_GVFS"))
        for (const Row &r : rows)
            qInfo("gvfs: %s [%s] mounted=%d at %s", qPrintable(r.id), qPrintable(r.kind), r.mounted, qPrintable(r.mountPoint));
    m_gioRows = rows;
    publish();
}

void Drives::gioMount(const QString &id)
{
    auto *mon = static_cast<GVolumeMonitor *>(m_gioMonitor);
    const int i = indexOf(id);
    if (!mon || i < 0)
        return;
    const Row r = m_rows.at(i);
    if (r.mounted) {
        if (r.mountPoint.isEmpty())
            emit message(QStringLiteral("“%1” is connected, but GVfs's folder view (gvfsd-fuse) isn't running, "
                                        "so it can't be browsed here").arg(r.name), true);
        else
            emit mounted(id, r.mountPoint);
        return;
    }
    Found f;
    find(mon, id, f);
    if (!f.volume)
        return;
    setBusy(id, true);
    auto *p = new Pending{ this, id, r.name, r.kind, {}, false };
    GMountOperation *op = g_mount_operation_new();
    g_volume_mount(f.volume, G_MOUNT_MOUNT_NONE, op, nullptr,
        [](GObject *src, GAsyncResult *res, gpointer data) {
            auto *p = static_cast<Pending *>(data);
            GError *err = nullptr;
            const bool ok = g_volume_mount_finish(G_VOLUME(src), res, &err);
            if (p->self) {
                Drives *d = p->self;
                d->setBusy(p->id, false);
                if (!ok) {
                    if (!g_error_matches(err, G_IO_ERROR, G_IO_ERROR_FAILED_HANDLED))
                        emit d->message(QStringLiteral("Couldn't open “%1”: %2").arg(p->name, friendly(p->kind, err)), true);
                } else {
                    d->gioCollect();
                    QString path;
                    if (GMount *m = g_volume_get_mount(G_VOLUME(src))) {
                        path = mountPath(m);
                        g_object_unref(m);
                    }
                    if (path.isEmpty())
                        emit d->message(QStringLiteral("“%1” is connected, but GVfs's folder view (gvfsd-fuse) isn't "
                                                       "running, so it can't be browsed here").arg(p->name), true);
                    else
                        emit d->mounted(p->id, path);
                }
            }
            if (err) g_error_free(err);
            delete p;
        }, p);
    g_object_unref(op);
}

void Drives::gioUnmount(const QString &id, bool eject)
{
    auto *mon = static_cast<GVolumeMonitor *>(m_gioMonitor);
    const int i = indexOf(id);
    if (!mon || i < 0)
        return;
    const Row r = m_rows.at(i);
    Found f;
    find(mon, id, f);
    if (!f.mount && !f.volume)
        return;
    setBusy(id, true);
    auto *p = new Pending{ this, id, r.name, r.kind, r.mountPoint, eject };
    GMountOperation *op = g_mount_operation_new();
    auto done = [](GObject *src, GAsyncResult *res, gpointer data) {
        auto *p = static_cast<Pending *>(data);
        GError *err = nullptr;
        bool ok;
        if (G_IS_VOLUME(src))
            ok = g_volume_eject_with_operation_finish(G_VOLUME(src), res, &err);
        else if (p->eject && g_mount_can_eject(G_MOUNT(src)))
            ok = g_mount_eject_with_operation_finish(G_MOUNT(src), res, &err);
        else
            ok = g_mount_unmount_with_operation_finish(G_MOUNT(src), res, &err);
        if (p->self) {
            Drives *d = p->self;
            d->setBusy(p->id, false);
            d->gioCollect();
            if (!ok) {
                if (!g_error_matches(err, G_IO_ERROR, G_IO_ERROR_FAILED_HANDLED))
                    emit d->message(QStringLiteral("Couldn't disconnect “%1”: %2").arg(p->name, friendly(p->kind, err)), true);
            } else {
                emit d->unmounted(p->id, p->oldPath);
                if (p->eject)
                    emit d->ejected(p->id, p->name);
            }
        }
        if (err) g_error_free(err);
        delete p;
    };
    if (eject && f.volume && g_volume_can_eject(f.volume))
        g_volume_eject_with_operation(f.volume, G_MOUNT_UNMOUNT_NONE, op, nullptr, done, p);
    else if (f.mount && eject && g_mount_can_eject(f.mount))
        g_mount_eject_with_operation(f.mount, G_MOUNT_UNMOUNT_NONE, op, nullptr, done, p);
    else if (f.mount)
        g_mount_unmount_with_operation(f.mount, G_MOUNT_UNMOUNT_NONE, op, nullptr, done, p);
    else {
        setBusy(id, false);
        delete p;
    }
    g_object_unref(op);
}

// ---------------------------------------------------------------- connect to server

namespace {

// Signal handlers on the GMountOperation: GVfs asks through these while mounting.
// Each stops the signal there: GIO's own handler runs after it otherwise, and answers
// "not handled" at once, which ends the connection before the login is typed.
void onAskPassword(GMountOperation *op, gchar *message, gchar *user, gchar *domain, GAskPasswordFlags flags, gpointer self)
{
    g_signal_stop_emission_by_name(op, "ask-password");
    static_cast<Drives *>(self)->serverAsk(op, QString::fromUtf8(message ? message : ""),
                                           QString::fromUtf8(user ? user : ""), QString::fromUtf8(domain ? domain : ""),
                                           int(flags));
}

void onAskQuestion(GMountOperation *op, gchar *message, GStrv choices, gpointer self)
{
    g_signal_stop_emission_by_name(op, "ask-question");
    QStringList list;
    for (GStrv c = choices; c && *c; ++c)
        list << QString::fromUtf8(*c);
    static_cast<Drives *>(self)->serverQuestion(op, QString::fromUtf8(message ? message : ""), list);
}

void onAborted(GMountOperation *op, gpointer self)
{
    static_cast<Drives *>(self)->serverAborted(op);
}

// What to install when GVfs (or its backend for this kind of server) is missing.
QString missingBackend(const QString &scheme)
{
    if (scheme == QLatin1String("smb"))
        return QStringLiteral("Windows shares need GVfs's SMB support (the gvfs-smb package)");
    if (scheme == QLatin1String("nfs"))
        return QStringLiteral("NFS shares need GVfs's NFS support (the gvfs-nfs package)");
    if (scheme == QLatin1String("afp"))
        return QStringLiteral("Apple shares need GVfs's AFP support (the gvfs-afp package)");
    return QStringLiteral("Connecting to servers needs GVfs (the gvfs package)");
}

QString friendlyServerError(const QString &scheme, GError *err)
{
    if (!err)
        return QStringLiteral("Couldn't connect");
    if (g_error_matches(err, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED))
        return missingBackend(scheme);
    if (g_error_matches(err, G_IO_ERROR, G_IO_ERROR_HOST_NOT_FOUND))
        return QStringLiteral("No server by that name was found");
    if (g_error_matches(err, G_IO_ERROR, G_IO_ERROR_CONNECTION_REFUSED))
        return QStringLiteral("The server refused the connection (is it running, and is the port right?)");
    if (g_error_matches(err, G_IO_ERROR, G_IO_ERROR_TIMED_OUT))
        return QStringLiteral("The server didn't answer in time");
    if (g_error_matches(err, G_IO_ERROR, G_IO_ERROR_PERMISSION_DENIED))
        return QStringLiteral("The server didn't accept that login");
    if (g_error_matches(err, G_IO_ERROR, G_IO_ERROR_NOT_FOUND))
        return QStringLiteral("That share or folder isn't on the server");
    QString msg = QString::fromUtf8(err->message);
    if (msg.startsWith(QLatin1String("Error mounting location: ")))
        msg = msg.mid(25);
    return msg;
}

struct ConnectCall {
    QPointer<Drives> self;
    QString uri;
    GFile *file = nullptr;
    void *op = nullptr;
};

} // namespace

bool Drives::canConnect() const
{
    return true;
}

void Drives::connectToServer(const QString &rawUri)
{
    QString uri = rawUri.trimmed();
    if (uri.isEmpty())
        return;
    if (!m_connectUri.isEmpty())
        cancelConnect();
    GFile *file = g_file_new_for_uri(uri.toUtf8().constData());
    const QString scheme = uri.section(QLatin1Char(':'), 0, 0).toLower();

    // Already connected: open it.
    if (GMount *m = g_file_find_enclosing_mount(file, nullptr, nullptr)) {
        g_object_unref(m);
        const QString path = str(g_file_get_path(file));
        g_object_unref(file);
        if (path.isEmpty()) {
            emit serverFailed(uri, QStringLiteral("Connected, but GVfs's folder view (gvfsd-fuse) isn't running, so it can't be browsed here"));
        } else {
            rememberServer(uri);
            emit serverConnected(uri, path);
        }
        return;
    }

    GMountOperation *op = g_mount_operation_new();
    g_signal_connect(op, "ask-password", G_CALLBACK(onAskPassword), this);
    g_signal_connect(op, "ask-question", G_CALLBACK(onAskQuestion), this);
    g_signal_connect(op, "aborted", G_CALLBACK(onAborted), this);
    GCancellable *cancel = g_cancellable_new();
    m_connectUri = uri;
    m_connectOp = op;
    m_connectCancel = cancel;
    m_asks = 0;
    emit connectingChanged();

    auto *call = new ConnectCall{ this, uri, file, op };
    g_file_mount_enclosing_volume(file, G_MOUNT_MOUNT_NONE, op, cancel,
        [](GObject *src, GAsyncResult *res, gpointer data) {
            auto *call = static_cast<ConnectCall *>(data);
            GError *err = nullptr;
            bool ok = g_file_mount_enclosing_volume_finish(G_FILE(src), res, &err);
            const bool already = err && g_error_matches(err, G_IO_ERROR, G_IO_ERROR_ALREADY_MOUNTED);
            const bool cancelled = err && (g_error_matches(err, G_IO_ERROR, G_IO_ERROR_FAILED_HANDLED)
                                           || g_error_matches(err, G_IO_ERROR, G_IO_ERROR_CANCELLED));
            ok = ok || already;
            QString path, error;
            if (ok) {
                path = str(g_file_get_path(call->file));
                // No folder asked for: the server's own starting point (your home folder
                // over SSH) rather than its root.
                const QString asked = QUrl(call->uri).path();
                if (asked.isEmpty() || asked == QLatin1String("/")) {
                    if (GMount *m = g_file_find_enclosing_mount(call->file, nullptr, nullptr)) {
                        GFile *def = g_mount_get_default_location(m);
                        const QString home = def ? str(g_file_get_path(def)) : QString();
                        if (!home.isEmpty())
                            path = home;
                        if (def)
                            g_object_unref(def);
                        g_object_unref(m);
                    }
                }
            }
            else if (!cancelled)
                error = friendlyServerError(call->uri.section(QLatin1Char(':'), 0, 0).toLower(), err);
            if (call->self && call->self->m_connectOp == call->op)
                call->self->serverFinished(ok, cancelled, error, path);
            if (err)
                g_error_free(err);
            g_signal_handlers_disconnect_by_data(call->op, call->self.data());
            g_object_unref(call->file);
            g_object_unref(call->op);
            delete call;
        }, call);
}

void Drives::serverFinished(bool ok, bool cancelled, const QString &error, const QString &path)
{
    const QString uri = m_connectUri;
    if (m_connectCancel)
        g_object_unref(static_cast<GCancellable *>(m_connectCancel));
    m_connectCancel = nullptr;
    m_connectOp = nullptr;
    m_connectUri.clear();
    emit connectingChanged();
    emit promptsClosed();
    if (cancelled)
        return;
    if (!ok) {
        emit serverFailed(uri, error);
        return;
    }
    gioCollect();
    if (path.isEmpty()) {
        emit serverFailed(uri, QStringLiteral("Connected, but GVfs's folder view (gvfsd-fuse) isn't running, so it can't be browsed here"));
        return;
    }
    rememberServer(uri);
    emit serverConnected(uri, path);
}

void Drives::cancelConnect()
{
    if (m_connectOp)
        g_mount_operation_reply(static_cast<GMountOperation *>(m_connectOp), G_MOUNT_OPERATION_ABORTED);
    if (m_connectCancel)
        g_cancellable_cancel(static_cast<GCancellable *>(m_connectCancel));
}

void Drives::serverAsk(void *op, const QString &message, const QString &user, const QString &domain, int flags)
{
    if (op != m_connectOp)
        return;
    const int request = ++m_request;
    const auto f = GAskPasswordFlags(flags);
    emit loginNeeded(request, m_connectUri, message, user, domain,
                     f & G_ASK_PASSWORD_NEED_USERNAME, f & G_ASK_PASSWORD_NEED_DOMAIN,
                     f & G_ASK_PASSWORD_NEED_PASSWORD, f & G_ASK_PASSWORD_ANONYMOUS_SUPPORTED,
                     f & G_ASK_PASSWORD_SAVING_SUPPORTED, m_asks++ > 0);
}

void Drives::answerLogin(int request, const QString &user, const QString &domain, const QString &password,
                         bool anonymous, int remember)
{
    auto *op = static_cast<GMountOperation *>(m_connectOp);
    if (!op || request != m_request)
        return;
    if (anonymous) {
        g_mount_operation_set_anonymous(op, TRUE);
    } else {
        g_mount_operation_set_anonymous(op, FALSE);
        g_mount_operation_set_username(op, user.toUtf8().constData());
        g_mount_operation_set_domain(op, domain.toUtf8().constData());
        g_mount_operation_set_password(op, password.toUtf8().constData());
    }
    g_mount_operation_set_password_save(op, remember == 2 ? G_PASSWORD_SAVE_PERMANENTLY
                                          : remember == 1 ? G_PASSWORD_SAVE_FOR_SESSION
                                                          : G_PASSWORD_SAVE_NEVER);
    g_mount_operation_reply(op, G_MOUNT_OPERATION_HANDLED);
}

void Drives::serverQuestion(void *op, const QString &message, const QStringList &choices)
{
    if (op != m_connectOp)
        return;
    emit questionAsked(++m_request, message, choices);
}

void Drives::answerQuestion(int request, int choice)
{
    auto *op = static_cast<GMountOperation *>(m_connectOp);
    if (!op || request != m_request)
        return;
    if (choice < 0) {
        g_mount_operation_reply(op, G_MOUNT_OPERATION_ABORTED);
        return;
    }
    g_mount_operation_set_choice(op, choice);
    g_mount_operation_reply(op, G_MOUNT_OPERATION_HANDLED);
}

void Drives::serverAborted(void *op)
{
    if (op == m_connectOp)
        emit promptsClosed();
}

#else // no GIO: only UDisks2 drives

bool Drives::canConnect() const { return false; }
void Drives::connectToServer(const QString &uri)
{
    emit serverFailed(uri, QStringLiteral("This build of Kansio has no GIO support, so it can't connect to servers"));
}
void Drives::cancelConnect() {}
void Drives::answerLogin(int, const QString &, const QString &, const QString &, bool, int) {}
void Drives::answerQuestion(int, int) {}
void Drives::serverAsk(void *, const QString &, const QString &, const QString &, int) {}
void Drives::serverQuestion(void *, const QString &, const QStringList &) {}
void Drives::serverAborted(void *) {}
void Drives::serverFinished(bool, bool, const QString &, const QString &) {}

void Drives::gioInit() {}
void Drives::gioCollect() {}
void Drives::gioMount(const QString &) {}
void Drives::gioUnmount(const QString &, bool) {}
void Drives::scheduleGio() {}

#endif
