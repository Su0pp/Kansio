#include "fshelper.h"

#include <QClipboard>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QLocale>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QUrl>

FsHelper::FsHelper(QObject *parent)
    : QObject(parent)
{
}

QString FsHelper::homePath() const
{
    return QDir::homePath();
}

QHash<QString, QString> FsHelper::specialFolders()
{
    static const QHash<QString, QString> map = [] {
        QHash<QString, QString> m;
        auto add = [&m](QStandardPaths::StandardLocation loc, const char *kind) {
            const QString p = QStandardPaths::writableLocation(loc);
            // Unset XDG dirs fall back to $HOME; never relabel home itself.
            if (!p.isEmpty() && p != QDir::homePath())
                m.insert(QDir::cleanPath(p), QString::fromLatin1(kind));
        };
        add(QStandardPaths::DesktopLocation, "desktop");
        add(QStandardPaths::DocumentsLocation, "documents");
        add(QStandardPaths::DownloadLocation, "downloads");
        add(QStandardPaths::MusicLocation, "music");
        add(QStandardPaths::PicturesLocation, "pictures");
        add(QStandardPaths::MoviesLocation, "videos");
        m.insert(QDir::homePath(), QStringLiteral("home"));
        return m;
    }();
    return map;
}

QVariantList FsHelper::places() const
{
    QVariantList out;
    auto add = [&out](const QString &name, const QString &path, const QString &kind) {
        if (!path.isEmpty() && QFileInfo(path).isDir())
            out.append(QVariantMap{{"name", name}, {"path", path}, {"kind", kind}});
    };
    const auto sp = specialFolders();
    auto pathOf = [&sp](const QString &kind) { return sp.key(kind); };

    add(QStringLiteral("Home"), QDir::homePath(), QStringLiteral("home"));
    add(QStringLiteral("Desktop"), pathOf("desktop"), QStringLiteral("desktop"));
    add(QStringLiteral("Documents"), pathOf("documents"), QStringLiteral("documents"));
    add(QStringLiteral("Downloads"), pathOf("downloads"), QStringLiteral("downloads"));
    add(QStringLiteral("Music"), pathOf("music"), QStringLiteral("music"));
    add(QStringLiteral("Pictures"), pathOf("pictures"), QStringLiteral("pictures"));
    add(QStringLiteral("Videos"), pathOf("videos"), QStringLiteral("videos"));
    return out;
}

QVariantList FsHelper::bookmarks() const
{
    // Shared with GTK apps (Nautilus, file pickers): one "file:///path [label]" per line.
    QVariantList out;
    const QString cfg = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    QFile f(cfg + QStringLiteral("/gtk-3.0/bookmarks"));
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
        return out;
    while (!f.atEnd()) {
        const QString line = QString::fromUtf8(f.readLine()).trimmed();
        if (line.isEmpty())
            continue;
        const int sp = line.indexOf(QLatin1Char(' '));
        const QUrl url(sp < 0 ? line : line.left(sp));
        if (!url.isLocalFile())
            continue; // network bookmarks come in a later stage
        const QString path = QDir::cleanPath(url.toLocalFile());
        QString label = sp < 0 ? QString() : line.mid(sp + 1).trimmed();
        if (label.isEmpty())
            label = QFileInfo(path).fileName();
        if (QFileInfo(path).isDir())
            out.append(QVariantMap{{"name", label}, {"path", path}, {"kind", "bookmark"}});
    }
    return out;
}

QVariantList FsHelper::drives() const
{
    QVariantList out;
    const auto vols = QStorageInfo::mountedVolumes();
    for (const QStorageInfo &v : vols) {
        if (!v.isValid() || !v.isReady())
            continue;
        const QString root = v.rootPath();
        const bool isRoot = root == QLatin1String("/");
        const bool removable = root.startsWith(QLatin1String("/run/media/"))
            || root.startsWith(QLatin1String("/media/")) || root.startsWith(QLatin1String("/mnt/"));
        if (!isRoot && !removable)
            continue;
        QString name = isRoot ? QStringLiteral("System") : v.displayName();
        if (name.isEmpty() || name == root)
            name = QFileInfo(root).fileName();
        out.append(QVariantMap{
            {"name", name}, {"path", root}, {"kind", isRoot ? "system" : "drive"},
            {"total", v.bytesTotal()}, {"free", v.bytesAvailable()},
        });
    }
    return out;
}

bool FsHelper::isDir(const QString &path) const
{
    return QFileInfo(normalizePath(path)).isDir();
}

QString FsHelper::prettyPath(const QString &path) const
{
    const QString home = QDir::homePath();
    if (path == home)
        return QStringLiteral("~");
    if (path.startsWith(home + QLatin1Char('/')))
        return QLatin1Char('~') + path.mid(home.size());
    return path;
}

QString FsHelper::fileName(const QString &path) const
{
    if (path == QLatin1String("/"))
        return QStringLiteral("/");
    return QFileInfo(path).fileName();
}

QVariantList FsHelper::crumbs(const QString &path) const
{
    QVariantList out;
    if (path.isEmpty())
        return out;

    // Pick the deepest "root" this path lives under: a mounted drive, home, or /.
    QString base = QStringLiteral("/");
    QString baseName = QStringLiteral("Computer");
    QString baseKind = QStringLiteral("root");
    const QString home = QDir::homePath();
    if (path == home || path.startsWith(home + QLatin1Char('/'))) {
        base = home;
        baseName = QStringLiteral("Home");
        baseKind = QStringLiteral("home");
    }
    for (const QVariant &d : drives()) {
        const QVariantMap m = d.toMap();
        const QString root = m.value("path").toString();
        if (root != QLatin1String("/") && root.size() > base.size()
            && (path == root || path.startsWith(root + QLatin1Char('/')))) {
            base = root;
            baseName = m.value("name").toString();
            baseKind = QStringLiteral("drive");
        }
    }

    out.append(QVariantMap{{"name", baseName}, {"path", base}, {"kind", baseKind}});
    const QString rest = path.mid(base.size());
    QString acc = base;
    const auto parts = rest.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    for (const QString &part : parts) {
        acc = acc.endsWith(QLatin1Char('/')) ? acc + part : acc + QLatin1Char('/') + part;
        out.append(QVariantMap{{"name", part}, {"path", acc}, {"kind", "folder"}});
    }
    return out;
}

QString FsHelper::formatSize(qint64 bytes) const
{
    if (bytes < 1000)
        return QStringLiteral("%1 B").arg(bytes);
    static const char *units[] = {"kB", "MB", "GB", "TB", "PB"};
    double v = double(bytes);
    int u = -1;
    while (v >= 1000.0 && u < 4) {
        v /= 1000.0;
        ++u;
    }
    return QStringLiteral("%1 %2").arg(QString::number(v, 'f', v < 10 ? 1 : 0),
                                       QString::fromLatin1(units[u]));
}

QString FsHelper::formatDate(qint64 msecs) const
{
    const QDateTime dt = QDateTime::fromMSecsSinceEpoch(msecs);
    const QDate today = QDate::currentDate();
    const QLocale en(QLocale::English, QLocale::UnitedKingdom);
    const QString time = en.toString(dt.time(), QStringLiteral("HH:mm"));
    if (dt.date() == today)
        return QStringLiteral("Today, ") + time;
    if (dt.date() == today.addDays(-1))
        return QStringLiteral("Yesterday, ") + time;
    if (dt.date().year() == today.year())
        return en.toString(dt.date(), QStringLiteral("d MMM")) + QStringLiteral(", ") + time;
    return en.toString(dt.date(), QStringLiteral("d MMM yyyy"));
}

QString FsHelper::formatDateLong(qint64 msecs) const
{
    const QLocale en(QLocale::English, QLocale::UnitedKingdom);
    return en.toString(QDateTime::fromMSecsSinceEpoch(msecs),
                       QStringLiteral("dddd d MMMM yyyy, HH:mm"));
}

void FsHelper::copyText(const QString &text) const
{
    QGuiApplication::clipboard()->setText(text);
}

QVariant FsHelper::setting(const QString &key, const QVariant &fallback) const
{
    return m_settings.value(key, fallback);
}

void FsHelper::setSetting(const QString &key, const QVariant &value)
{
    m_settings.setValue(key, value);
}

QString FsHelper::normalizePath(const QString &raw)
{
    QString p = raw.trimmed();
    if (p.isEmpty())
        return {};
    if (p.startsWith(QLatin1String("file:")))
        p = QUrl(p).toLocalFile();
    if (p == QLatin1String("~"))
        p = QDir::homePath();
    else if (p.startsWith(QLatin1String("~/")))
        p = QDir::homePath() + p.mid(1);
    if (QDir::isRelativePath(p))
        p = QDir::current().absoluteFilePath(p);
    return QDir::cleanPath(p);
}

QString FsHelper::parentPath(const QString &path)
{
    if (path.isEmpty() || path == QLatin1String("/"))
        return QStringLiteral("/");
    const int slash = path.lastIndexOf(QLatin1Char('/'));
    return slash <= 0 ? QStringLiteral("/") : path.left(slash);
}

void FsHelper::openPathStatic(const QString &path)
{
    QDesktopServices::openUrl(QUrl::fromLocalFile(path));
}
