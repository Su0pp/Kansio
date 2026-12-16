#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QUrl>

#include "fshelper.h"
#include "thumbnails.h"
#include "apps.h"

int main(int argc, char *argv[])
{
    QGuiApplication app(argc, argv);
    QGuiApplication::setOrganizationName(QStringLiteral("kansio"));
    QGuiApplication::setApplicationName(QStringLiteral("kansio"));
    QGuiApplication::setApplicationDisplayName(QStringLiteral("Kansio"));
    // Wayland app_id, so Hyprland window rules can match `class:^(kansio)$`.
    QGuiApplication::setDesktopFileName(QStringLiteral("kansio"));

    // Basic is the only built-in style that is fully restylable without warnings.
    QQuickStyle::setStyle(QStringLiteral("Basic"));

    QString start = QDir::homePath();
    const QStringList args = app.arguments();
    // Restore last session's tabs only when started without a folder argument.
    const bool restore = args.size() <= 1;
    if (args.size() > 1) {
        const QString p = FsHelper::normalizePath(args.at(1));
        if (FsHelper::isTrashPath(p) || QFileInfo(p).isDir())
            start = p;
        else if (QFileInfo(p).exists())
            start = FsHelper::parentPath(p);
    }

    QQmlApplicationEngine engine;
    engine.addImportPath(QStringLiteral("qrc:/qt/qml"));
    engine.addImageProvider(QStringLiteral("thumb"), new ThumbnailProvider);
    engine.addImageProvider(QStringLiteral("dragicon"), new DragIconProvider);
    engine.addImageProvider(QStringLiteral("appicon"), new AppIconProvider);
    AppIconProvider::setupIconTheme();
    engine.setInitialProperties({{QStringLiteral("startPath"), start},
                                 {QStringLiteral("restoreSession"), restore}});
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app,
                     [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Kansio/Main.qml")));
    return app.exec();
}
