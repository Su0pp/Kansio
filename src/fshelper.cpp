#include "fshelper.h"
#include "recent.h"
#include "showinfolder.h"
#include <QMutex>

#include <QClipboard>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFontMetricsF>
#include <QHash>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QLocale>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QUrl>
#include <QSaveFile>
#include <QImageReader>
#include <QRegularExpression>
#include <QSet>
#include <QTextBlock>
#include <QAbstractTextDocumentLayout>
#include <QTextLayout>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextDocumentFragment>
#include <QTextList>
#include <QTextTable>

#include <algorithm>
#include <cmath>
#include <dirent.h>
#include <numeric>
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
    if (Recent::enabled())
        out.append(QVariantMap{{"name", "Recent"}, {"path", "recent:///"}, {"kind", "recent"}});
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

namespace {

struct Mount {
    QString path, type;
};

// What's mounted where, from one read of the kernel's list. QStorageInfo::mountedVolumes()
// reads that list again for every entry in it, and asks each one how full it is, which
// waits for network shares that have gone away.
QList<Mount> readMounts()
{
    QList<Mount> out;
    QFile f(QStringLiteral("/proc/self/mounts"));
    if (!f.open(QIODevice::ReadOnly))
        return out;
    for (const QByteArray &line : f.readAll().split('\n')) {
        const QList<QByteArray> p = line.split(' ');
        if (p.size() < 3)
            continue;
        QByteArray path;
        for (qsizetype i = 0; i < p[1].size(); ++i) {
            bool ok = false;
            const int code = p[1][i] == '\\' ? p[1].mid(i + 1, 3).toInt(&ok, 8) : 0; // \040 is a space
            path += ok ? char(code) : p[1][i];
            i += ok ? 3 : 0;
        }
        out.append({QFile::decodeName(path), QString::fromLatin1(p[2])});
    }
    return out;
}

} // namespace

QVariantList FsHelper::drives() const
{
    QVariantList out;
    QSet<QString> seen;
    for (const Mount &m : readMounts()) {
        const QString &root = m.path;
        const bool isRoot = root == QLatin1String("/");
        const bool removable = root.startsWith(QLatin1String("/run/media/"))
            || root.startsWith(QLatin1String("/media/")) || root.startsWith(QLatin1String("/mnt/"));
        // autofs: only a promise to mount something there; looking would do it
        if ((!isRoot && !removable) || m.type == QLatin1String("autofs") || seen.contains(root))
            continue;
        seen.insert(root);
        const QStorageInfo v(root);
        if (!v.isValid() || !v.isReady())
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
    // Nobody's trash is on these.
    static const QSet<QString> none{
        QStringLiteral("proc"), QStringLiteral("sysfs"), QStringLiteral("devtmpfs"), QStringLiteral("devpts"),
        QStringLiteral("cgroup"), QStringLiteral("cgroup2"), QStringLiteral("securityfs"), QStringLiteral("efivarfs"),
        QStringLiteral("debugfs"), QStringLiteral("tracefs"), QStringLiteral("configfs"), QStringLiteral("fusectl"),
        QStringLiteral("pstore"), QStringLiteral("bpf"), QStringLiteral("mqueue"), QStringLiteral("hugetlbfs"),
        QStringLiteral("binfmt_misc"), QStringLiteral("autofs"), QStringLiteral("ramfs"), QStringLiteral("nsfs"),
        QStringLiteral("squashfs"), QStringLiteral("rpc_pipefs"), QStringLiteral("fuse.portal")};
    for (const Mount &m : readMounts()) {
        if (none.contains(m.type))
            continue;
        QString root = m.path;
        if (root.endsWith(QLatin1Char('/')))
            root.chop(1);
        for (const QString &cand : {root + QStringLiteral("/.Trash-") + uid,
                                    root + QStringLiteral("/.Trash/") + uid}) {
            // Never through links: a prepared USB stick could pass off your own folders as its
            // trash, for emptying it to delete.
            if (QFileInfo(cand).isSymLink() || QFileInfo(cand + QStringLiteral("/files")).isSymLink()
                || QFileInfo(cand + QStringLiteral("/info")).isSymLink())
                continue;
            if (QFileInfo(cand + QStringLiteral("/files")).isDir() && !out.contains(cand))
                out << cand;
        }
    }
    return out;
}

int FsHelper::trashCount() const
{
    int n = 0;
    for (const QString &d : trashDirs()) {
        DIR *dir = ::opendir(QFile::encodeName(d + QStringLiteral("/info")).constData());
        while (const dirent *e = dir ? ::readdir(dir) : nullptr)
            n += QByteArrayView(e->d_name).endsWith(".trashinfo");
        if (dir)
            ::closedir(dir);
    }
    return n;
}

QStringList FsHelper::listNames(const QString &dir) const
{
    return QDir(dir).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
}

bool FsHelper::isDir(const QString &path) const
{
    if (isVirtualPath(path))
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
    if (isRecentPath(path))
        return QStringLiteral("Recent");
    if (path == QLatin1String("/"))
        return QStringLiteral("/");
    return QFileInfo(path).fileName();
}

static QHash<QString, QString> s_volumeNames;

bool FsHelper::hasProgram(const QString &name) const
{
    return !QStandardPaths::findExecutable(name).isEmpty();
}

bool FsHelper::isSlowFs(const QString &path)
{
    // The list is read at most every two seconds; the longest mount point wins.
    static QMutex mutex;
    static QList<Mount> mounts;
    static qint64 readAt = 0;
    QMutexLocker lock(&mutex);
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (now - readAt > 2000) {
        readAt = now;
        mounts = readMounts();
    }
    QString type;
    int best = -1;
    for (const Mount &m : std::as_const(mounts)) {
        const QString &mp = m.path;
        if ((path == mp || path.startsWith(mp.endsWith(QLatin1Char('/')) ? mp : mp + QLatin1Char('/')))
            && mp.size() > best) {
            best = int(mp.size());
            type = m.type;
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
    if (isRecentPath(path))
        return QStringLiteral("Recent");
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
    if (isRecentPath(path)) {
        out.append(QVariantMap{{"name", "Recent"}, {"path", "recent:///"}, {"kind", "recent"}});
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
    if (msecs == 0) // a link that leads nowhere
        return QStringLiteral("—");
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
    if (msecs == 0) // a link that leads nowhere
        return QStringLiteral("—");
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
    if (isRecentPath(p))
        return QStringLiteral("recent:///");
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
    if (isRecentPath(path))
        return QStringLiteral("recent:///");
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

// Natural, case-insensitive compare ("file2" < "file10") that doesn't depend on
// the locale (QCollator's numeric mode silently stops working under LANG=C).
namespace {

// Sorting a big folder asks these millions of times, and nearly always about ASCII.
inline bool isDigit(QChar c)
{
    const char16_t u = c.unicode();
    return u < 128 ? u >= u'0' && u <= u'9' : c.isDigit();
}
inline char16_t folded(QChar c)
{
    const char16_t u = c.unicode();
    return u < 128 ? (u >= u'A' && u <= u'Z' ? char16_t(u + 32) : u) : c.toCaseFolded().unicode();
}

} // namespace

int FsHelper::naturalCompare(const QString &sa, const QString &sb)
{
    const QStringView a(sa), b(sb);
    const qsizetype na = a.size(), nb = b.size();
    qsizetype i = 0, j = 0;
    while (i < na && j < nb) {
        const QChar ca = a.at(i), cb = b.at(j);
        if (isDigit(ca) && isDigit(cb)) {
            // Compare whole digit runs as numbers: skip leading zeros, then length, then digits.
            qsizetype si = i, sj = j;
            while (si < na && a.at(si) == QLatin1Char('0')) ++si;
            while (sj < nb && b.at(sj) == QLatin1Char('0')) ++sj;
            qsizetype ei = si, ej = sj;
            while (ei < na && isDigit(a.at(ei))) ++ei;
            while (ej < nb && isDigit(b.at(ej))) ++ej;
            const qsizetype la = ei - si, lb = ej - sj;
            if (la != lb)
                return la < lb ? -1 : 1;
            for (qsizetype k = 0; k < la; ++k) {
                const QChar x = a.at(si + k), y = b.at(sj + k);
                if (x != y)
                    return x < y ? -1 : 1;
            }
            i = ei;
            j = ej;
            continue;
        }
        const char16_t fa = folded(ca), fb = folded(cb);
        if (fa != fb)
            return fa < fb ? -1 : 1;
        ++i;
        ++j;
    }
    if (i < na) return 1;
    if (j < nb) return -1;
    return 0;
}

namespace {

// README-style HTML (centred headers, <img> with a width, badges in <a>, <br>, tables of
// screenshots) turned into the Markdown it stands for. Qt's Markdown reader loses track
// after a tag that's never closed (<br>, <img>) and drops the rest of the text, so none of
// it reaches it as HTML. Code blocks and `code spans` are left exactly as they are.
QString htmlToMarkdown(const QString &markdown)
{
    static const QRegularExpression comment(QStringLiteral("<!--.*?-->"), QRegularExpression::DotMatchesEverythingOption);
    static const QRegularExpression heading(QStringLiteral("^\\s*<h([1-6])\\b[^>]*>(.*?)</h\\1>\\s*$"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression img(QStringLiteral("<img\\b([^>]*)/?>"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression attr(QStringLiteral("\\b(src|alt|width|title)\\s*=\\s*(\"([^\"]*)\"|'([^']*)'|([^\\s>]+))"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression link(QStringLiteral("<a\\b[^>]*\\bhref\\s*=\\s*[\"']([^\"']*)[\"'][^>]*>(.*?)</a>"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression bold(QStringLiteral("<(b|strong)\\b[^>]*>(.*?)</\\1>"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression ital(QStringLiteral("<(i|em)\\b[^>]*>(.*?)</\\1>"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression code(QStringLiteral("<(code|kbd|samp)\\b[^>]*>(.*?)</\\1>"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression br(QStringLiteral("<br\\s*/?>"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression anyTag(QStringLiteral("</?[a-zA-Z][a-zA-Z0-9-]*(\\s[^<>]*)?/?>"));

    // Qt leaves out a picture without alt text, so it gets one (which isn't shown).
    const QString noAlt = QStringLiteral("image");
    auto named = [&](QString t) { return t.replace(QLatin1String("![]("), QLatin1String("![") + noAlt + QLatin1String("](")); };

    auto convertText = [&](QString t) {
        // <img> → ![alt](src "kansio:width=N")
        for (int guard = 0; guard < 200; ++guard) {
            const auto m = img.match(t);
            if (!m.hasMatch())
                break;
            QString src, alt, width;
            auto it = attr.globalMatch(m.captured(1));
            while (it.hasNext()) {
                const auto a = it.next();
                const QString v = !a.captured(3).isNull() ? a.captured(3) : !a.captured(4).isNull() ? a.captured(4) : a.captured(5);
                const QString k = a.captured(1).toLower();
                if (k == QLatin1String("src")) src = v;
                else if (k == QLatin1String("alt")) alt = v;
                else if (k == QLatin1String("width")) width = v;
            }
            alt.remove(QLatin1Char('[')).remove(QLatin1Char(']'));
            if (alt.isEmpty())
                alt = noAlt;
            QString md;
            if (!src.isEmpty()) {
                md = QStringLiteral("![%1](<%2>").arg(alt, src);
                if (width.toInt() > 0)
                    md += QStringLiteral(" \"kansio:width=%1\"").arg(width.toInt());
                md += QLatin1Char(')');
            }
            t.replace(m.capturedStart(), m.capturedLength(), md);
        }
        for (int guard = 0; guard < 200; ++guard) {
            const auto m = link.match(t);
            if (!m.hasMatch())
                break;
            t.replace(m.capturedStart(), m.capturedLength(), QStringLiteral("[%1](<%2>)").arg(m.captured(2), m.captured(1)));
        }
        t.replace(bold, QStringLiteral("**\\2**"));
        t.replace(ital, QStringLiteral("*\\2*"));
        t.replace(code, QStringLiteral("`\\2`"));
        t.replace(br, QStringLiteral("\\\n")); // a backslash at the end of a line: a line break
        t.remove(anyTag);
        return named(t);
    };
    // Outside `code spans` only
    auto outsideCode = [](const QString &line, auto &&change) {
        QString result;
        const QStringList parts = line.split(QLatin1Char('`'));
        for (int i = 0; i < parts.size(); ++i) {
            if (i)
                result += QLatin1Char('`');
            result += (i % 2 == 0 && (parts.size() % 2 == 1 || i < parts.size() - 1)) ? change(parts.at(i)) : parts.at(i);
        }
        return result;
    };

    // align="center" (the usual README header) is kept: lines inside such an element get
    // an invisible mark that centres their paragraph later.
    static const QRegularExpression centerOpen(QStringLiteral("<(p|div|h[1-6]|table)\\b[^>]*\\balign\\s*=\\s*[\"']?center"),
                                               QRegularExpression::CaseInsensitiveOption);
    const QString mark(QChar(0x2063));
    QString centerTag;

    const QString src = QString(markdown).remove(comment);
    QStringList out;
    bool inFence = false;
    QString fence;
    for (const QString &line : src.split(QLatin1Char('\n'))) {
        const QString t = line.trimmed();
        if (!inFence && (t.startsWith(QLatin1String("```")) || t.startsWith(QLatin1String("~~~")))) {
            inFence = true;
            fence = t.left(3);
            out << line;
            continue;
        }
        if (inFence) {
            if (t.startsWith(fence))
                inFence = false;
            out << line;
            continue;
        }
        if (!line.contains(QLatin1Char('<'))) {
            const QString l = line.contains(QLatin1String("![](")) ? outsideCode(line, named) : line;
            out << (!centerTag.isEmpty() && !t.isEmpty() ? mark + l.trimmed() : l);
            continue;
        }
        if (centerTag.isEmpty()) {
            const auto c = centerOpen.match(line);
            if (c.hasMatch())
                centerTag = c.captured(1).toLower();
        }
        const bool centered = !centerTag.isEmpty();
        if (centered && line.contains(QStringLiteral("</") + centerTag, Qt::CaseInsensitive))
            centerTag.clear();
        const auto h = heading.match(line);
        if (h.hasMatch()) {
            out << QString(h.captured(1).toInt(), QLatin1Char('#')) + QLatin1Char(' ') + (centered ? mark : QString())
                       + convertText(h.captured(2)).trimmed();
            continue;
        }
        const QString result = outsideCode(line, convertText);
        // A line that held only tags is now blank: keeps paragraphs apart, as the tags did.
        out << (result.trimmed().isEmpty() ? QString() : centered ? mark + result.trimmed() : result);
    }
    return out.join(QLatin1Char('\n'));
}

// The room a centred row of pictures needs on top of the pictures (see markdownHtml).
// What stands in the text for a picture; the picture's path comes after it.
const QLatin1String blankPicture("qrc:/qt/qml/Kansio/data/blank.png#");

constexpr int rowPadding = 4, rowSpacing = 4;
double rowWidth(double pictures, int count)
{
    return pictures + count * 2 * rowPadding + (count + 1) * rowSpacing;
}
constexpr int cellPadding = 6, cellBorder = 1;
constexpr int tableFrame = 4; // what Qt adds around a table, whatever the number of columns

void setPictureWidth(QTextImageFormat &img, double w)
{
    if (img.width() > 0)
        img.setHeight(w * img.height() / img.width());
    img.setWidth(w);
}

// How wide each column of a table with pictures may be for all of them to fit side by side.
// Columns that need less than an equal share keep what they need, and the others share the rest.
QList<double> columnWidths(QTextTable *table, double width)
{
    const int columns = table->columns();
    QFont font = QGuiApplication::font();
    font.setPixelSize(14);
    const QFontMetricsF metrics(font);
    QList<double> wanted(columns, 0);
    bool pictures = false;
    for (int row = 0; row < table->rows(); ++row) {
        for (int col = 0; col < columns; ++col) {
            const QTextTableCell cell = table->cellAt(row, col);
            for (auto f = cell.begin(); !f.atEnd(); ++f) {
                const QTextBlock b = f.currentBlock();
                const bool centred = b.blockFormat().alignment() & Qt::AlignHCenter;
                double words = 0;
                for (auto it = b.begin(); !it.atEnd(); ++it) {
                    const QTextCharFormat cf = it.fragment().charFormat();
                    if (cf.isImageFormat()) {
                        const double w = cf.toImageFormat().width();
                        wanted[col] = std::max(wanted.at(col), centred ? rowWidth(w, 1) : w);
                        pictures = true;
                    } else {
                        words += metrics.horizontalAdvance(it.fragment().text()) * 1.1; // some may be bold
                    }
                }
                wanted[col] = std::max(wanted.at(col), words);
            }
        }
    }
    if (!pictures)
        return {};
    double left = std::max(1.0, width - columns * 2 * cellPadding - (columns + 1) * cellBorder - tableFrame);
    QList<int> order(columns);
    std::iota(order.begin(), order.end(), 0);
    std::sort(order.begin(), order.end(), [&](int a, int b) { return wanted.at(a) < wanted.at(b); });
    for (int i = 0; i < columns; ++i) {
        double &w = wanted[order.at(i)];
        w = std::min(w, std::floor(left / (columns - i)));
        left -= w;
    }
    return wanted;
}

} // namespace

QString FsHelper::markdownHtml(const QString &markdown, const QString &filePath, const QString &textColor,
                               const QString &linkColor, const QString &codeBackground,
                               const QString &mutedColor, int maxImageWidth) const
{
    QTextDocument doc;
    doc.setMarkdown(htmlToMarkdown(markdown));
    // Centre what was inside align="center", and drop the marks.
    for (QTextCursor c = doc.find(QString(QChar(0x2063))); !c.isNull(); c = doc.find(QString(QChar(0x2063)), c)) {
        QTextBlockFormat bf = c.blockFormat();
        bf.setAlignment(Qt::AlignHCenter);
        c.setBlockFormat(bf);
        c.removeSelectedText();
    }
    const QDir dir = QFileInfo(filePath).absoluteDir();
    const QColor text(textColor), link(linkColor), codeBg(codeBackground), muted(mutedColor);

    // Images: local ones by full path (so they show), anything remote replaced by its alt
    // text. A preview shouldn't tell a server that the file was opened.
    QList<std::pair<int, int>> remote; // position, length
    for (QTextBlock b = doc.begin(); b.isValid(); b = b.next()) {
        for (auto it = b.begin(); !it.atEnd(); ++it) {
            const QTextFragment f = it.fragment();
            const QTextCharFormat cf = f.charFormat();
            if (!cf.isImageFormat())
                continue;
            QTextImageFormat img = cf.toImageFormat();
            const QString name = img.name();
            const QUrl url(name);
            if (url.scheme().isEmpty() || url.isLocalFile()) {
                const QString local = url.isLocalFile() ? url.toLocalFile()
                                                        : dir.absoluteFilePath(QUrl::fromPercentEncoding(name.toUtf8()));
                if (QFileInfo::exists(local)) {
                    img.setName(blankPicture + QString::fromLatin1(QUrl::toPercentEncoding(local)));
                    // Keep big screenshots inside the preview's width.
                    QSize natural = QImageReader(local).size();
                    // A width the README asked for (<img width="112">), else the image's own.
                    const QString title = img.stringProperty(QTextFormat::ImageTitle);
                    const int asked = title.startsWith(QLatin1String("kansio:width="))
                        ? title.mid(13).toInt() : 0;
                    if (asked > 0) {
                        img.clearProperty(QTextFormat::ImageTitle);
                        if (!natural.isValid() || natural.isEmpty())
                            natural = QSize(asked, asked);
                    }
                    double w = asked > 0 ? asked : img.width() > 0 ? img.width() : natural.width();
                    if (maxImageWidth > 0 && w > maxImageWidth)
                        w = maxImageWidth;
                    if (natural.isValid() && natural.width() > 0 && w > 0) {
                        img.setWidth(w);
                        img.setHeight(w * natural.height() / natural.width());
                    }
                    QTextCursor c(&doc);
                    c.setPosition(f.position());
                    c.setPosition(f.position() + f.length(), QTextCursor::KeepAnchor);
                    c.setCharFormat(img);
                    continue;
                }
            }
            remote.append({ f.position(), f.length() });
        }
    }
    for (auto it = remote.crbegin(); it != remote.crend(); ++it) {
        QTextCursor c(&doc);
        c.setPosition(it->first);
        c.setPosition(it->first + it->second, QTextCursor::KeepAnchor);
        c.removeSelectedText();
    }
    // Pictures in a table share its width, and so does a centred one with what is around it.
    QHash<QTextTable *, QList<double>> columns;
    auto roomFor = [&](const QTextBlock &b) -> double {
        QTextTable *t = QTextCursor(b).currentTable();
        if (!t)
            return maxImageWidth;
        if (!columns.contains(t))
            columns.insert(t, columnWidths(t, maxImageWidth));
        return columns.value(t).value(t->cellAt(b.position()).column(), maxImageWidth);
    };
    for (QTextBlock b = doc.begin(); maxImageWidth > 0 && b.isValid(); b = b.next()) {
        QList<std::pair<int, QTextImageFormat>> pictures;
        for (auto it = b.begin(); !it.atEnd(); ++it)
            for (int i = 0; it.fragment().charFormat().isImageFormat() && i < it.fragment().length(); ++i)
                pictures.append({ it.fragment().position() + i, it.fragment().charFormat().toImageFormat() });
        if (pictures.isEmpty())
            continue;
        double room = roomFor(b);
        if (b.blockFormat().alignment() & Qt::AlignHCenter)
            room -= rowWidth(0, 1);
        for (auto &[position, img] : pictures) {
            if (img.width() <= room)
                continue;
            setPictureWidth(img, std::max(1.0, room));
            QTextCursor c(&doc);
            c.setPosition(position);
            c.setPosition(position + 1, QTextCursor::KeepAnchor);
            c.setCharFormat(img);
        }
    }
    // Lines that held nothing but those (a row of badges) go too.
    if (!remote.isEmpty()) {
        for (QTextBlock b = doc.begin(); b.isValid();) {
            const QTextBlock next = b.next();
            bool hasImage = false;
            for (auto it = b.begin(); !it.atEnd() && !hasImage; ++it)
                hasImage = it.fragment().charFormat().isImageFormat();
            if (b.text().trimmed().isEmpty() && !hasImage && next.isValid() && b.blockFormat().headingLevel() == 0
                && !b.blockFormat().hasProperty(QTextFormat::BlockCodeFence)) {
                QTextCursor c(b);
                c.movePosition(QTextCursor::NextBlock, QTextCursor::KeepAnchor);
                c.removeSelectedText();
            }
            b = next;
        }
    }

    // Some Qt versions keep a fenced code block's format going for the lines after it
    // when it sits inside a list item. Undo that for anything that isn't really code.
    QSet<QString> codeLines;
    {
        bool inFence = false;
        QString fence;
        for (const QString &line : markdown.split(QLatin1Char('\n'))) {
            const QString t = line.trimmed();
            if (!inFence && (t.startsWith(QLatin1String("```")) || t.startsWith(QLatin1String("~~~")))) {
                inFence = true;
                fence = t.left(3);
            } else if (inFence && t.startsWith(fence)) {
                inFence = false;
            } else if (inFence) {
                codeLines.insert(t);
            }
        }
    }
    // Likewise a paragraph that continues a list item can come back as an item of its own.
    // Real items start on a line with a marker ("1.", "-", "*", "+").
    QStringList itemStarts;
    {
        static const QRegularExpression item(QStringLiteral("^\\s*(?:\\d+[.)]|[-*+])\\s+(?:\\[[ xX]\\]\\s+)?(.*)$"));
        static const QRegularExpression marks(QStringLiteral("[`*_\\[\\]]"));
        for (const QString &line : markdown.split(QLatin1Char('\n'))) {
            const auto m = item.match(line);
            if (m.hasMatch())
                itemStarts << m.captured(1).remove(marks).left(12).trimmed();
        }
    }
    auto isItemStart = [&](const QString &text) {
        const QString t = text.trimmed();
        for (const QString &s : std::as_const(itemStarts))
            if (!s.isEmpty() && t.startsWith(s.left(std::min<qsizetype>(s.size(), t.size()))))
                return true;
        return false;
    };
    for (QTextBlock b = doc.begin(); b.isValid(); b = b.next()) {
        QTextBlockFormat bf = b.blockFormat();
        if (!bf.hasProperty(QTextFormat::BlockCodeFence) || codeLines.contains(b.text().trimmed()))
            continue;
        bf.clearProperty(QTextFormat::BlockCodeFence);
        bf.clearProperty(QTextFormat::BlockCodeLanguage);
        bf.setNonBreakableLines(false);
        QTextCursor c(b);
        c.setBlockFormat(bf);
        for (auto it = b.begin(); !it.atEnd(); ++it) {
            const QTextFragment f = it.fragment();
            QTextCharFormat cf = f.charFormat();
            cf.clearProperty(QTextFormat::FontFixedPitch);
            cf.clearProperty(QTextFormat::FontFamilies);
            QTextCursor fc(&doc);
            fc.setPosition(f.position());
            fc.setPosition(f.position() + f.length(), QTextCursor::KeepAnchor);
            fc.setCharFormat(cf);
        }
    }

    for (QTextBlock b = doc.begin(); b.isValid(); b = b.next()) {
        QTextList *list = b.textList();
        if (!list || b.blockFormat().hasProperty(QTextFormat::BlockCodeFence) || isItemStart(b.text())
            || codeLines.contains(b.text().trimmed()))
            continue;
        const int indent = list->format().indent();
        list->remove(b);
        QTextBlockFormat bf = b.blockFormat();
        bf.setIndent(indent);
        QTextCursor(b).setBlockFormat(bf);
    }

    // Centred rows of pictures (the screenshots at the top of a README): Qt Quick draws
    // images at the left edge of a centred line, so each row goes into a borderless table,
    // which it does centre. What doesn't fit in the row goes into the next one.
    constexpr int imageRowProperty = QTextFormat::UserProperty + 1;
    for (QTextBlock b = doc.begin(); b.isValid();) {
        const QTextBlock next = b.next();
        if (!(b.blockFormat().alignment() & Qt::AlignHCenter) || b.textList() || b.blockFormat().headingLevel() > 0) {
            b = next;
            continue;
        }
        QList<QTextImageFormat> images;
        bool onlyImages = true;
        for (auto it = b.begin(); !it.atEnd() && onlyImages; ++it) {
            const QTextFragment f = it.fragment();
            if (f.charFormat().isImageFormat()) {
                for (int i = 0; i < f.length(); ++i)
                    images << f.charFormat().toImageFormat();
            } else if (!f.text().trimmed().isEmpty() && f.text().trimmed() != QString(QChar(QChar::Nbsp))) {
                onlyImages = false;
            }
        }
        if (onlyImages && !images.isEmpty()) {
            const double room = roomFor(b);
            QTextCursor c(b);
            c.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
            c.removeSelectedText();
            QTextTableFormat tf;
            tf.setAlignment(Qt::AlignHCenter);
            tf.setBorder(0);
            tf.setBorderStyle(QTextFrameFormat::BorderStyle_None);
            tf.setCellPadding(rowPadding);
            tf.setCellSpacing(rowSpacing);
            tf.setTopMargin(4);
            tf.setBottomMargin(8);
            tf.setProperty(imageRowProperty, true);
            while (!images.isEmpty()) {
                int count = 1;
                double wide = images.first().width();
                while (count < images.size() && (room <= 0 || rowWidth(wide + images.at(count).width(), count + 1) <= room))
                    wide += images.at(count++).width();
                QTextTable *t = c.insertTable(1, count, tf);
                for (int i = 0; i < count; ++i)
                    t->cellAt(0, i).firstCursorPosition().insertImage(images.takeFirst());
                c = t->lastCursorPosition();
                c.movePosition(QTextCursor::NextBlock); // the line after the table
            }
        }
        b = next;
    }

    // Spacing and colours, block by block
    for (QTextBlock b = doc.begin(); b.isValid(); b = b.next()) {
        QTextCursor c(b);
        QTextBlockFormat bf = b.blockFormat();
        const int level = bf.headingLevel();
        const bool code = bf.hasProperty(QTextFormat::BlockCodeFence) || bf.nonBreakableLines();
        if (level > 0) {
            bf.setTopMargin(level <= 2 ? 22 : 16);
            bf.setBottomMargin(level == 1 ? 10 : 6);
        } else if (code) {
            // A code block inside a list item isn't an item of its own (Qt would number it).
            if (QTextList *list = b.textList()) {
                const int indent = list->format().indent();
                list->remove(b);
                bf = b.blockFormat();
                bf.setIndent(indent);
            }
            bf.setBackground(codeBg);
            bf.setLeftMargin(12);
            bf.setRightMargin(12);
            // One box per block: no gaps between its lines.
            auto isCode = [](const QTextBlock &x) {
                return x.isValid() && (x.blockFormat().hasProperty(QTextFormat::BlockCodeFence) || x.blockFormat().nonBreakableLines());
            };
            bf.setTopMargin(isCode(b.previous()) ? 0 : 10);
            bf.setBottomMargin(isCode(b.next()) ? 0 : 10);
        } else if (b.textList()) {
            bf.setBottomMargin(3);
        } else if (bf.hasProperty(QTextFormat::BlockQuoteLevel) && bf.intProperty(QTextFormat::BlockQuoteLevel) > 0) {
            bf.setBottomMargin(8);
        } else {
            bf.setBottomMargin(10);
        }
        // Room between lines of text, but not a gap as tall as a part of a picture.
        bool picture = false;
        for (auto it = b.begin(); !it.atEnd(); ++it)
            picture = picture || (it.fragment().charFormat().isImageFormat() && it.fragment().charFormat().toImageFormat().height() > 24);
        bf.setLineHeight(code || picture ? 100 : 125, QTextBlockFormat::ProportionalHeight);
        c.setBlockFormat(bf);

        const bool quote = bf.intProperty(QTextFormat::BlockQuoteLevel) > 0;
        for (auto it = b.begin(); !it.atEnd(); ++it) {
            const QTextFragment f = it.fragment();
            QTextCharFormat cf = f.charFormat();
            if (cf.isImageFormat())
                continue;
            if (cf.isAnchor()) {
                cf.setForeground(link);
                cf.setFontUnderline(false);
            } else if (quote) {
                cf.setForeground(muted);
            } else {
                cf.setForeground(text);
            }
            if (cf.fontFixedPitch() && !code)
                cf.setBackground(codeBg);
            QTextCursor fc(&doc);
            fc.setPosition(f.position());
            fc.setPosition(f.position() + f.length(), QTextCursor::KeepAnchor);
            fc.setCharFormat(cf);
        }
    }
    // Tables: a little room in the cells
    for (QTextFrame *fr : doc.rootFrame()->childFrames()) {
        if (auto *t = qobject_cast<QTextTable *>(fr)) {
            QTextTableFormat tf = t->format();
            if (tf.boolProperty(imageRowProperty))
                continue;
            tf.setCellPadding(cellPadding);
            tf.setCellSpacing(0);
            tf.setBorderCollapse(true);
            tf.setBorder(cellBorder);
            tf.setBorderBrush(muted);
            tf.setBorderStyle(QTextFrameFormat::BorderStyle_Solid);
            tf.setBottomMargin(10);
            t->setFormat(tf);
        }
    }
    return doc.toHtml();
}

void FsHelper::drawWhole(QQuickItem *item) const
{
    if (item)
        item->setFlag(QQuickItem::ItemObservesViewport, false);
}

QVariantList FsHelper::textPictures(QQuickTextDocument *document) const
{
    QVariantList out;
    QTextDocument *doc = document ? document->textDocument() : nullptr;
    if (!doc)
        return out;
    for (QTextBlock b = doc->begin(); b.isValid(); b = b.next()) {
        for (auto it = b.begin(); !it.atEnd(); ++it) {
            const QTextFragment f = it.fragment();
            const QTextImageFormat img = f.charFormat().toImageFormat();
            if (!f.charFormat().isImageFormat() || !img.name().startsWith(blankPicture))
                continue;
            const QPointF origin = doc->documentLayout()->blockBoundingRect(b).topLeft();
            const QString path = QUrl::fromPercentEncoding(img.name().mid(blankPicture.size()).toLatin1());
            for (int i = 0; i < f.length(); ++i) {
                const int at = f.position() + i - b.position();
                const QTextLine line = b.layout()->lineForTextPosition(at);
                if (!line.isValid())
                    continue;
                // A picture stands on the line's baseline.
                out << QVariantMap{{QStringLiteral("x"), origin.x() + line.cursorToX(at)},
                                   {QStringLiteral("y"), origin.y() + line.y() + line.ascent() - img.height()},
                                   {QStringLiteral("width"), img.width()},
                                   {QStringLiteral("height"), img.height()},
                                   {QStringLiteral("source"), QUrl::fromLocalFile(path)}};
            }
        }
    }
    return out;
}

QString FsHelper::urlHost(const QString &url) const
{
    return QUrl(url).host();
}

QStringList FsHelper::completeDir(const QString &partial, int max) const
{
    const int slash = partial.lastIndexOf(QLatin1Char('/'));
    if (slash < 0)
        return {};
    const QString dir = slash == 0 ? QStringLiteral("/") : partial.left(slash);
    const QString prefix = partial.mid(slash + 1);
    QDir::Filters f = QDir::Dirs | QDir::NoDotAndDotDot;
    if (prefix.startsWith(QLatin1Char('.')))
        f |= QDir::Hidden;
    QStringList names = QDir(dir).entryList(f);
    names.erase(std::remove_if(names.begin(), names.end(), [&](const QString &n) {
        return !n.startsWith(prefix, Qt::CaseInsensitive) || n == prefix;
    }), names.end());
    std::sort(names.begin(), names.end(), [](const QString &a, const QString &b) { return naturalCompare(a, b) < 0; });
    QStringList out;
    for (const QString &n : std::as_const(names)) {
        if (out.size() >= max)
            break;
        out << (dir == QLatin1String("/") ? QLatin1Char('/') + n : dir + QLatin1Char('/') + n);
    }
    return out;
}

void FsHelper::removeRecent(const QStringList &paths) { Recent::remove(paths); }
void FsHelper::renameRecent(const QString &from, const QString &to) { Recent::rename(from, to); }
void FsHelper::clearRecent() { Recent::clear(); }
bool FsHelper::showsInFolder() const { return ShowInFolder::isEnabled(); }
bool FsHelper::setShowsInFolder(bool on) { return ShowInFolder::setEnabled(on); }
