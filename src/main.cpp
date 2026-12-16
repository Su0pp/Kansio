#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QUrl>

#include "fshelper.h"
#include "thumbnails.h"
#include "apps.h"
#include "portal.h"

#include <QIcon>
#include <QSettings>
#include <QQuickWindow>
#include <cstdio>
#include <malloc.h>
#include <QDBusConnection>
#include <QTimer>
#include <cstring>
#include <algorithm>
#include <unistd.h>
#include <QDir>
#include <QFile>

// After a few seconds without input, hand back memory that's no longer used: run the
// JavaScript garbage collector, drop unused compiled components, and return freed heap
// pages to the system (glibc keeps them otherwise, which shows up as "memory used").
class IdleTrimmer : public QObject
{
public:
    explicit IdleTrimmer(QQmlEngine *engine) : m_engine(engine)
    {
        m_timer.setSingleShot(true);
        m_timer.setInterval(4000);
        QObject::connect(&m_timer, &QTimer::timeout, [this]() {
            m_engine->collectGarbage();
            m_engine->trimComponentCache();
            QTimer::singleShot(200, [] { ::malloc_trim(0); }); // after the GC's frees
        });
        m_timer.start();
    }
    bool eventFilter(QObject *o, QEvent *e) override
    {
        switch (e->type()) {
        case QEvent::MouseButtonRelease:
        case QEvent::KeyRelease:
        case QEvent::Wheel:
            m_timer.start();
            break;
        default:
            break;
        }
        return QObject::eventFilter(o, e);
    }
private:
    QQmlEngine *m_engine;
    QTimer m_timer;
};

static void usage()
{
    std::fputs("Usage: kansio [FOLDER]\n"
               "       kansio --version\n"
               "       kansio --portal            run as the xdg-desktop-portal file chooser\n"
               "       kansio --pick open|save|folder [--multiple] [--filename NAME]\n"
               "                     [--folder DIR] [--filter 'Label|*.png;image/*'] ...\n"
               "                                  pick files and print their paths, one per line\n",
               stderr);
}

// The portal is started by D-Bus, sometimes with an environment from before the compositor
// exported its own (no WAYLAND_DISPLAY). Without a display Qt can't start at all, so the
// picker silently never appears. Find the compositor's socket ourselves in that case.
static void findDisplayForPortal()
{
    if (!qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY") || !qEnvironmentVariableIsEmpty("DISPLAY"))
        return;
    QString runtime = qEnvironmentVariable("XDG_RUNTIME_DIR");
    if (runtime.isEmpty()) {
        runtime = QStringLiteral("/run/user/") + QString::number(::getuid());
        qputenv("XDG_RUNTIME_DIR", QFile::encodeName(runtime));
    }
    QStringList sockets = QDir(runtime).entryList({ QStringLiteral("wayland-*") }, QDir::System);
    sockets.erase(std::remove_if(sockets.begin(), sockets.end(),
                                 [](const QString &n) { return n.endsWith(QLatin1String(".lock")); }),
                  sockets.end());
    std::sort(sockets.begin(), sockets.end());
    if (!sockets.isEmpty()) {
        qputenv("WAYLAND_DISPLAY", sockets.first().toUtf8());
        std::fprintf(stderr, "kansio: no display in the environment, using %s\n", qPrintable(sockets.first()));
    } else {
        std::fprintf(stderr, "kansio: no WAYLAND_DISPLAY or DISPLAY and no wayland socket in %s\n", qPrintable(runtime));
    }
}

int main(int argc, char *argv[])
{
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--version") == 0 || std::strcmp(argv[i], "-v") == 0) {
            std::printf("kansio %s\n", KANSIO_VERSION);
            return 0;
        }
    }
    for (int i = 1; i < argc; ++i)
        if (std::strcmp(argv[i], "--portal") == 0)
            findDisplayForPortal();
    QGuiApplication app(argc, argv);
    QGuiApplication::setOrganizationName(QStringLiteral("kansio"));
    QGuiApplication::setApplicationName(QStringLiteral("kansio"));

    // Settings → Rendering → Software: draw with the CPU instead of the GPU. Saves the
    // memory the graphics driver takes per app (a lot with NVIDIA), at some smoothness.
    if (QSettings().value(QStringLiteral("view/softwareRendering"), false).toBool()
        && qEnvironmentVariableIsEmpty("QT_QUICK_BACKEND"))
        QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    QGuiApplication::setApplicationDisplayName(QStringLiteral("Kansio"));
    // Wayland app_id, so Hyprland window rules can match `class:^(kansio)$`.
    QGuiApplication::setDesktopFileName(QStringLiteral("kansio"));

    // Basic is the only built-in style that is fully restylable without warnings.
    QQuickStyle::setStyle(QStringLiteral("Basic"));

    const QStringList args = app.arguments();
    const bool portal = args.contains(QStringLiteral("--portal"));
    const int pickAt = args.indexOf(QStringLiteral("--pick"));
    if (args.contains(QStringLiteral("--help")) || args.contains(QStringLiteral("-h"))) {
        usage();
        return 0;
    }
    if (portal || pickAt >= 0) {
        // Picker windows get their own app id, so a window rule can float them.
        QGuiApplication::setDesktopFileName(QStringLiteral("kansio-picker"));
    }

    // Wayland docks find the icon through the desktop file (Icon=kansio); this covers X11
    // and running from the build folder before installing.
    app.setWindowIcon(QIcon::fromTheme(QStringLiteral("kansio"),
                                       QIcon(QStringLiteral(":/qt/qml/Kansio/data/icons/png/256x256/kansio.png"))));

    QQmlApplicationEngine engine;
    engine.addImportPath(QStringLiteral("qrc:/qt/qml"));
    engine.addImageProvider(QStringLiteral("thumb"), new ThumbnailProvider);
    engine.addImageProvider(QStringLiteral("dragicon"), new DragIconProvider);
    engine.addImageProvider(QStringLiteral("appicon"), new AppIconProvider);
    AppIconProvider::setupIconTheme();

    if (portal) {
        FileChooserPortal::registerTypes();
        QGuiApplication::setQuitOnLastWindowClosed(false);
        auto *host = new PickerHost(&engine, &app);
        auto *chooser = new FileChooserPortal(host, &app);
        if (!chooser->start())
            return 1;
        std::fprintf(stderr, "kansio: file chooser portal ready\n");
        // Don't sit in memory between pickers: once the last one has been closed for a
        // while, quit. D-Bus starts the portal again (in well under a second) next time.
        QTimer idle;
        idle.setSingleShot(true);
        idle.setInterval(60 * 1000);
        QObject::connect(host, &PickerHost::allClosed, &idle, qOverload<>(&QTimer::start));
        QObject::connect(&idle, &QTimer::timeout, &app, [host, &app]() {
            if (host->openCount() > 0)
                return;
            // Give the name back first, so a request arriving now starts a fresh portal.
            QDBusConnection::sessionBus().unregisterService(QStringLiteral("org.freedesktop.impl.portal.desktop.kansio"));
            std::fprintf(stderr, "kansio: portal idle, quitting\n");
            app.quit();
        });
        idle.start(); // started but never used: also leave after a minute
        return app.exec();
    }

    if (pickAt >= 0) {
        FileChooserPortal::registerTypes();
        const QString mode = args.value(pickAt + 1);
        if (mode != QLatin1String("open") && mode != QLatin1String("save") && mode != QLatin1String("folder")) {
            usage();
            return 2;
        }
        QVariantMap options;
        QList<PortalFilter> filters;
        for (int i = pickAt + 2; i < args.size(); ++i) {
            const QString a = args.at(i);
            if (a == QLatin1String("--multiple")) options[QStringLiteral("multiple")] = true;
            else if (a == QLatin1String("--filename") && i + 1 < args.size()) options[QStringLiteral("current_name")] = args.at(++i);
            else if (a == QLatin1String("--folder") && i + 1 < args.size())
                options[QStringLiteral("current_folder")] = QFile::encodeName(FsHelper::normalizePath(args.at(++i)));
            else if (a == QLatin1String("--filter") && i + 1 < args.size()) {
                const QString spec = args.at(++i);
                const int bar = spec.indexOf(QLatin1Char('|'));
                PortalFilter f;
                f.name = bar >= 0 ? spec.left(bar) : spec;
                for (const QString &pat : spec.mid(bar + 1).split(QLatin1Char(';'), Qt::SkipEmptyParts))
                    f.rules.append({ pat.contains(QLatin1Char('/')) ? 1u : 0u, pat.trimmed() });
                filters << f;
            }
        }
        if (!filters.isEmpty()) options[QStringLiteral("filters")] = QVariant::fromValue(filters);
        if (mode == QLatin1String("folder")) options[QStringLiteral("directory")] = true;
        const QString kind = mode == QLatin1String("save") ? QStringLiteral("save") : QStringLiteral("open");
        const QVariantMap request = PortalOptions::toRequest(kind, QString(), options);
        PickerHost host(&engine);
        int code = 1;
        QQuickWindow *w = host.open(request, [&code](bool ok, const QStringList &paths, const QVariantList &, int) {
            if (ok) {
                for (const QString &p : paths) std::printf("%s\n", qPrintable(p));
                std::fflush(stdout);
                code = 0;
            }
            QCoreApplication::exit(code);
        });
        if (!w) return 2;
        app.exec();
        return code;
    }

    QString start = QDir::homePath();
    // Restore last session's tabs only when started without a folder argument.
    const bool restore = args.size() <= 1;
    if (args.size() > 1) {
        const QString p = FsHelper::normalizePath(args.at(1));
        if (FsHelper::isTrashPath(p) || QFileInfo(p).isDir())
            start = p;
        else if (QFileInfo(p).exists())
            start = FsHelper::parentPath(p);
    }

    engine.setInitialProperties({{QStringLiteral("startPath"), start},
                                 {QStringLiteral("restoreSession"), restore}});
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app,
                     [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Kansio/Main.qml")));
    IdleTrimmer trimmer(&engine);
    app.installEventFilter(&trimmer);
    return app.exec();
}
