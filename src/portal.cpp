#include "portal.h"

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMetaType>
#include <QDBusVariant>
#include <QDBusError>
#include <QDir>
#include <QFileInfo>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickWindow>
#include <QSettings>
#include <QUrl>

// ---------------------------------------------------------------- D-Bus marshalling

QDBusArgument &operator<<(QDBusArgument &a, const PortalFilterRule &r)
{
    a.beginStructure(); a << r.type << r.pattern; a.endStructure(); return a;
}
const QDBusArgument &operator>>(const QDBusArgument &a, PortalFilterRule &r)
{
    a.beginStructure(); a >> r.type >> r.pattern; a.endStructure(); return a;
}
QDBusArgument &operator<<(QDBusArgument &a, const PortalFilter &f)
{
    a.beginStructure(); a << f.name << f.rules; a.endStructure(); return a;
}
const QDBusArgument &operator>>(const QDBusArgument &a, PortalFilter &f)
{
    a.beginStructure(); a >> f.name >> f.rules; a.endStructure(); return a;
}
QDBusArgument &operator<<(QDBusArgument &a, const PortalChoiceOption &o)
{
    a.beginStructure(); a << o.id << o.label; a.endStructure(); return a;
}
const QDBusArgument &operator>>(const QDBusArgument &a, PortalChoiceOption &o)
{
    a.beginStructure(); a >> o.id >> o.label; a.endStructure(); return a;
}
QDBusArgument &operator<<(QDBusArgument &a, const PortalChoice &c)
{
    a.beginStructure(); a << c.id << c.label << c.options << c.selected; a.endStructure(); return a;
}
const QDBusArgument &operator>>(const QDBusArgument &a, PortalChoice &c)
{
    a.beginStructure(); a >> c.id >> c.label >> c.options >> c.selected; a.endStructure(); return a;
}
QDBusArgument &operator<<(QDBusArgument &a, const PortalChoiceValue &c)
{
    a.beginStructure(); a << c.id << c.value; a.endStructure(); return a;
}
const QDBusArgument &operator>>(const QDBusArgument &a, PortalChoiceValue &c)
{
    a.beginStructure(); a >> c.id >> c.value; a.endStructure(); return a;
}

void FileChooserPortal::registerTypes()
{
    qDBusRegisterMetaType<PortalFilterRule>();
    qDBusRegisterMetaType<QList<PortalFilterRule>>();
    qDBusRegisterMetaType<PortalFilter>();
    qDBusRegisterMetaType<QList<PortalFilter>>();
    qDBusRegisterMetaType<PortalChoiceOption>();
    qDBusRegisterMetaType<QList<PortalChoiceOption>>();
    qDBusRegisterMetaType<PortalChoice>();
    qDBusRegisterMetaType<QList<PortalChoice>>();
    qDBusRegisterMetaType<PortalChoiceValue>();
    qDBusRegisterMetaType<QList<PortalChoiceValue>>();
}

// ---------------------------------------------------------------- options

namespace PortalOptions {

template <typename T>
static bool read(const QVariant &v, T *out)
{
    if (v.canConvert<QDBusArgument>()) {
        v.value<QDBusArgument>() >> *out;
        return true;
    }
    if (v.canConvert<T>()) {
        *out = v.value<T>();
        return true;
    }
    return false;
}

QList<PortalFilter> filters(const QVariantMap &options)
{
    QList<PortalFilter> list;
    if (options.contains(QStringLiteral("filters")))
        read(options.value(QStringLiteral("filters")), &list);
    return list;
}

bool currentFilter(const QVariantMap &options, PortalFilter *out)
{
    return options.contains(QStringLiteral("current_filter"))
        && read(options.value(QStringLiteral("current_filter")), out);
}

QList<PortalChoice> choices(const QVariantMap &options)
{
    QList<PortalChoice> list;
    if (options.contains(QStringLiteral("choices")))
        read(options.value(QStringLiteral("choices")), &list);
    return list;
}

// "ay" paths come with a trailing NUL.
QString bytePath(const QVariant &v)
{
    QByteArray b;
    if (v.canConvert<QDBusArgument>()) v.value<QDBusArgument>() >> b;
    else if (v.typeId() == QMetaType::QByteArray) b = v.toByteArray();
    else return v.toString();
    while (b.endsWith('\0')) b.chop(1);
    return QFile::decodeName(b);
}

QStringList byteList(const QVariant &v)
{
    QList<QByteArray> raw;
    if (v.canConvert<QDBusArgument>()) v.value<QDBusArgument>() >> raw;
    else if (v.canConvert<QByteArrayList>()) raw = v.value<QByteArrayList>();
    QStringList out;
    for (QByteArray b : raw) {
        while (b.endsWith('\0')) b.chop(1);
        out << QFile::decodeName(b);
    }
    return out;
}

QVariantMap toRequest(const QString &kind, const QString &title, const QVariantMap &options)
{
    QVariantMap r;
    r[QStringLiteral("kind")] = kind;
    r[QStringLiteral("title")] = title;
    r[QStringLiteral("acceptLabel")] = options.value(QStringLiteral("accept_label")).toString();
    r[QStringLiteral("multiple")] = options.value(QStringLiteral("multiple")).toBool();
    r[QStringLiteral("directory")] = options.value(QStringLiteral("directory")).toBool();

    const QList<PortalFilter> fl = filters(options);
    QVariantList fv;
    for (const PortalFilter &f : fl) {
        QStringList pats;
        for (const PortalFilterRule &rule : f.rules) pats << rule.pattern;
        fv << QVariantMap{ { QStringLiteral("name"), f.name }, { QStringLiteral("patterns"), pats } };
    }
    r[QStringLiteral("filters")] = fv;
    int current = fl.isEmpty() ? -1 : 0;
    PortalFilter cf;
    if (currentFilter(options, &cf)) {
        current = -1;
        for (int i = 0; i < fl.size(); ++i)
            if (fl[i].name == cf.name) { current = i; break; }
        if (current < 0) {   // a filter that isn't in the list: add it, as GTK does
            QStringList pats;
            for (const PortalFilterRule &rule : cf.rules) pats << rule.pattern;
            fv << QVariantMap{ { QStringLiteral("name"), cf.name }, { QStringLiteral("patterns"), pats } };
            r[QStringLiteral("filters")] = fv;
            current = int(fv.size()) - 1;
        }
    }
    r[QStringLiteral("currentFilter")] = current;

    QVariantList cv;
    for (const PortalChoice &c : choices(options)) {
        QVariantList opts;
        for (const PortalChoiceOption &o : c.options)
            opts << QVariantMap{ { QStringLiteral("id"), o.id }, { QStringLiteral("label"), o.label } };
        cv << QVariantMap{ { QStringLiteral("id"), c.id }, { QStringLiteral("label"), c.label },
                           { QStringLiteral("options"), opts }, { QStringLiteral("value"), c.selected } };
    }
    r[QStringLiteral("choices")] = cv;

    r[QStringLiteral("currentName")] = options.value(QStringLiteral("current_name")).toString();
    if (options.contains(QStringLiteral("current_folder")))
        r[QStringLiteral("currentFolder")] = bytePath(options.value(QStringLiteral("current_folder")));
    if (options.contains(QStringLiteral("current_file"))) {
        const QString f = bytePath(options.value(QStringLiteral("current_file")));
        r[QStringLiteral("currentFile")] = f;
        if (r.value(QStringLiteral("currentName")).toString().isEmpty())
            r[QStringLiteral("currentName")] = QFileInfo(f).fileName();
        if (!r.contains(QStringLiteral("currentFolder")))
            r[QStringLiteral("currentFolder")] = QFileInfo(f).path();
    }
    if (options.contains(QStringLiteral("files")))
        r[QStringLiteral("files")] = byteList(options.value(QStringLiteral("files")));
    return r;
}

} // namespace PortalOptions

// ---------------------------------------------------------------- picker windows

namespace {
// Main.qml's pickerDone(bool, var, var, int) lands here.
class DoneReceiver : public QObject
{
    Q_OBJECT
public:
    DoneReceiver(PickerHost::Done done, QObject *parent) : QObject(parent), m_done(std::move(done)) {}
public slots:
    void finished(bool accepted, const QVariant &paths, const QVariant &choices, int filterIndex)
    {
        if (!m_done) return;
        auto done = std::move(m_done);
        m_done = nullptr;
        done(accepted, paths.toStringList(), choices.toList(), filterIndex);
    }
private:
    PickerHost::Done m_done;
};
}

PickerHost::PickerHost(QQmlEngine *engine, QObject *parent) : QObject(parent), m_engine(engine) {}

QQuickWindow *PickerHost::open(const QVariantMap &request, Done done)
{
    // The folder the app asked for, else where the last pick happened, else home.
    QString start = request.value(QStringLiteral("currentFolder")).toString();
    if (start.isEmpty() || !QFileInfo(start).isDir())
        start = QSettings().value(QStringLiteral("picker/lastFolder")).toString();
    if (start.isEmpty() || !QFileInfo(start).isDir()) start = QDir::homePath();

    QQmlComponent component(m_engine, QUrl(QStringLiteral("qrc:/qt/qml/Kansio/Main.qml")));
    QObject *obj = component.createWithInitialProperties({
        { QStringLiteral("startPath"), start },
        { QStringLiteral("restoreSession"), false },
        { QStringLiteral("picker"), request } });
    auto *window = qobject_cast<QQuickWindow *>(obj);
    if (!window) {
        qWarning("kansio: picker window failed: %s", qPrintable(component.errorString()));
        delete obj;
        return nullptr;
    }
    ++m_open;
    connect(window, &QObject::destroyed, this, [this]() {
        if (--m_open == 0)
            emit allClosed();
    });
    auto *rx = new DoneReceiver(std::move(done), window);
    QObject::connect(window, SIGNAL(pickerDone(bool,QVariant,QVariant,int)),
                     rx, SLOT(finished(bool,QVariant,QVariant,int)));
    // Closed with the window's X (or by the compositor): that's a cancel.
    QObject::connect(window, &QWindow::visibleChanged, rx, [rx, window](bool visible) {
        if (!visible) {
            rx->finished(false, QVariant(), QVariant(), -1);
            window->deleteLater();
        }
    });
    return window;
}

// ---------------------------------------------------------------- the portal

namespace {
// org.freedesktop.impl.portal.Request at the request's handle: Close() cancels it.
class PortalRequest : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.impl.portal.Request")
public:
    PortalRequest(QQuickWindow *w, QObject *parent) : QObject(parent), m_window(w) {}
public slots:
    void Close() { if (m_window) m_window->close(); }
private:
    QPointer<QQuickWindow> m_window;
};
}

FileChooserPortal::FileChooserPortal(PickerHost *host, QObject *parent) : QDBusVirtualObject(parent), m_host(host) {}

static const char *chooserPath = "/org/freedesktop/portal/desktop";
static const char *chooserIface = "org.freedesktop.impl.portal.FileChooser";

bool FileChooserPortal::start()
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        qWarning("kansio: no session bus");
        return false;
    }
    if (!bus.registerVirtualObject(QLatin1String(chooserPath), this, QDBusConnection::SingleNode)) {
        qWarning("kansio: could not register the portal object");
        return false;
    }
    if (!bus.registerService(QStringLiteral("org.freedesktop.impl.portal.desktop.kansio"))) {
        qWarning("kansio: org.freedesktop.impl.portal.desktop.kansio is taken (another Kansio portal running?)");
        return false;
    }
    return true;
}

QString FileChooserPortal::introspect(const QString &) const
{
    auto method = [](const char *name) {
        return QStringLiteral("    <method name=\"%1\">\n"
                              "      <arg type=\"o\" name=\"handle\" direction=\"in\"/>\n"
                              "      <arg type=\"s\" name=\"app_id\" direction=\"in\"/>\n"
                              "      <arg type=\"s\" name=\"parent_window\" direction=\"in\"/>\n"
                              "      <arg type=\"s\" name=\"title\" direction=\"in\"/>\n"
                              "      <arg type=\"a{sv}\" name=\"options\" direction=\"in\"/>\n"
                              "      <arg type=\"u\" name=\"response\" direction=\"out\"/>\n"
                              "      <arg type=\"a{sv}\" name=\"results\" direction=\"out\"/>\n"
                              "    </method>\n").arg(QLatin1String(name));
    };
    return QStringLiteral("  <interface name=\"%1\">\n").arg(QLatin1String(chooserIface))
         + method("OpenFile") + method("SaveFile") + method("SaveFiles")
         + QStringLiteral("    <property name=\"version\" type=\"u\" access=\"read\"/>\n  </interface>\n");
}

bool FileChooserPortal::handleMessage(const QDBusMessage &message, const QDBusConnection &connection)
{
    const QString member = message.member();
    // Properties: just the version.
    if (message.interface() == QLatin1String("org.freedesktop.DBus.Properties")) {
        if (member == QLatin1String("Get"))
            connection.send(message.createReply(QVariant::fromValue(QDBusVariant(4u))));
        else if (member == QLatin1String("GetAll"))
            connection.send(message.createReply(QVariant(QVariantMap{ { QStringLiteral("version"), 4u } })));
        else
            return false;
        return true;
    }
    if (!message.interface().isEmpty() && message.interface() != QLatin1String(chooserIface))
        return false;
    if (message.signature() != QLatin1String("osssa{sv}")) {
        connection.send(message.createErrorReply(QDBusError::InvalidArgs, QStringLiteral("Expected (osssa{sv})")));
        return true;
    }
    if (member == QLatin1String("OpenFile")) handle(QStringLiteral("open"), message);
    else if (member == QLatin1String("SaveFile")) handle(QStringLiteral("save"), message);
    else if (member == QLatin1String("SaveFiles")) handle(QStringLiteral("saveFiles"), message);
    else return false;
    return true;
}

void FileChooserPortal::handle(const QString &kind, const QDBusMessage &msg)
{
    msg.setDelayedReply(true);
    const QVariantList args = msg.arguments();
    const QString handlePath = args.value(0).value<QDBusObjectPath>().path();
    const QString title = args.value(3).toString();
    QVariantMap options;
    const QVariant optV = args.value(4);
    if (optV.canConvert<QDBusArgument>()) optV.value<QDBusArgument>() >> options;
    else options = optV.toMap();

    const QVariantMap request = PortalOptions::toRequest(kind, title, options);
    const QList<PortalFilter> filters = PortalOptions::filters(options);
    PortalFilter extra;
    const bool hasExtra = PortalOptions::currentFilter(options, &extra);

    auto reply = [msg](uint response, const QVariantMap &results) {
        QDBusConnection::sessionBus().send(msg.createReply({ QVariant::fromValue(response), QVariant(results) }));
    };

    QQuickWindow *w = m_host->open(request, [=](bool accepted, const QStringList &paths,
                                                const QVariantList &choices, int filterIndex) {
        if (!handlePath.isEmpty()) QDBusConnection::sessionBus().unregisterObject(handlePath);
        if (!accepted) {
            reply(1, {});
            return;
        }
        QVariantMap results;
        QStringList uris;
        for (const QString &p : paths) uris << QUrl::fromLocalFile(p).toString(QUrl::FullyEncoded);
        results[QStringLiteral("uris")] = uris;
        QList<PortalChoiceValue> cv;
        for (const QVariant &c : choices) {
            const QVariantMap m = c.toMap();
            cv.append({ m.value(QStringLiteral("id")).toString(), m.value(QStringLiteral("value")).toString() });
        }
        if (!cv.isEmpty()) results[QStringLiteral("choices")] = QVariant::fromValue(cv);
        if (filterIndex >= 0 && filterIndex < filters.size())
            results[QStringLiteral("current_filter")] = QVariant::fromValue(filters.at(filterIndex));
        else if (filterIndex >= 0 && hasExtra)
            results[QStringLiteral("current_filter")] = QVariant::fromValue(extra);
        reply(0, results);
    });
    if (!w) {
        reply(2, {});
        return;
    }
    if (!handlePath.isEmpty()) {
        auto *req = new PortalRequest(w, w);
        QDBusConnection::sessionBus().registerObject(handlePath, req, QDBusConnection::ExportAllSlots);
    }
    w->raise();
    w->requestActivate();
}

#include "portal.moc"
