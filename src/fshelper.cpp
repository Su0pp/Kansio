#include "fshelper.h"
#include <QMutex>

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
#include <QSaveFile>

#include <unistd.h>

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
    out.append(QVariantMap{{"name", "Trash"}, {"path", "trash:///"}, {"kind", "trash"}});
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

namespace {
QString bookmarksFile()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
           + QStringLiteral("/gtk-3.0/bookmarks");
}
QString lineUrl(const QString &line)
{
    const int sp = line.indexOf(QLatin1Char(' '));
    return sp < 0 ? line.trimmed() : line.left(sp);
}
} // namespace

QStringList FsHelper::readBookmarkLines() const
{
    QFile f(bookmarksFile());
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
        return {};
    QStringList out;
    for (const QString &l : QString::fromUtf8(f.readAll()).split(QLatin1Char('\n')))
        if (!l.trimmed().isEmpty())
            out << l.trimmed();
    return out;
}

bool FsHelper::writeBookmarkLines(const QStringList &lines)
{
    QDir().mkpath(QFileInfo(bookmarksFile()).absolutePath());
    QSaveFile f(bookmarksFile());
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text))
        return false;
    f.write(lines.join(QLatin1Char('\n')).toUtf8() + '\n');
    if (!f.commit())
        return false;
    emit bookmarksChanged();
    return true;
}

int FsHelper::bookmarkLine(const QStringList &lines, const QString &path) const
{
    for (int i = 0; i < lines.size(); ++i) {
        const QUrl u(lineUrl(lines.at(i)));
        if (u.isLocalFile() && QDir::cleanPath(u.toLocalFile()) == QDir::cleanPath(path))
            return i;
    }
    return -1;
}

bool FsHelper::isBookmarked(const QString &path) const
{
    return bookmarkLine(readBookmarkLines(), path) >= 0;
}

bool FsHelper::addBookmark(const QString &path)
{
    QStringList lines = readBookmarkLines();
    if (bookmarkLine(lines, path) >= 0 || !QFileInfo(path).isDir())
        return false;
    lines << QString::fromUtf8(QUrl::fromLocalFile(path).toEncoded());
    return writeBookmarkLines(lines);
}

bool FsHelper::removeBookmark(const QString &path)
{
    QStringList lines = readBookmarkLines();
    const int i = bookmarkLine(lines, path);
    if (i < 0)
        return false;
    lines.removeAt(i);
    return writeBookmarkLines(lines);
}

bool FsHelper::renameBookmark(const QString &path, const QString &label)
{
    QStringList lines = readBookmarkLines();
    const int i = bookmarkLine(lines, path);
    if (i < 0)
        return false;
    const QString url = lineUrl(lines.at(i));
    const QString l = label.trimmed();
    // An empty label (or the folder's own name) means "use the folder name".
    lines[i] = (l.isEmpty() || l == QFileInfo(path).fileName()) ? url : url + QLatin1Char(' ') + l;
    return writeBookmarkLines(lines);
}

bool FsHelper::moveBookmark(const QString &path, int step)
{
    QStringList lines = readBookmarkLines();
    const int i = bookmarkLine(lines, path);
    // Only move among local bookmarks (network ones stay where they are).
    int j = i;
    do {
        j += step > 0 ? 1 : -1;
    } while (j >= 0 && j < lines.size() && !QUrl(lineUrl(lines.at(j))).isLocalFile());
    if (i < 0 || j < 0 || j >= lines.size())
        return false;
    lines.swapItemsAt(i, j);
    return writeBookmarkLines(lines);
}

bool FsHelper::reorderBookmarks(const QStringList &paths)
{
    QStringList lines = readBookmarkLines();
    QList<int> places;
    QHash<QString, QString> byPath;
    for (int i = 0; i < lines.size(); ++i) {
        const QUrl u(lineUrl(lines.at(i)));
        if (!u.isLocalFile())
            continue;
        places << i;
        byPath.insert(QDir::cleanPath(u.toLocalFile()), lines.at(i));
    }
    QStringList ordered;
    for (const QString &p : paths) {
        const QString key = QDir::cleanPath(p);
        if (byPath.contains(key))
            ordered << byPath.take(key);
    }
    for (const QString &rest : std::as_const(byPath))
        ordered << rest; // anything not mentioned keeps going at the end
    if (ordered.size() != places.size())
        return false;
    for (int k = 0; k < places.size(); ++k)
        lines[places[k]] = ordered[k];
    return writeBookmarkLines(lines);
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

QStringList FsHelper::trashDirs()
{
    QStringList out;
    QString data = qEnvironmentVariable("XDG_DATA_HOME");
    if (data.isEmpty())
        data = QDir::homePath() + QStringLiteral("/.local/share");
    const QString home = data + QStringLiteral("/Trash");
    if (QFileInfo(home + QStringLiteral("/files")).isDir())
        out << home;
    const QString uid = QString::number(::getuid());
    for (const QStorageInfo &v : QStorageInfo::mountedVolumes()) {
        if (!v.isValid() || !v.isReady())
            continue;
        QString root = v.rootPath();
        if (root.endsWith(QLatin1Char('/')))
            root.chop(1);
        for (const QString &cand : {root + QStringLiteral("/.Trash-") + uid,
                                    root + QStringLiteral("/.Trash/") + uid}) {
            if (QFileInfo(cand + QStringLiteral("/files")).isDir() && !out.contains(cand))
                out << cand;
        }
    }
    return out;
}

int FsHelper::trashCount() const
{
    int n = 0;
    for (const QString &d : trashDirs())
        n += QDir(d + QStringLiteral("/info")).entryList({QStringLiteral("*.trashinfo")}, QDir::Files | QDir::Hidden).size();
    return n;
}

QStringList FsHelper::listNames(const QString &dir) const
{
    return QDir(dir).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
}

bool FsHelper::isDir(const QString &path) const
{
    if (isTrashPath(path))
        return true;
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
    if (isTrashPath(path))
        return QStringLiteral("Trash");
    if (path == QLatin1String("/"))
        return QStringLiteral("/");
    return QFileInfo(path).fileName();
}

static QHash<QString, QString> s_volumeNames;

bool FsHelper::isSlowFs(const QString &path)
{
    // /proc/mounts, re-read at most every two seconds; longest mount point wins.
    static QMutex mutex;
    static QList<QPair<QString, QString>> mounts; // mount point, type
    static qint64 readAt = 0;
    QMutexLocker lock(&mutex);
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (now - readAt > 2000) {
        readAt = now;
        mounts.clear();
        QFile f(QStringLiteral("/proc/mounts"));
        if (f.open(QIODevice::ReadOnly)) {
            for (const QByteArray &line : f.readAll().split('\n')) {
                const QList<QByteArray> p = line.split(' ');
                if (p.size() < 3) continue;
                QString mp = QString::fromUtf8(p[1]);
                mp.replace(QLatin1String("\\040"), QLatin1String(" "));
                mounts.append({ mp, QString::fromUtf8(p[2]) });
            }
        }
    }
    QString type;
    int best = -1;
    for (const auto &m : std::as_const(mounts)) {
        const QString &mp = m.first;
        if ((path == mp || path.startsWith(mp.endsWith(QLatin1Char('/')) ? mp : mp + QLatin1Char('/')))
            && mp.size() > best) {
            best = int(mp.size());
            type = m.second;
        }
    }
    static const QStringList slow{ QStringLiteral("fuse.gvfsd-fuse"), QStringLiteral("fuse.sshfs"),
                                   QStringLiteral("fuse.rclone"), QStringLiteral("fuse.jmtpfs"),
                                   QStringLiteral("fuse.simple-mtpfs"), QStringLiteral("fuse.ifuse"),
                                   QStringLiteral("nfs"), QStringLiteral("nfs4"), QStringLiteral("cifs"),
                                   QStringLiteral("smb3"), QStringLiteral("davfs"), QStringLiteral("fuse.davfs2"),
                                   QStringLiteral("9p") };
    return slow.contains(type);
}

void FsHelper::setVolumeNames(const QHash<QString, QString> &names)
{
    s_volumeNames = names;
}

QString FsHelper::displayName(const QString &path) const
{
    if (const auto it = s_volumeNames.constFind(path); it != s_volumeNames.cend())
        return it.value();
    if (isTrashPath(path))
        return QStringLiteral("Trash");
    if (path == QDir::homePath())
        return QStringLiteral("Home");
    if (path == QLatin1String("/"))
        return QStringLiteral("Computer");
    return QFileInfo(path).fileName();
}

QVariantList FsHelper::crumbs(const QString &path) const
{
    QVariantList out;
    if (path.isEmpty())
        return out;
    if (isTrashPath(path)) {
        out.append(QVariantMap{{"name", "Trash"}, {"path", "trash:///"}, {"kind", "trash"}});
        return out;
    }
    // Inside a folder that's in the trash: show it as Trash > folder > ...
    for (const QString &td : trashDirs()) {
        const QString files = td + QStringLiteral("/files/");
        if (path.startsWith(files)) {
            out.append(QVariantMap{{"name", "Trash"}, {"path", "trash:///"}, {"kind", "trash"}});
            QString acc = td + QStringLiteral("/files");
            for (const QString &part : path.mid(files.size()).split(QLatin1Char('/'), Qt::SkipEmptyParts)) {
                acc += QLatin1Char('/') + part;
                out.append(QVariantMap{{"name", part}, {"path", acc}, {"kind", "folder"}});
            }
            return out;
        }
    }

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
    // Phones and shares (GVfs): start at the device, named as in the sidebar.
    for (auto it = s_volumeNames.cbegin(); it != s_volumeNames.cend(); ++it) {
        const QString &root = it.key();
        if (root.size() > base.size() && (path == root || path.startsWith(root + QLatin1Char('/')))) {
            base = root;
            baseName = it.value();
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
    if (isTrashPath(p))
        return QStringLiteral("trash:///");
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
    if (isTrashPath(path))
        return QStringLiteral("trash:///");
    // The top of a trashed folder goes back to the Trash view.
    for (const QString &td : trashDirs()) {
        const QString files = td + QStringLiteral("/files");
        if (path.startsWith(files + QLatin1Char('/')) && path.lastIndexOf(QLatin1Char('/')) == files.size())
            return QStringLiteral("trash:///");
    }
    if (path.isEmpty() || path == QLatin1String("/"))
        return QStringLiteral("/");
    const int slash = path.lastIndexOf(QLatin1Char('/'));
    return slash <= 0 ? QStringLiteral("/") : path.left(slash);
}

void FsHelper::openPathStatic(const QString &path)
{
    QDesktopServices::openUrl(QUrl::fromLocalFile(path));
}

QString FsHelper::thumbUrl(const QString &path, qint64 mtime, int radiusPercent) const
{
    return QStringLiteral("image://thumb/%1/%2/").arg(radiusPercent).arg(mtime)
           + QString::fromLatin1(QUrl::toPercentEncoding(path));
}

int FsHelper::keyboardModifiers() const
{
    return int(QGuiApplication::queryKeyboardModifiers());
}

QString FsHelper::dragIconUrl(const QStringList &paths, const QString &glyph, const QString &color) const
{
    if (paths.isEmpty())
        return {};
    return QStringLiteral("image://dragicon/%1/%2/%3/").arg(paths.size())
               .arg(glyph.isEmpty() ? 0 : glyph.toUcs4().value(0), 0, 16)
               .arg(QString(color).remove(QLatin1Char('#')))
           + QString::fromLatin1(QUrl::toPercentEncoding(paths.first()));
}
