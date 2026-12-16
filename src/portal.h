#pragma once

#include <QDBusArgument>
#include <QDBusVirtualObject>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QObject>
#include <QPointer>
#include <QVariantMap>

#include <functional>

class QQmlEngine;
class QQuickWindow;

// D-Bus shapes used by org.freedesktop.impl.portal.FileChooser.
struct PortalFilterRule { uint type = 0; QString pattern; };   // 0 = glob, 1 = MIME type
struct PortalFilter { QString name; QList<PortalFilterRule> rules; };   // (sa(us))
struct PortalChoiceOption { QString id; QString label; };
struct PortalChoice { QString id; QString label; QList<PortalChoiceOption> options; QString selected; };  // (ssa(ss)s)
struct PortalChoiceValue { QString id; QString value; };       // (ss)
Q_DECLARE_METATYPE(PortalFilterRule)
Q_DECLARE_METATYPE(PortalFilter)
Q_DECLARE_METATYPE(PortalChoiceOption)
Q_DECLARE_METATYPE(PortalChoice)
Q_DECLARE_METATYPE(PortalChoiceValue)

// Opens Kansio windows in picker mode and reports what was picked.
class PickerHost : public QObject
{
    Q_OBJECT
public:
    using Done = std::function<void(bool accepted, const QStringList &paths,
                                    const QVariantList &choices, int filterIndex)>;
    explicit PickerHost(QQmlEngine *engine, QObject *parent = nullptr);
    // `request` is the map Main.qml reads as `picker` (kind, title, filters, …).
    // Returns the window, or nullptr if it couldn't be made (then `done` is not called).
    QQuickWindow *open(const QVariantMap &request, Done done);
    int openCount() const { return m_open; }

signals:
    // The last picker window is gone.
    void allClosed();

private:
    QQmlEngine *m_engine;
    int m_open = 0;
};

// The portal backend: xdg-desktop-portal calls OpenFile / SaveFile / SaveFiles on
// /org/freedesktop/portal/desktop when an app asks for a file. Messages are handled raw
// (a virtual object) so the D-Bus signatures are exactly the spec's.
class FileChooserPortal : public QDBusVirtualObject
{
    Q_OBJECT
public:
    explicit FileChooserPortal(PickerHost *host, QObject *parent = nullptr);

    static void registerTypes();
    // Registers the bus name and object; false if another backend already owns the name.
    bool start();

    QString introspect(const QString &path) const override;
    bool handleMessage(const QDBusMessage &message, const QDBusConnection &connection) override;

private:
    void handle(const QString &kind, const QDBusMessage &message);
    PickerHost *m_host;
};

// Turns portal options into the picker request map (also used by `kansio --pick`).
namespace PortalOptions {
QList<PortalFilter> filters(const QVariantMap &options);
bool currentFilter(const QVariantMap &options, PortalFilter *out);
QList<PortalChoice> choices(const QVariantMap &options);
QString bytePath(const QVariant &v);
QStringList byteList(const QVariant &v);
QVariantMap toRequest(const QString &kind, const QString &title, const QVariantMap &options);
}
