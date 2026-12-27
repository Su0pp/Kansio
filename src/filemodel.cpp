#include "filemodel.h"
#include "fshelper.h"
#include "recent.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QDate>
#include <QElapsedTimer>
#include <QHash>
#include <QLocale>
#include <QRegularExpression>
#include <QMimeDatabase>
#include "apps.h"
#include <QUrl>
#include <QtConcurrent/QtConcurrentRun>
#include <algorithm>
#include <dirent.h>
#include <fcntl.h>
#include <memory>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace {

int naturalCompare(const QString &a, const QString &b) { return FsHelper::naturalCompare(a, b); }

struct DirCloser {
    void operator()(DIR *d) const { ::closedir(d); }
};
using DirHandle = std::unique_ptr<DIR, DirCloser>;

// Cheap count of non-hidden entries, capped so huge folders stay fast.
int countChildren(const DirHandle &dir)
{
    int n = 0;
    while (const dirent *d = dir && n < 10000 ? ::readdir(dir.get()) : nullptr)
        if (d->d_name[0] != '.')
            ++n;
    return n;
}
int countChildren(const QString &path)
{
    return countChildren(DirHandle(::opendir(QFile::encodeName(path).constData())));
}

DirListing listTrash(int generation)
{
    DirListing out;
    out.path = QStringLiteral("trash:///");
    out.generation = generation;
    for (const QString &td : FsHelper::trashDirs()) {
        // Topdir trashes store paths relative to the drive root ("" for /).
        QString top;
        int cut = td.lastIndexOf(QLatin1String("/.Trash-"));
        if (cut < 0)
            cut = td.lastIndexOf(QLatin1String("/.Trash/"));
        if (cut >= 0)
            top = td.left(cut);
        const QDir info(td + QStringLiteral("/info"));
        const auto infos = info.entryInfoList({QStringLiteral("*.trashinfo")}, QDir::Files | QDir::Hidden);
        for (const QFileInfo &ii : infos) {
            const QString slot = ii.fileName().chopped(int(sizeof(".trashinfo")) - 1);
            const QFileInfo fi(td + QStringLiteral("/files/") + slot);
            if (!fi.exists() && !fi.isSymLink())
                continue;
            QFile f(ii.absoluteFilePath());
            QString orig;
            qint64 deleted = 0;
            if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
                while (!f.atEnd()) {
                    const QByteArray line = f.readLine().trimmed();
                    if (line.startsWith("Path="))
                        orig = QUrl::fromPercentEncoding(line.mid(5));
                    else if (line.startsWith("DeletionDate="))
                        deleted = QDateTime::fromString(QString::fromLatin1(line.mid(13)), Qt::ISODate)
                                      .toMSecsSinceEpoch();
                }
            }
            if (!orig.startsWith(QLatin1Char('/')))
                orig = top + QLatin1Char('/') + orig;
            FileEntry e;
            e.name = QFileInfo(orig).fileName();
            if (e.name.isEmpty())
                e.name = slot;
            e.path = fi.absoluteFilePath();
            e.origPath = orig;
            e.deleted = deleted;
            e.isLink = fi.isSymLink();
            e.isDir = fi.isDir();
            e.mtime = deleted ? deleted : fi.lastModified().toMSecsSinceEpoch();
            if (e.isDir) {
                e.childCount = countChildren(e.path);
            } else {
                e.size = fi.size();
                e.suffix = (e.name.startsWith(QLatin1Char('.')) && e.name.indexOf(QLatin1Char('.'), 1) < 0)
                    ? QString() : QFileInfo(e.name).suffix().toLower();
                e.isExec = fi.isExecutable();
            }
            out.entries.push_back(std::move(e));
        }
    }
    return out;
}

DirListing listRecent(int generation)
{
    DirListing out;
    out.path = QStringLiteral("recent:///");
    out.generation = generation;
    for (const Recent::Item &i : Recent::items()) {
        if (out.entries.size() >= 300)
            break;
        // Nothing on phones and network shares: one that's gone away would hang the list.
        if (FsHelper::isSlowFs(i.path))
            continue;
        const QFileInfo fi(i.path);
        if (!fi.isFile())
            continue;
        FileEntry e;
        e.name = fi.fileName();
        e.path = i.path;
        e.location = FsHelper::parentPath(i.path);
        e.isLink = fi.isSymLink();
        e.isHidden = e.name.startsWith(QLatin1Char('.'));
        e.mtime = i.when; // "Opened" on this page
        e.size = fi.size();
        e.suffix = (e.isHidden && e.name.indexOf(QLatin1Char('.'), 1) < 0) ? QString() : fi.suffix().toLower();
        e.isExec = fi.isExecutable();
        out.entries.push_back(std::move(e));
    }
    return out;
}

DirListing listDirectory(const QString &path, int generation, QHash<QString, QString> specials)
{
    if (FsHelper::isRecentPath(path))
        return listRecent(generation);
    if (FsHelper::isTrashPath(path))
        return listTrash(generation);

    DirListing out;
    out.path = path;
    out.generation = generation;

    QFileInfo dirInfo(path);
    if (!dirInfo.exists()) {
        out.error = QStringLiteral("This folder doesn't exist");
        return out;
    }
    if (!dirInfo.isDir()) {
        out.error = QStringLiteral("Not a folder");
        return out;
    }
    if (!dirInfo.isReadable() || !dirInfo.isExecutable()) {
        out.error = QStringLiteral("You don't have permission to open this folder");
        return out;
    }

    // Phones and network shares: counting what's in every subfolder means listing each
    // one over the wire before the folder can show. Skip it there ("—" in the list view).
    const bool slow = FsHelper::isSlowFs(path);
    // Straight from the system: QDir and QFileInfo would look at everything several times.
    const DirHandle dir(::opendir(QFile::encodeName(path).constData()));
    if (!dir) {
        out.error = QStringLiteral("This folder can't be opened");
        return out;
    }
    const int fd = ::dirfd(dir.get());
    const QString prefix = path.endsWith(QLatin1Char('/')) ? path : path + QLatin1Char('/');
    while (const dirent *d = ::readdir(dir.get())) {
        const char *raw = d->d_name;
        if (raw[0] == '.' && (raw[1] == 0 || (raw[1] == '.' && raw[2] == 0)))
            continue;
        struct stat st {};
        if (::fstatat(fd, raw, &st, AT_SYMLINK_NOFOLLOW) != 0)
            continue; // gone meanwhile
        FileEntry e;
        e.isLink = S_ISLNK(st.st_mode);
        if (e.isLink && ::fstatat(fd, raw, &st, 0) != 0)
            st = {}; // leads nowhere
        e.name = QFile::decodeName(raw);
        e.path = prefix + e.name;
        e.isDir = S_ISDIR(st.st_mode);
        e.isHidden = raw[0] == '.';
        e.mtime = qint64(st.st_mtim.tv_sec) * 1000 + st.st_mtim.tv_nsec / 1000000;
        if (e.isDir) {
            e.special = specials.value(e.path);
            if (!slow)
                if (const DirHandle inside{::opendir(QFile::encodeName(e.path).constData())})
                    e.childCount = countChildren(inside);
        } else {
            e.size = st.st_size;
            // ".bashrc" has no extension; only treat text after a later dot as one.
            const qsizetype dot = e.name.lastIndexOf(QLatin1Char('.'));
            if (dot > (e.isHidden ? 0 : -1))
                e.suffix = e.name.mid(dot + 1).toLower();
            e.isExec = S_ISREG(st.st_mode) && (st.st_mode & 0111) && ::faccessat(fd, raw, X_OK, 0) == 0;
        }
        out.entries.push_back(std::move(e));
    }
    return out;
}

} // namespace

FileModel::FileModel(QObject *parent)
    : QAbstractListModel(parent)
{
    connect(this, &FileModel::pathChanged, this, &FileModel::gatheredChanged);
    connect(this, &FileModel::searchChanged, this, &FileModel::gatheredChanged);
    connect(&m_watcher, &QFutureWatcher<DirListing>::finished, this, &FileModel::onListingReady);

    m_refreshDebounce.setSingleShot(true);
    m_refreshDebounce.setInterval(180);
    connect(&m_refreshDebounce, &QTimer::timeout, this, [this] {
        if (!m_path.isEmpty())
            load(m_path, true);
    });
    connect(&m_fsWatcher, &QFileSystemWatcher::directoryChanged, this, [this] {
        m_refreshDebounce.start();
    });
    m_pendingExpiry.setSingleShot(true);
    m_pendingExpiry.setInterval(4000);
    m_midnight.setSingleShot(true);
    connect(&m_midnight, &QTimer::timeout, this, &FileModel::mergeVisible);
    connect(&m_pendingExpiry, &QTimer::timeout, this, [this] { m_pendingSelect.clear(); });
}

FileModel::~FileModel()
{
    m_searchToken->store(-1);
    m_searchFuture.waitForFinished();
    m_watcher.waitForFinished();
}

int FileModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_visible.size();
}

QVariant FileModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_visible.size())
        return {};
    const FileEntry &e = m_visible.at(index.row());
    switch (role) {
    case Qt::DisplayRole:
    case NameRole: return e.name;
    case PathRole: return e.path;
    case SuffixRole: return e.suffix;
    case SpecialRole: return e.special;
    case SizeRole: return e.size;
    case ModifiedRole: return e.mtime;
    case ChildCountRole: return e.childCount;
    case IsDirRole: return e.isDir;
    case IsLinkRole: return e.isLink;
    case IsHiddenRole: return e.isHidden;
    case IsExecRole: return e.isExec;
    case SelectedRole: return m_selected.contains(e.path);
    case IsCutRole: return m_cut.contains(e.path);
    case OriginalPathRole: return e.origPath;
    case DeletedRole: return e.deleted;
    case LocationRole: return e.location;
    case SnippetRole: return e.snippet;
    }
    return {};
}

QHash<int, QByteArray> FileModel::roleNames() const
{
    return {
        {NameRole, "name"}, {PathRole, "filePath"}, {SuffixRole, "suffix"},
        {SpecialRole, "special"}, {SizeRole, "size"}, {ModifiedRole, "modified"},
        {ChildCountRole, "childCount"}, {IsDirRole, "isDir"}, {IsLinkRole, "isLink"},
        {IsHiddenRole, "isHidden"}, {IsExecRole, "isExec"}, {SelectedRole, "selected"},
        {IsCutRole, "isCut"}, {OriginalPathRole, "originalPath"}, {DeletedRole, "deletedAt"},
        {LocationRole, "location"}, {SnippetRole, "snippet"},
    };
}

// ---------------------------------------------------------------- navigation

bool FileModel::canGoUp() const
{
    return !m_path.isEmpty() && m_path != QLatin1String("/") && !isTrash() && !isRecent();
}

void FileModel::navigate(const QString &rawPath)
{
    QString p = FsHelper::normalizePath(rawPath);
    if (p.isEmpty())
        return;
    if (p == m_path) {
        refresh();
        return;
    }
    if (!m_path.isEmpty()) {
        m_back.push_back(m_path);
        if (m_back.size() > 200)
            m_back.removeFirst();
    }
    m_forward.clear();
    emit historyChanged();
    load(p, false);
}

void FileModel::back()
{
    if (m_back.isEmpty())
        return;
    m_forward.push_back(m_path);
    const QString p = m_back.takeLast();
    m_revealName = QFileInfo(m_forward.last()).fileName();
    // Only reveal the folder we came from if it lives directly inside the target.
    if (FsHelper::parentPath(m_forward.last()) != p)
        m_revealName.clear();
    emit historyChanged();
    load(p, false);
}

void FileModel::forward()
{
    if (m_forward.isEmpty())
        return;
    m_back.push_back(m_path);
    const QString p = m_forward.takeLast();
    emit historyChanged();
    load(p, false);
}

void FileModel::up()
{
    if (!canGoUp())
        return;
    const QString child = QFileInfo(m_path).fileName();
    const QString parent = FsHelper::parentPath(m_path);
    m_back.push_back(m_path);
    m_forward.clear();
    emit historyChanged();
    m_revealName = child;
    load(parent, false);
}

void FileModel::refresh()
{
    if (m_searchMode) {
        search(m_lastSearch); // F5 reruns the search
        return;
    }
    if (!m_path.isEmpty())
        load(m_path, true);
}

void FileModel::activate(int index)
{
    if (index < 0 || index >= m_visible.size())
        return;
    const FileEntry &e = m_visible.at(index);
    if (e.isDir)
        navigate(e.path);
    else if (m_pickMode)
        emit fileActivated({ e.path });
    else
        openFiles({ e.path });
}

void FileModel::activateSelection()
{
    QVector<int> rows;
    for (int i = 0; i < m_visible.size(); ++i)
        if (m_selected.contains(m_visible.at(i).path))
            rows.push_back(i);
    if (rows.isEmpty())
        return;
    if (rows.size() == 1) {
        activate(rows.first());
        return;
    }
    // Several items: open the files, ignore folders (entering many folders makes no sense).
    if (m_pickMode) {
        QStringList files;
        for (int r : rows)
            if (!m_visible.at(r).isDir)
                files << m_visible.at(r).path;
        if (!files.isEmpty())
            emit fileActivated(files);
        return;
    }
    QStringList files;
    for (int r : rows)
        if (!m_visible.at(r).isDir)
            files << m_visible.at(r).path;
    openFiles(files);
}

void FileModel::openFiles(const QStringList &paths)
{
    if (paths.isEmpty())
        return;
    // Kansio's own default-app lookup (mimeapps.list), so a default set in "Open with…"
    // is used straight away. Files no app is registered for get the "Open with" chooser.
    const QStringList left = Apps::instance()->openWithDefaults(paths);
    if (!left.isEmpty())
        emit openWithRequested(left);
}

// ---------------------------------------------------------------- loading

void FileModel::load(const QString &path, bool inPlace)
{
    if (m_searchMode && !inPlace) {
        stopSearch();
        m_searchMode = false;
        emit searchChanged();
    } else if (m_searchMode) {
        return; // the watcher is off while searching; ignore stray refreshes
    }
    ++m_generation;
    // A refresh while the folder is still loading replaces that load, so it has to finish
    // the job as one (scroll to the top, tell the view).
    m_pendingInPlace = inPlace && !m_loading;
    if (!inPlace) {
        m_pendingSelect.clear(); // meant for the folder we're leaving
        // Swap paths straight away so the path bar responds instantly.
        if (m_path != path) {
            m_path = path;
            emit pathChanged();
        }
        setLoading(true);
    }
    m_watcher.setFuture(QtConcurrent::run(listDirectory, path, m_generation,
                                          FsHelper::specialFolders()));
}

void FileModel::onListingReady()
{
    DirListing listing = m_watcher.result();
    if (listing.generation != m_generation)
        return; // a newer request superseded this one

    setLoading(false);
    setError(listing.error);
    watch(listing.error.isEmpty() ? listing.path : QString());

    m_all = std::move(listing.entries);

    if (m_pendingInPlace) {
        mergeVisible();
        pruneSelection();
        applyPendingSelection();
    } else {
        m_selected.clear();
        m_anchor = -1;
        resetVisible();
        emit selectionChanged();
        emit folderLoaded();

        int reveal = -1;
        if (!m_revealName.isEmpty()) {
            for (int i = 0; i < m_visible.size(); ++i) {
                if (m_visible.at(i).name == m_revealName) {
                    reveal = i;
                    break;
                }
            }
            m_revealName.clear();
        }
        if (reveal >= 0) {
            select(reveal, Replace);
            emit revealIndex(reveal);
        }
        applyPendingSelection();
    }
}

void FileModel::watch(const QString &path)
{
    QStringList wanted;
    if (FsHelper::isTrashPath(path)) {
        for (const QString &td : FsHelper::trashDirs())
            wanted << td + QStringLiteral("/files") << td + QStringLiteral("/info");
    } else if (FsHelper::isRecentPath(path)) {
        wanted << QFileInfo(Recent::file()).absolutePath();
    } else if (!path.isEmpty()) {
        wanted << path;
    }
    const QStringList dirs = m_fsWatcher.directories();
    if (dirs == wanted)
        return; // a refresh: nothing that happens meanwhile is missed
    if (!dirs.isEmpty())
        m_fsWatcher.removePaths(dirs);
    if (!wanted.isEmpty())
        m_fsWatcher.addPaths(wanted);
}

// ---------------------------------------------------------------- groups

namespace {

const QSet<QString> &kindSet(const QString &kind)
{
    static const QHash<QString, QSet<QString>> kinds{
        {"image", {"png", "jpg", "jpeg", "gif", "webp", "avif", "bmp", "svg", "tif", "tiff", "heic",
                   "jxl", "ico", "xcf", "kra", "psd", "raw", "cr2", "nef", "arw", "dng"}},
        {"audio", {"mp3", "flac", "ogg", "opus", "wav", "m4a", "aac", "wma", "alac", "aiff", "mka", "wv", "ape"}},
        {"video", {"mp4", "mkv", "webm", "avi", "mov", "wmv", "flv", "m4v", "mpg", "mpeg", "ts", "m2ts", "3gp"}},
        {"document", {"pdf", "doc", "docx", "odt", "rtf", "txt", "md", "markdown", "epub", "xls", "xlsx",
                      "ods", "csv", "ppt", "pptx", "odp", "tex", "org", "djvu"}},
        {"archive", {"zip", "tar", "gz", "xz", "zst", "bz2", "7z", "rar", "tgz", "lz4", "iso", "deb", "rpm",
                     "appimage", "flatpak", "jar", "cab"}},
        {"code", {"c", "cc", "cpp", "cxx", "h", "hh", "hpp", "py", "js", "mjs", "ts", "tsx", "jsx", "rs",
                  "go", "java", "kt", "lua", "qml", "sh", "bash", "zsh", "fish", "json", "jsonc", "yaml",
                  "yml", "toml", "xml", "html", "htm", "css", "scss", "cmake", "nix", "zig", "rb", "php",
                  "cs", "swift", "dart", "vue", "svelte", "conf", "ini", "kdl"}},
    };
    static const QSet<QString> none;
    auto it = kinds.constFind(kind);
    return it == kinds.constEnd() ? none : *it;
}

const QStringList &typeGroups()
{
    static const QStringList names{
        QStringLiteral("Folders"), QStringLiteral("Images"), QStringLiteral("Videos"), QStringLiteral("Music"),
        QStringLiteral("Documents"), QStringLiteral("Archives"), QStringLiteral("Code"), QStringLiteral("Apps"),
        QStringLiteral("Fonts"), QStringLiteral("Other files")};
    return names;
}

int typeGroup(const FileEntry &e)
{
    if (e.isDir)
        return 0;
    static const QHash<QString, int> bySuffix = [] {
        QHash<QString, int> h;
        // Later ones win: .ts is code before it's video, and packages are more than archives.
        const char *kinds[] = {"image", "video", "audio", "document", "archive", "code"};
        for (int i = 0; i < 6; ++i)
            for (const QSet<QString> set = kindSet(QLatin1String(kinds[i])); const QString &x : set)
                h[x] = i + 1;
        for (const char *x : {"mobi", "azw3", "log", "rst", "tsv"})
            h[QLatin1String(x)] = 4;
        for (const char *x : {"img", "lzma", "txz", "tbz2", "cbz", "cbr"})
            h[QLatin1String(x)] = 5;
        for (const char *x : {"appimage", "exe", "msi", "desktop", "deb", "rpm", "flatpak", "flatpakref", "snap", "apk"})
            h[QLatin1String(x)] = 7;
        for (const char *x : {"ttf", "otf", "woff", "woff2", "pcf", "bdf"})
            h[QLatin1String(x)] = 8;
        return h;
    }();
    return bySuffix.value(e.suffix, 9);
}

QString typeGroupLabel(int g)
{
    return typeGroups().value(g);
}

constexpr int kNoDate = 100000;

} // namespace

DateGroups::DateGroups(const QDateTime &now, Qt::DayOfWeek weekStart)
    : m_day(now.date())
{
    const QDate week = m_day.addDays(-((m_day.dayOfWeek() - int(weekStart) + 7) % 7));
    const QDate month(m_day.year(), m_day.month(), 1);
    for (const QDate &d : {m_day, m_day.addDays(-1), week, week.addDays(-7), month, month.addMonths(-1),
                           QDate(m_day.year(), 1, 1)})
        m_from << d.startOfDay().toMSecsSinceEpoch();
}

int DateGroups::of(qint64 ms) const
{
    if (ms <= 0)
        return kNoDate;
    for (int i = 0; i < m_from.size(); ++i)
        if (ms >= m_from.at(i))
            return i;
    return int(m_from.size()) + m_day.year() - QDateTime::fromMSecsSinceEpoch(ms).date().year();
}

QString DateGroups::label(int g) const
{
    static const QStringList names{
        QStringLiteral("Today"), QStringLiteral("Yesterday"), QStringLiteral("Earlier this week"),
        QStringLiteral("Last week"), QStringLiteral("Earlier this month"), QStringLiteral("Last month"),
        QStringLiteral("Earlier this year")};
    return g == kNoDate ? QStringLiteral("No date")
         : g < names.size() ? names.at(g) : QString::number(m_day.year() - (g - int(names.size())));
}

bool FileModel::lessThan(const FileEntry &a, const FileEntry &b) const
{
    // Newest group first, unless the oldest files are wanted first. Types have a fixed order.
    if (a.group != b.group)
        return (m_groupBy == GroupDate && m_sortKey == SortModified && m_sortAscending) != (a.group < b.group);

    // Folders always come first, whatever the direction.
    if (a.isDir != b.isDir)
        return a.isDir;

    int cmp = 0;
    switch (m_sortKey) {
    case SortSize:
        if (a.isDir)
            cmp = (a.childCount < b.childCount) ? -1 : (a.childCount > b.childCount ? 1 : 0);
        else
            cmp = (a.size < b.size) ? -1 : (a.size > b.size ? 1 : 0);
        break;
    case SortModified:
        cmp = (a.mtime < b.mtime) ? -1 : (a.mtime > b.mtime ? 1 : 0);
        break;
    case SortType:
        cmp = naturalCompare(a.suffix, b.suffix);
        break;
    default:
        break;
    }
    if (cmp == 0)
        cmp = naturalCompare(a.name, b.name);
    if (cmp == 0)
        cmp = QString::compare(a.name, b.name); // keep ordering total
    return m_sortAscending ? cmp < 0 : cmp > 0;
}

QVector<FileEntry> FileModel::buildVisible()
{
    if (m_groupBy == GroupDate)
        m_dates = DateGroups(QDateTime::currentDateTime(), QLocale().firstDayOfWeek());
    // Sorted by pointer and copied once, in order: entries are too big to be moved around.
    std::vector<const FileEntry *> v;
    v.reserve(size_t(m_all.size()));
    for (FileEntry &e : m_all) {
        if (!m_showHidden && e.isHidden)
            continue;
        if (!m_filter.isEmpty() && !e.name.contains(m_filter, Qt::CaseInsensitive))
            continue;
        if (!passesPick(e))
            continue;
        v.push_back(&e);
        e.group = m_groupBy == GroupDate ? m_dates.of(e.mtime)
                       : m_groupBy == GroupType ? typeGroup(e) : 0;
    }
    std::sort(v.begin(), v.end(), [this](const FileEntry *a, const FileEntry *b) {
        return lessThan(*a, *b);
    });
    QVector<FileEntry> out;
    out.reserve(qsizetype(v.size()));
    for (const FileEntry *e : v)
        out.push_back(*e);
    return out;
}

void FileModel::resetVisible()
{
    beginResetModel();
    m_visible = buildVisible();
    endResetModel();
    updateGroups();
    emit countChanged();
}

// Turns the current list into the new one with row inserts/removes instead of a reset,
// so the view keeps its scroll position and items can animate in and out.
void FileModel::mergeVisible()
{
    const QDate day = m_dates.day();
    QVector<FileEntry> next = buildVisible();
    const bool sameDay = m_groupBy != GroupDate || day == m_dates.day();

    // Usually next to nothing has changed. Only what's between the parts that are the same at
    // both ends needs a closer look.
    const auto update = [this](qsizetype row, const FileEntry &n) {
        if (m_visible.at(row).sameData(n))
            return;
        m_visible[row] = n;
        const QModelIndex idx = index(int(row));
        emit dataChanged(idx, idx);
    };
    qsizetype head = 0, tail = 0;
    const qsizetype shorter = std::min(m_visible.size(), next.size());
    while (head < shorter && m_visible.at(head).path == next.at(head).path)
        ++head;
    while (tail < shorter - head
           && m_visible.at(m_visible.size() - 1 - tail).path == next.at(next.size() - 1 - tail).path)
        ++tail;

    QSet<QString> nextPaths, oldPaths;
    for (qsizetype k = head; k < next.size() - tail; ++k)
        nextPaths.insert(next.at(k).path);
    // Lots of rows coming or going at once (e.g. an extract finishing): replace the
    // list instead; per-row animations for that many items just look like a glitch.
    int changes = 0;
    for (qsizetype k = head; k < m_visible.size() - tail; ++k) {
        oldPaths.insert(m_visible.at(k).path);
        if (!nextPaths.contains(m_visible.at(k).path))
            ++changes;
    }
    for (const QString &p : std::as_const(nextPaths))
        if (!oldPaths.contains(p))
            ++changes;
    // After midnight every date group is another one.
    if (changes > 12 || !sameDay) {
        beginResetModel();
        m_visible = std::move(next);
        endResetModel();
        updateGroups();
        emit countChanged();
        return;
    }

    for (qsizetype k = 0; k < head; ++k)
        update(k, next.at(k));
    for (qsizetype k = 1; k <= tail; ++k)
        update(m_visible.size() - k, next.at(next.size() - k));

    int i = int(head);
    qsizetype j = head;
    while (i < m_visible.size() - tail && j < next.size() - tail) {
        const FileEntry &o = m_visible.at(i);
        const FileEntry &n = next.at(j);
        if (o.path == n.path) {
            update(i, n);
            ++i;
            ++j;
        } else if (!nextPaths.contains(o.path) || lessThan(o, n)) {
            beginRemoveRows({}, i, i);
            m_visible.removeAt(i);
            endRemoveRows();
        } else {
            beginInsertRows({}, i, i);
            m_visible.insert(i, n);
            endInsertRows();
            ++i;
            ++j;
        }
    }
    if (const int end = int(m_visible.size() - tail); i < end) {
        beginRemoveRows({}, i, end - 1);
        m_visible.remove(i, end - i);
        endRemoveRows();
    }
    if (const int more = int(next.size() - tail - j); more > 0) {
        beginInsertRows({}, i, i + more - 1);
        for (int k = 0; k < more; ++k)
            m_visible.insert(i + k, next.at(j + k));
        endInsertRows();
    }
    updateGroups();
    emit countChanged();
}

void FileModel::updateGroups()
{
    QVariantList groups;
    if (m_groupBy != GroupNone) {
        for (int i = 0, n = 0; i < m_visible.size(); i += n) {
            const int g = m_visible.at(i).group;
            for (n = 1; i + n < m_visible.size() && m_visible.at(i + n).group == g; ++n) { }
            groups << QVariantMap{{QStringLiteral("label"), m_groupBy == GroupDate ? m_dates.label(g) : typeGroupLabel(g)},
                                  {QStringLiteral("first"), i}, {QStringLiteral("count"), n}};
        }
    }
    if (m_groupBy == GroupDate) {
        const QDateTime now = QDateTime::currentDateTime();
        m_midnight.start(int(now.msecsTo(now.date().addDays(1).startOfDay())) + 1000);
    } else {
        m_midnight.stop();
    }
    if (groups != m_groups) {
        m_groups = groups;
        emit groupsChanged();
    }
}

void FileModel::setLoading(bool v)
{
    if (m_loading == v)
        return;
    m_loading = v;
    emit loadingChanged();
}

void FileModel::setError(const QString &e)
{
    if (m_error == e)
        return;
    m_error = e;
    emit errorChanged();
}

// ---------------------------------------------------------------- view options

void FileModel::setShowHidden(bool v)
{
    if (m_showHidden == v)
        return;
    m_showHidden = v;
    emit showHiddenChanged();
    // A bulk change: swap the list in whole and let the view replay its entry
    // animation, instead of animating dozens of rows past each other.
    resetVisible();
    pruneSelection();
    emit viewReset(true);
}

bool FileModel::passesPick(const FileEntry &e) const
{
    if (e.isDir)
        return true;
    if (m_dirsOnly)
        return false;
    if (m_pickGlobs.isEmpty() && m_pickMimes.isEmpty())
        return true;
    for (const QRegularExpression &rx : m_pickGlobs)
        if (rx.match(e.name).hasMatch())
            return true;
    if (m_pickMimes.isEmpty())
        return false;
    // By name first (fast); the content is only sniffed when the name says nothing.
    static QMimeDatabase db;
    QMimeType mt = db.mimeTypeForFile(e.path, QMimeDatabase::MatchExtension);
    if (mt.isDefault())
        mt = db.mimeTypeForFile(e.path);
    for (const QString &m : m_pickMimes) {
        if (m.endsWith(QLatin1String("/*"))) {
            const QString group = m.left(m.size() - 1);
            if (mt.name().startsWith(group))
                return true;
            for (const QString &parent : mt.allAncestors())
                if (parent.startsWith(group))
                    return true;
        } else if (mt.inherits(m)) {
            return true;
        }
    }
    return false;
}

void FileModel::setPickMode(bool v)
{
    if (m_pickMode == v)
        return;
    m_pickMode = v;
    emit pickChanged();
}

void FileModel::setPickPatterns(const QStringList &p)
{
    if (m_pickPatterns == p)
        return;
    m_pickPatterns = p;
    m_pickGlobs.clear();
    m_pickMimes.clear();
    for (const QString &x : p) {
        if (x.contains(QLatin1Char('/'))) {
            m_pickMimes << x.toLower();
        } else if (!x.isEmpty() && x != QLatin1String("*")) {
            m_pickGlobs << QRegularExpression(QRegularExpression::wildcardToRegularExpression(x),
                                              QRegularExpression::CaseInsensitiveOption);
        } else if (x == QLatin1String("*")) {
            m_pickGlobs.clear();
            m_pickMimes.clear();
            break; // "everything"
        }
    }
    emit pickChanged();
    resetVisible();
    pruneSelection();
    emit viewReset(false);
}

void FileModel::setDirsOnly(bool v)
{
    if (m_dirsOnly == v)
        return;
    m_dirsOnly = v;
    emit pickChanged();
    resetVisible();
    pruneSelection();
    emit viewReset(false);
}

void FileModel::setFilter(const QString &f)
{
    if (m_filter == f)
        return;
    m_filter = f;
    emit filterChanged();
    resetVisible();
    pruneSelection();
    emit viewReset(false);
}

void FileModel::setSortKey(int k)
{
    if (m_sortKey == k)
        return;
    m_sortKey = k;
    emit sortChanged();
    resetVisible();
    emitSelectionRoles();
}

void FileModel::setSortAscending(bool a)
{
    if (m_sortAscending == a)
        return;
    m_sortAscending = a;
    emit sortChanged();
    resetVisible();
    emitSelectionRoles();
}

void FileModel::setGroupBy(int g)
{
    if (m_groupBy == g)
        return;
    m_groupBy = g;
    emit groupByChanged();
    resetVisible();
    emitSelectionRoles();
}

// ---------------------------------------------------------------- selection

void FileModel::emitSelectionRoles()
{
    if (!m_visible.isEmpty())
        emit dataChanged(index(0), index(m_visible.size() - 1), {SelectedRole});
    emit selectionChanged();
}

void FileModel::pruneSelection()
{
    if (m_selected.isEmpty())
        return;
    QSet<QString> visible;
    for (const FileEntry &e : m_visible)
        visible.insert(e.path);
    const int before = m_selected.size();
    m_selected.intersect(visible);
    if (m_anchor >= m_visible.size())
        m_anchor = -1;
    if (m_selected.size() != before)
        emit selectionChanged();
}

void FileModel::select(int idx, int mode)
{
    if (idx < 0 || idx >= m_visible.size()) {
        if (mode == Replace)
            clearSelection();
        return;
    }
    const QString &p = m_visible.at(idx).path;
    switch (mode) {
    case Toggle:
        if (m_selected.contains(p))
            m_selected.remove(p);
        else
            m_selected.insert(p);
        m_anchor = idx;
        break;
    case Range:
    case RangeAdd: {
        if (mode == Range)
            m_selected.clear();
        const int a = m_anchor < 0 ? idx : m_anchor;
        for (int i = std::min(a, idx); i <= std::max(a, idx); ++i)
            m_selected.insert(m_visible.at(i).path);
        break; // anchor stays where the range started
    }
    default:
        m_selected.clear();
        m_selected.insert(p);
        m_anchor = idx;
        break;
    }
    emitSelectionRoles();
}

void FileModel::selectAll()
{
    for (const FileEntry &e : m_visible)
        m_selected.insert(e.path);
    emitSelectionRoles();
}

void FileModel::beginBandSelect(bool additive)
{
    m_bandBase = additive ? m_selected : QSet<QString>();
}

void FileModel::bandSelect(int, int, const QVariantList &rows)
{
    QSet<QString> next = m_bandBase;
    int first = -1;
    for (const QVariant &v : rows) {
        const int r = v.toInt();
        if (r >= 0 && r < m_visible.size()) {
            next.insert(m_visible.at(r).path);
            if (first < 0 || r < first)
                first = r;
        }
    }
    if (next == m_selected)
        return;
    m_selected = std::move(next);
    if (first >= 0)
        m_anchor = first;
    emitSelectionRoles();
}

void FileModel::clearSelection()
{
    if (m_selected.isEmpty())
        return;
    m_selected.clear();
    emitSelectionRoles();
}

bool FileModel::isSelected(int index) const
{
    return index >= 0 && index < m_visible.size() && m_selected.contains(m_visible.at(index).path);
}

QStringList FileModel::selectedPaths() const
{
    QStringList out;
    for (const FileEntry &e : m_visible)
        if (m_selected.contains(e.path))
            out << e.path;
    return out;
}

int FileModel::firstSelectedIndex() const
{
    for (int i = 0; i < m_visible.size(); ++i)
        if (m_selected.contains(m_visible.at(i).path))
            return i;
    return -1;
}

qint64 FileModel::selectedSize() const
{
    qint64 total = 0;
    for (const FileEntry &e : m_visible)
        if (!e.isDir && m_selected.contains(e.path))
            total += e.size;
    return total;
}

int FileModel::selectedFolders() const
{
    int n = 0;
    for (const FileEntry &e : m_visible)
        if (e.isDir && m_selected.contains(e.path))
            ++n;
    return n;
}

QVariantMap FileModel::get(int i) const
{
    if (i < 0 || i >= m_visible.size())
        return {};
    const FileEntry &e = m_visible.at(i);
    return {
        {"name", e.name}, {"filePath", e.path}, {"suffix", e.suffix}, {"special", e.special},
        {"size", e.size}, {"modified", e.mtime}, {"childCount", e.childCount},
        {"isDir", e.isDir}, {"isLink", e.isLink}, {"isHidden", e.isHidden},
        {"isExec", e.isExec}, {"selected", m_selected.contains(e.path)},
        {"originalPath", e.origPath}, {"deletedAt", e.deleted},
        {"location", e.location}, {"snippet", e.snippet},
    };
}

QStringList FileModel::names() const
{
    QStringList out;
    out.reserve(m_visible.size());
    for (const FileEntry &e : m_visible)
        out << e.name;
    return out;
}

int FileModel::indexOfPrefix(const QString &prefix, int from) const
{
    const int n = m_visible.size();
    if (prefix.isEmpty() || n == 0)
        return -1;
    for (int k = 0; k < n; ++k) {
        const int i = (std::max(from, 0) + k) % n;
        if (m_visible.at(i).name.startsWith(prefix, Qt::CaseInsensitive))
            return i;
    }
    return -1;
}

int FileModel::indexOfPath(const QString &path) const
{
    for (int i = 0; i < m_visible.size(); ++i)
        if (m_visible.at(i).path == path)
            return i;
    return -1;
}

void FileModel::setCutPaths(const QStringList &paths)
{
    QSet<QString> next(paths.cbegin(), paths.cend());
    if (next == m_cut)
        return;
    m_cut = std::move(next);
    if (!m_visible.isEmpty())
        emit dataChanged(index(0), index(m_visible.size() - 1), {IsCutRole});
}

void FileModel::selectWhenReady(const QStringList &paths, bool rename)
{
    if (paths.isEmpty())
        return;
    m_pendingSelect = paths;
    m_pendingRename = rename;
    m_pendingExpiry.start();
    // Still loading: what's listed now is the page being left (search results or recent
    // files can hold the very same file). It's selected once the folder is in.
    if (m_loading)
        return;
    if (!applyPendingSelection())
        refresh(); // don't wait for the file watcher
}

bool FileModel::applyPendingSelection()
{
    if (m_pendingSelect.isEmpty())
        return false;
    // Wait until every path we expect is listed (or the request expires).
    QVector<int> rows;
    for (const QString &p : std::as_const(m_pendingSelect)) {
        const int i = indexOfPath(p);
        if (i < 0)
            return false;
        rows << i;
    }
    m_selected.clear();
    for (int r : rows)
        m_selected.insert(m_visible.at(r).path);
    m_anchor = rows.first();
    emitSelectionRoles();
    emit revealIndex(rows.first());
    if (m_pendingRename && rows.size() == 1)
        emit renameRequested(rows.first());
    m_pendingSelect.clear();
    m_pendingExpiry.stop();
    return true;
}

// ---------------------------------------------------------------- search

namespace {

// Case-insensitive search of a file's text; returns the matching line (trimmed) or "".
QString findInFile(const QString &path, qint64 size, const QByteArray &needleLower,
                   const std::atomic<int> &token, int me)
{
    if (size <= 0 || size > 64LL * 1024 * 1024)
        return {};
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    QByteArray chunk = f.read(1 << 20);
    if (chunk.left(4096).contains('\0'))
        return {}; // binary
    QByteArray carry;
    while (!chunk.isEmpty()) {
        if (token.load() != me)
            return {};
        const QByteArray hay = carry + chunk;
        const int at = hay.toLower().indexOf(needleLower);
        if (at >= 0) {
            int s = hay.lastIndexOf('\n', at);
            int e = hay.indexOf('\n', at);
            s = s < 0 ? 0 : s + 1;
            e = e < 0 ? hay.size() : e;
            QString line = QString::fromUtf8(hay.mid(s, e - s)).simplified();
            if (line.size() > 160) {
                const int col = std::max(0, int(at - s) - 50);
                line = QStringLiteral("…") + line.mid(col, 150) + QStringLiteral("…");
            }
            return line.isEmpty() ? QStringLiteral("(match)") : line;
        }
        carry = hay.right(needleLower.size());
        chunk = f.read(1 << 20);
    }
    return {};
}

} // namespace

void FileModel::stopSearch()
{
    m_searchToken->fetch_add(1); // the worker notices and quits
    m_searchRunning = false;
}

void FileModel::search(const QVariantMap &opts)
{
    stopSearch();
    const int me = m_searchToken->load();
    m_lastSearch = opts;
    m_searchMode = true;
    m_searchRunning = true;
    m_searchLimitHit = false;
    m_searchedFolders = 0;
    setError(QString());
    setLoading(false);
    watch(QString()); // results don't follow the folder watcher
    m_all.clear();
    m_selected.clear();
    m_anchor = -1;
    resetVisible();
    emit selectionChanged();
    emit searchChanged();

    const QString root = m_path;
    const bool hidden = m_showHidden;
    auto token = m_searchToken;

    m_searchFuture = QtConcurrent::run([this, opts, root, hidden, token, me] {
        const QString query = opts.value("query").toString().trimmed();
        const bool contents = opts.value("contents").toBool() && !query.isEmpty();
        const QString kind = opts.value("kind").toString();
        const qint64 minSize = opts.value("minSize").toLongLong();
        const int maxAgeDays = opts.value("maxAgeDays").toInt();
        const qint64 newerThan = maxAgeDays > 0
            ? QDateTime::currentDateTime().addDays(-maxAgeDays).toMSecsSinceEpoch() : 0;
        const QSet<QString> &kinds = kindSet(kind);
        const QByteArray needle = query.toUtf8().toLower();

        // "*.jpg" style patterns match the whole name; plain words just need to appear.
        const bool wildcard = query.contains(QLatin1Char('*')) || query.contains(QLatin1Char('?'));
        QRegularExpression rx;
        if (wildcard)
            rx = QRegularExpression(QRegularExpression::wildcardToRegularExpression(query),
                                    QRegularExpression::CaseInsensitiveOption);
        const QStringList terms = wildcard ? QStringList() : query.split(QLatin1Char(' '), Qt::SkipEmptyParts);

        constexpr int kLimit = 5000;
        QVector<FileEntry> batch;
        int found = 0, folders = 0;
        QElapsedTimer tick;
        tick.start();
        auto flush = [&](bool done, bool limit) {
            QMetaObject::invokeMethod(this, [this, me, batch, folders, done, limit] {
                applySearchBatch(me, batch, folders, done, limit);
            }, Qt::QueuedConnection);
            batch.clear();
        };

        QDir::Filters filters = QDir::AllEntries | QDir::NoDotAndDotDot | QDir::System;
        if (hidden)
            filters |= QDir::Hidden;
        const bool recursive = opts.value("recursive", true).toBool();
        QDirIterator it(root, filters, recursive ? QDirIterator::Subdirectories : QDirIterator::NoIteratorFlags);
        while (it.hasNext()) {
            if (token->load() != me)
                return;
            const QString path = it.next();
            const QFileInfo fi = it.fileInfo();
            const bool isDir = fi.isDir() && !fi.isSymLink();
            if (isDir) {
                ++folders;
                // Virtual filesystems are huge and meaningless to search.
                if (root == QLatin1String("/") && (path == QLatin1String("/proc") || path == QLatin1String("/sys")
                                                   || path == QLatin1String("/dev") || path == QLatin1String("/run")))
                    continue;
            }
            const QString name = fi.fileName();

            // Filters first (cheap)
            if (kind == QLatin1String("folder") ? !fi.isDir()
                : (!kind.isEmpty() && (fi.isDir() || !kinds.contains(fi.suffix().toLower()))))
                continue;
            if (minSize > 0 && (fi.isDir() || fi.size() < minSize))
                continue;
            if (newerThan > 0 && fi.lastModified().toMSecsSinceEpoch() < newerThan)
                continue;

            bool nameHit = true;
            if (wildcard)
                nameHit = rx.match(name).hasMatch();
            else
                for (const QString &t : terms)
                    if (!name.contains(t, Qt::CaseInsensitive)) { nameHit = false; break; }

            QString snippet;
            if (!nameHit && contents && fi.isFile())
                snippet = findInFile(path, fi.size(), needle, *token, me);
            if (!nameHit && snippet.isEmpty())
                continue;

            FileEntry e;
            e.name = name;
            e.path = path;
            e.location = fi.absolutePath();
            e.snippet = snippet;
            e.isLink = fi.isSymLink();
            e.isDir = fi.isDir();
            e.isHidden = name.startsWith(QLatin1Char('.'));
            e.mtime = fi.lastModified().toMSecsSinceEpoch();
            if (!e.isDir) {
                e.size = fi.size();
                e.suffix = (e.isHidden && name.indexOf(QLatin1Char('.'), 1) < 0) ? QString() : fi.suffix().toLower();
                e.isExec = fi.isExecutable();
            }
            batch.push_back(std::move(e));
            if (++found >= kLimit) {
                flush(true, true);
                return;
            }
            if (tick.elapsed() > 150) {
                tick.restart();
                flush(false, false);
            }
        }
        flush(true, false);
    });
}

void FileModel::applySearchBatch(int token, const QVector<FileEntry> &batch, int folders, bool done, bool limit)
{
    if (token != m_searchToken->load() || !m_searchMode)
        return; // an older search
    m_searchedFolders = folders;
    if (!batch.isEmpty()) {
        m_all += batch;
        mergeVisible(); // keeps the current sort, animates new rows in
    }
    if (done) {
        m_searchRunning = false;
        m_searchLimitHit = limit;
    }
    emit searchChanged();
}

void FileModel::endSearch()
{
    if (!m_searchMode)
        return;
    stopSearch();
    m_searchMode = false;
    emit searchChanged();
    load(m_path, false);
}

void FileModel::pruneMissing()
{
    if (!m_searchMode)
        return;
    QVector<FileEntry> keep;
    for (const FileEntry &e : std::as_const(m_all))
        if (QFileInfo::exists(e.path) || QFileInfo(e.path).isSymLink())
            keep << e;
    if (keep.size() == m_all.size())
        return;
    m_all = keep;
    mergeVisible();
    pruneSelection();
}

void FileModel::renamedInPlace(const QString &oldPath, const QString &newPath)
{
    for (FileEntry &e : m_all) {
        if (e.path == oldPath) {
            e.path = newPath;
            e.name = QFileInfo(newPath).fileName();
            e.suffix = QFileInfo(newPath).suffix().toLower();
        }
    }
    const bool wasSelected = m_selected.remove(oldPath);
    resetVisible();
    if (wasSelected) {
        m_selected.insert(newPath);
        emitSelectionRoles();
    }
}

// ---------------------------------------------------------------- one row

const FileEntry &FileRef::entry() const
{
    static const FileEntry none;
    const FileEntry *e = m_model ? m_model->entry(m_row) : nullptr;
    return e ? *e : none;
}

void FileRef::setModel(FileModel *m)
{
    if (m_model == m)
        return;
    if (m_model)
        m_model->disconnect(this);
    m_model = m;
    if (m) {
        connect(m, &QAbstractItemModel::modelReset, this, &FileRef::all);
        connect(m, &QAbstractItemModel::rowsInserted, this, [this](const QModelIndex &, int first) {
            if (m_row >= first)
                all();
        });
        connect(m, &QAbstractItemModel::rowsRemoved, this, [this](const QModelIndex &, int first) {
            if (m_row >= first)
                all();
        });
        connect(m, &QAbstractItemModel::dataChanged, this,
                [this](const QModelIndex &a, const QModelIndex &b, const QList<int> &roles) {
            if (m_row < a.row() || m_row > b.row())
                return;
            const bool stateOnly = !roles.isEmpty() && std::all_of(roles.cbegin(), roles.cend(), [](int r) {
                return r == FileModel::SelectedRole || r == FileModel::IsCutRole;
            });
            if (!stateOnly)
                emit changed();
            emit stateChanged();
        });
    }
    emit modelChanged();
    all();
}

void FileRef::setRow(int r)
{
    if (m_row == r)
        return;
    m_row = r;
    emit rowChanged();
    all();
}
