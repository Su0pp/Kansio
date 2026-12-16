#include "fileops.h"
#include "fshelper.h"

#include <QClipboard>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QMimeData>
#include <QProcess>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QUrl>
#include <QtConcurrent/QtConcurrentRun>

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {

QByteArray enc(const QString &p) { return QFile::encodeName(p); }

bool lexists(const QString &path)
{
    struct stat st;
    return ::lstat(enc(path).constData(), &st) == 0;
}

bool isRealDir(const QString &path)
{
    struct stat st;
    return ::lstat(enc(path).constData(), &st) == 0 && S_ISDIR(st.st_mode);
}

QString errnoText(int e)
{
    switch (e) {
    case EACCES:
    case EPERM: return QStringLiteral("Permission denied");
    case ENOSPC: return QStringLiteral("Not enough free space");
    case EROFS: return QStringLiteral("The drive is read-only");
    case ENOENT: return QStringLiteral("It no longer exists");
    case ENAMETOOLONG: return QStringLiteral("The name is too long");
    case ENOTEMPTY:
    case EEXIST: return QStringLiteral("Something with that name already exists");
    case EBUSY: return QStringLiteral("It's in use");
    }
    return QString::fromLocal8Bit(std::strerror(e));
}

QString joinPath(const QString &dir, const QString &name)
{
    return dir.endsWith(QLatin1Char('/')) ? dir + name : dir + QLatin1Char('/') + name;
}

bool isInside(const QString &path, const QString &maybeParent)
{
    return path == maybeParent || path.startsWith(maybeParent + QLatin1Char('/'));
}

// "photo.tar.gz" -> ("photo", ".tar.gz"); folders never have an extension.
std::pair<QString, QString> splitName(const QString &name, bool isDir)
{
    if (isDir)
        return {name, {}};
    static const char *compound[] = {".tar.gz", ".tar.xz", ".tar.zst", ".tar.bz2", ".tar.lz4"};
    for (const char *c : compound) {
        const QString ext = QString::fromLatin1(c);
        if (name.size() > ext.size() && name.endsWith(ext, Qt::CaseInsensitive))
            return {name.left(name.size() - ext.size()), name.right(ext.size())};
    }
    const int dot = name.lastIndexOf(QLatin1Char('.'));
    if (dot <= 0)
        return {name, {}};
    return {name.left(dot), name.mid(dot)};
}

// Free name in `dir`: "name (2).ext", or "name (copy).ext" / "(copy 2)" for duplicates.
QString uniquePath(const QString &dir, const QString &name, bool isDir, bool copyStyle)
{
    const auto [base, ext] = splitName(name, isDir);
    for (int n = copyStyle ? 1 : 2; n < 100000; ++n) {
        QString candidate;
        if (copyStyle)
            candidate = n == 1 ? QStringLiteral("%1 (copy)%2").arg(base, ext)
                               : QStringLiteral("%1 (copy %2)%3").arg(base).arg(n).arg(ext);
        else
            candidate = QStringLiteral("%1 (%2)%3").arg(base).arg(n).arg(ext);
        const QString p = joinPath(dir, candidate);
        if (!lexists(p))
            return p;
    }
    return joinPath(dir, name + QStringLiteral(" (new)"));
}

QString homeTrashDir()
{
    QString data = qEnvironmentVariable("XDG_DATA_HOME");
    if (data.isEmpty())
        data = QDir::homePath() + QStringLiteral("/.local/share");
    return data + QStringLiteral("/Trash");
}

bool ensureDir(const QString &path, mode_t mode)
{
    if (isRealDir(path))
        return true;
    if (!QDir().mkpath(path))
        return false;
    ::chmod(enc(path).constData(), mode);
    return true;
}

void copyTimes(const struct stat &st, const QString &dst)
{
    struct timespec times[2] = {st.st_atim, st.st_mtim};
    ::utimensat(AT_FDCWD, enc(dst).constData(), times, AT_SYMLINK_NOFOLLOW);
}

QString itemsText(int n)
{
    return n == 1 ? QStringLiteral("1 item") : QStringLiteral("%1 items").arg(n);
}

QString describe(const QStringList &paths)
{
    if (paths.size() == 1)
        return QStringLiteral("“%1”").arg(QFileInfo(paths.first()).fileName());
    return itemsText(paths.size());
}

QString folderName(const QString &dir)
{
    if (dir == QDir::homePath())
        return QStringLiteral("Home");
    if (dir == QLatin1String("/"))
        return QStringLiteral("/");
    return QFileInfo(dir).fileName();
}

// ".../Trash/files/name" -> ".../Trash/info/name.trashinfo", or "" if not in a trash.
QString trashInfoFor(const QString &path)
{
    const QFileInfo fi(path);
    const QString filesDir = fi.absolutePath();
    if (!filesDir.endsWith(QLatin1String("/files")))
        return {};
    const QString info = filesDir.chopped(5) + QStringLiteral("info/") + fi.fileName()
                         + QStringLiteral(".trashinfo");
    return QFileInfo::exists(info) ? info : QString();
}

} // namespace

// ============================================================== FileJob

FileJob::FileJob(int id, Kind kind, QObject *parent)
    : QObject(parent), id(id), kind(kind)
{
}

void FileJob::cancel()
{
    QMutexLocker lock(&m_mutex);
    m_cancel = true;
    m_wait.wakeAll();
}

void FileJob::answerConflict(int action, bool applyAll)
{
    QMutexLocker lock(&m_mutex);
    m_answer = action;
    m_answerAll = applyAll;
    m_wait.wakeAll();
}

FileJob::Size FileJob::measure(const QString &path)
{
    Size s;
    struct stat st;
    if (::lstat(enc(path).constData(), &st) != 0)
        return s;
    s.items = 1;
    if (S_ISDIR(st.st_mode)) {
        QDirIterator it(path, QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System,
                        QDirIterator::Subdirectories);
        while (it.hasNext()) {
            it.next();
            ++s.items;
            const QFileInfo fi = it.fileInfo();
            if (fi.isFile() && !fi.isSymLink())
                s.bytes += fi.size();
        }
    } else if (S_ISREG(st.st_mode)) {
        s.bytes = st.st_size;
    }
    return s;
}

void FileJob::tick(const QString &current, bool force)
{
    if (!force && m_tick.isValid() && m_tick.elapsed() < 80)
        return;
    m_tick.restart();
    emit progress(id, m_doneBytes, m_totalBytes, m_doneItems, m_totalItems, current);
}

void FileJob::addError(const QString &path, const QString &what)
{
    errors << QStringLiteral("“%1”: %2").arg(QFileInfo(path).fileName(), what);
}

int FileJob::askConflict(const QString &src, const QString &dst)
{
    const bool srcDir = isRealDir(src);
    const bool dstDir = isRealDir(dst);
    const int cat = (srcDir && dstDir) ? 1 : (srcDir != dstDir) ? 2 : 0;
    if (m_remember[cat] != Ask)
        return m_remember[cat];

    const QFileInfo si(src), di(dst);
    QVariantMap info{
        {"name", di.fileName()},
        {"source", src},
        {"target", dst},
        {"folder", folderName(di.absolutePath())},
        {"srcIsDir", srcDir},
        {"dstIsDir", dstDir},
        {"srcSize", si.size()},
        {"dstSize", di.size()},
        {"srcModified", si.lastModified().toMSecsSinceEpoch()},
        {"dstModified", di.lastModified().toMSecsSinceEpoch()},
        {"mismatch", cat == 2},
    };

    QMutexLocker lock(&m_mutex);
    m_answer = Ask;
    emit conflict(id, info);
    while (m_answer == Ask && !m_cancel)
        m_wait.wait(&m_mutex);
    if (m_cancel)
        return CancelJob;
    int a = m_answer;
    if (cat == 2 && a == Replace)
        a = KeepBoth; // can't replace a folder with a file (or vice versa) safely
    if (m_answerAll)
        m_remember[cat] = a;
    if (a == CancelJob)
        m_cancel = true;
    return a;
}

void FileJob::run()
{
    m_tick.start();
    switch (kind) {
    case Copy: runCopy(); break;
    case Move: runMove(); break;
    case MovePairs: runMovePairs(); break;
    case Trash: runTrash(); break;
    case Delete: runDelete(); break;
    case Restore: runRestore(); break;
    }
    tick(QString(), true);
    emit finished(id);
}

// ---------------------------------------------------------------- copy

bool FileJob::copyFile(const QString &src, const QString &dst)
{
    QFile in(src);
    if (!in.open(QIODevice::ReadOnly)) {
        addError(src, errnoText(errno ? errno : EACCES));
        return false;
    }
    QFile out(dst);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        addError(src, QStringLiteral("Couldn't write: ") + errnoText(errno ? errno : EACCES));
        return false;
    }
    QByteArray buf(1 << 20, Qt::Uninitialized);
    const QString name = QFileInfo(src).fileName();
    while (true) {
        if (m_cancel) {
            out.close();
            QFile::remove(dst);
            return false;
        }
        const qint64 n = in.read(buf.data(), buf.size());
        if (n < 0) {
            addError(src, QStringLiteral("Read error"));
            out.close();
            QFile::remove(dst);
            return false;
        }
        if (n == 0)
            break;
        if (out.write(buf.constData(), n) != n) {
            addError(src, QStringLiteral("Couldn't write (disk full?)"));
            out.close();
            QFile::remove(dst);
            return false;
        }
        m_doneBytes += n;
        tick(name);
    }
    out.close();
    out.setPermissions(in.permissions());
    struct stat st;
    if (::stat(enc(src).constData(), &st) == 0)
        copyTimes(st, dst);
    return true;
}

bool FileJob::copyEntry(const QString &src, QString dst, bool topLevel, QString *finalDst)
{
    if (m_cancel)
        return false;
    struct stat st;
    if (::lstat(enc(src).constData(), &st) != 0) {
        addError(src, errnoText(errno));
        return false;
    }
    const bool srcDir = S_ISDIR(st.st_mode);
    bool merge = false;
    bool replaceFile = false;

    if (lexists(dst)) {
        const int a = askConflict(src, dst);
        if (a == CancelJob)
            return false;
        if (a == Skip) {
            const Size s = measure(src);
            m_doneBytes += s.bytes;
            m_doneItems += s.items;
            return false;
        }
        if (a == KeepBoth) {
            dst = uniquePath(QFileInfo(dst).absolutePath(), QFileInfo(dst).fileName(), srcDir, false);
        } else { // Replace / merge
            if (srcDir && isRealDir(dst))
                merge = true;
            else
                replaceFile = true;
        }
    }
    if (finalDst)
        *finalDst = dst;

    if (S_ISLNK(st.st_mode)) {
        QByteArray target(PATH_MAX, Qt::Uninitialized);
        const ssize_t len = ::readlink(enc(src).constData(), target.data(), target.size());
        if (len < 0) {
            addError(src, errnoText(errno));
            return false;
        }
        target.truncate(len);
        if (replaceFile)
            ::unlink(enc(dst).constData());
        if (::symlink(target.constData(), enc(dst).constData()) != 0) {
            addError(src, errnoText(errno));
            return false;
        }
        ++m_doneItems;
        return true;
    }

    if (srcDir) {
        if (!merge && ::mkdir(enc(dst).constData(), 0700) != 0) {
            addError(src, errnoText(errno));
            return false;
        }
        ++m_doneItems;
        const QStringList children = QDir(src).entryList(
            QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System, QDir::Name);
        bool ok = true;
        for (const QString &c : children) {
            if (m_cancel)
                return false;
            ok &= copyEntry(joinPath(src, c), joinPath(dst, c), false);
        }
        ::chmod(enc(dst).constData(), st.st_mode & 07777);
        copyTimes(st, dst);
        return ok;
    }

    if (S_ISREG(st.st_mode)) {
        bool ok;
        if (replaceFile) {
            // Write next to the target and swap in atomically, so a failed copy
            // never destroys the file being replaced.
            const QString tmp = dst + QStringLiteral(".kansio-part");
            ok = copyFile(src, tmp);
            if (ok && ::rename(enc(tmp).constData(), enc(dst).constData()) != 0) {
                addError(src, errnoText(errno));
                QFile::remove(tmp);
                ok = false;
            }
        } else {
            ok = copyFile(src, dst);
        }
        ++m_doneItems;
        return ok;
    }

    Q_UNUSED(topLevel)
    addError(src, QStringLiteral("Special files (sockets, devices) can't be copied"));
    return false;
}

void FileJob::runCopy()
{
    for (const QString &s : sources) {
        const Size sz = measure(s);
        m_totalBytes += sz.bytes;
        m_totalItems += sz.items;
    }
    for (const QString &src : sources) {
        if (m_cancel)
            break;
        const QString name = QFileInfo(src).fileName();
        if (isRealDir(src) && isInside(dest, src)) {
            addError(src, QStringLiteral("A folder can't be copied into itself"));
            continue;
        }
        QString dst = joinPath(dest, name);
        // Copying into the same folder makes a "(copy)" instead of asking.
        if (QFileInfo(src).absolutePath() == dest)
            dst = uniquePath(dest, name, isRealDir(src), true);
        QString final;
        const bool existed = lexists(dst);
        const bool ok = copyEntry(src, dst, true, &final);
        if (!final.isEmpty() && lexists(final)) {
            created << final;
            // Merged into / replaced something that was already there: undo must not touch it.
            if (!(existed && final == dst))
                undoable << final;
        }
        if (ok)
            ++doneCount;
        tick(name, true);
    }
}

// ---------------------------------------------------------------- move

bool FileJob::moveEntry(const QString &src, const QString &dstIn, QString *finalDst)
{
    QString dst = dstIn;
    if (lexists(dst)) {
        const int a = askConflict(src, dst);
        if (a == CancelJob || a == Skip) {
            m_doneItems += 1;
            return false;
        }
        if (a == KeepBoth) {
            dst = uniquePath(QFileInfo(dst).absolutePath(), QFileInfo(dst).fileName(), isRealDir(src), false);
        } else if (isRealDir(src) && isRealDir(dst)) {
            // Merge: move each child in, then drop the (hopefully empty) source folder.
            bool ok = true;
            const QStringList children = QDir(src).entryList(
                QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
            for (const QString &c : children) {
                if (m_cancel)
                    return false;
                QString f;
                ok &= moveEntry(joinPath(src, c), joinPath(dst, c), &f);
            }
            if (ok)
                ::rmdir(enc(src).constData());
            if (finalDst)
                *finalDst = dst;
            return ok;
        } else {
            // Replace a file: rename() over it is atomic on the same filesystem.
            if (isRealDir(dst)) {
                addError(src, QStringLiteral("Can't replace a folder with a file"));
                return false;
            }
        }
    }
    if (finalDst)
        *finalDst = dst;

    if (::rename(enc(src).constData(), enc(dst).constData()) == 0) {
        m_doneItems += 1;
        m_doneBytes += measure(dst).bytes; // keeps the bar honest for mixed jobs
        return true;
    }
    if (errno != EXDEV) {
        addError(src, errnoText(errno));
        return false;
    }
    // Different drive: copy, then remove the original only if everything copied.
    const int errorsBefore = errors.size();
    if (lexists(dst) && !isRealDir(dst))
        ::unlink(enc(dst).constData());
    if (!copyEntry(src, dst, true) || errors.size() != errorsBefore || m_cancel)
        return false;
    return removeRecursive(src);
}

void FileJob::runMove()
{
    for (const QString &s : sources) {
        const Size sz = measure(s);
        m_totalBytes += sz.bytes;
        m_totalItems += sz.items;
    }
    for (const QString &src : sources) {
        if (m_cancel)
            break;
        const QString name = QFileInfo(src).fileName();
        const QString dst = joinPath(dest, name);
        if (src == dst)
            continue; // already there
        if (isRealDir(src) && isInside(dest, src)) {
            addError(src, QStringLiteral("A folder can't be moved into itself"));
            continue;
        }
        QString final;
        const bool existed = lexists(dst);
        if (moveEntry(src, dst, &final)) {
            if (!(existed && final == dst))
                moved << PathPair(src, final);
            created << final;
            ++doneCount;
        }
        tick(name, true);
    }
}

void FileJob::runMovePairs()
{
    m_totalItems = pairs.size();
    for (const PathPair &p : pairs) {
        if (m_cancel)
            break;
        if (!lexists(p.first)) {
            addError(p.first, QStringLiteral("It no longer exists"));
            continue;
        }
        QDir().mkpath(QFileInfo(p.second).absolutePath());
        QString target = p.second;
        if (lexists(target))
            target = uniquePath(QFileInfo(target).absolutePath(), QFileInfo(target).fileName(),
                                isRealDir(p.first), false);
        QString final;
        if (moveEntry(p.first, target, &final)) {
            moved << PathPair(p.first, final);
            created << final;
            ++doneCount;
        }
        tick(QFileInfo(p.first).fileName(), true);
    }
}

// ---------------------------------------------------------------- delete

bool FileJob::removeRecursive(const QString &path)
{
    if (m_cancel)
        return false;
    struct stat st;
    if (::lstat(enc(path).constData(), &st) != 0)
        return true; // already gone
    if (S_ISDIR(st.st_mode)) {
        bool ok = true;
        const QStringList children = QDir(path).entryList(
            QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
        for (const QString &c : children)
            ok &= removeRecursive(joinPath(path, c));
        if (!ok)
            return false;
        if (::rmdir(enc(path).constData()) != 0) {
            addError(path, errnoText(errno));
            return false;
        }
    } else if (::unlink(enc(path).constData()) != 0) {
        addError(path, errnoText(errno));
        return false;
    }
    ++m_doneItems;
    tick(QFileInfo(path).fileName());
    return true;
}

void FileJob::runDelete()
{
    for (const QString &s : sources)
        m_totalItems += measure(s).items;
    for (const QString &s : sources) {
        if (m_cancel)
            break;
        const QString info = trashInfoFor(s);
        if (removeRecursive(s)) {
            ++doneCount;
            // Deleted from the trash: drop its .trashinfo too.
            if (!info.isEmpty())
                ::unlink(enc(info).constData());
        }
    }
}

// ---------------------------------------------------------------- trash (freedesktop.org spec)

bool FileJob::trashOne(const QString &path, TrashedItem &out)
{
    struct stat st;
    if (::lstat(enc(path).constData(), &st) != 0) {
        addError(path, errnoText(errno));
        return false;
    }

    const QString home = homeTrashDir();
    ensureDir(home + QStringLiteral("/files"), 0700);
    ensureDir(home + QStringLiteral("/info"), 0700);

    QString trashDir = home;
    QString infoPath = path; // absolute for the home trash
    struct stat hst;
    if (::stat(enc(home).constData(), &hst) != 0 || hst.st_dev != st.st_dev) {
        // Another drive: use $topdir/.Trash/$uid if the admin set it up, else $topdir/.Trash-$uid.
        const QString top = QStorageInfo(QFileInfo(path).absolutePath()).rootPath();
        const QString uid = QString::number(::getuid());
        const QString shared = joinPath(top, QStringLiteral(".Trash"));
        struct stat sst;
        if (::lstat(enc(shared).constData(), &sst) == 0 && S_ISDIR(sst.st_mode)
            && (sst.st_mode & S_ISVTX)) {
            trashDir = joinPath(shared, uid);
        } else {
            trashDir = joinPath(top, QStringLiteral(".Trash-") + uid);
        }
        if (!ensureDir(trashDir + QStringLiteral("/files"), 0700)
            || !ensureDir(trashDir + QStringLiteral("/info"), 0700)) {
            addError(path, QStringLiteral("This drive has no trash (try Delete permanently)"));
            return false;
        }
        infoPath = path.mid(top.endsWith(QLatin1Char('/')) ? top.size() : top.size() + 1);
    }

    // Reserve a unique name by creating the .trashinfo exclusively.
    const QString name = QFileInfo(path).fileName();
    const auto [base, ext] = splitName(name, S_ISDIR(st.st_mode));
    QString slot, infoFile;
    for (int n = 1; n < 100000; ++n) {
        slot = n == 1 ? name : QStringLiteral("%1.%2%3").arg(base).arg(n).arg(ext);
        infoFile = trashDir + QStringLiteral("/info/") + slot + QStringLiteral(".trashinfo");
        if (lexists(trashDir + QStringLiteral("/files/") + slot))
            continue;
        const int fd = ::open(enc(infoFile).constData(), O_WRONLY | O_CREAT | O_EXCL, 0600);
        if (fd < 0) {
            if (errno == EEXIST)
                continue;
            addError(path, errnoText(errno));
            return false;
        }
        const QByteArray body = "[Trash Info]\nPath="
            + QUrl::toPercentEncoding(infoPath, "/") + "\nDeletionDate="
            + QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-ddThh:mm:ss")).toLatin1()
            + "\n";
        const bool wrote = ::write(fd, body.constData(), body.size()) == body.size();
        ::close(fd);
        if (!wrote) {
            ::unlink(enc(infoFile).constData());
            addError(path, QStringLiteral("Couldn't write to the trash"));
            return false;
        }
        break;
    }

    const QString target = trashDir + QStringLiteral("/files/") + slot;
    if (::rename(enc(path).constData(), enc(target).constData()) != 0) {
        const int e = errno;
        ::unlink(enc(infoFile).constData());
        addError(path, errnoText(e));
        return false;
    }
    out = {path, target, infoFile};
    return true;
}

void FileJob::runTrash()
{
    m_totalItems = sources.size();
    for (const QString &s : sources) {
        if (m_cancel)
            break;
        TrashedItem t;
        if (trashOne(s, t)) {
            trashed << t;
            ++doneCount;
        }
        ++m_doneItems;
        tick(QFileInfo(s).fileName());
    }
}

void FileJob::runRestore()
{
    m_totalItems = restoreItems.size();
    for (const TrashedItem &t : restoreItems) {
        if (m_cancel)
            break;
        if (!lexists(t.trashFile)) {
            addError(t.original, QStringLiteral("It's no longer in the trash"));
            continue;
        }
        QDir().mkpath(QFileInfo(t.original).absolutePath());
        QString target = t.original;
        if (lexists(target))
            target = uniquePath(QFileInfo(target).absolutePath(), QFileInfo(target).fileName(),
                                isRealDir(t.trashFile), false);
        if (::rename(enc(t.trashFile).constData(), enc(target).constData()) != 0) {
            addError(t.original, errnoText(errno));
            continue;
        }
        ::unlink(enc(t.infoFile).constData());
        created << target;
        ++doneCount;
        ++m_doneItems;
        tick(QFileInfo(target).fileName());
    }
}

// ============================================================== JobListModel

QVariant JobListModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_rows.size())
        return {};
    const Row &r = m_rows.at(index.row());
    switch (role) {
    case JobIdRole: return r.id;
    case KindRole: return r.kind;
    case LabelRole: return r.label;
    case DetailRole: return r.detail;
    case ProgressRole: return r.progress;
    case ShownRole: return r.shown;
    }
    return {};
}

QHash<int, QByteArray> JobListModel::roleNames() const
{
    return {{JobIdRole, "jobId"}, {KindRole, "kind"}, {LabelRole, "label"},
            {DetailRole, "detail"}, {ProgressRole, "progress"}, {ShownRole, "shown"}};
}

int JobListModel::indexOf(int id) const
{
    for (int i = 0; i < m_rows.size(); ++i)
        if (m_rows.at(i).id == id)
            return i;
    return -1;
}

void JobListModel::add(const Row &r)
{
    beginInsertRows({}, m_rows.size(), m_rows.size());
    m_rows.push_back(r);
    endInsertRows();
    emit countChanged();
}

void JobListModel::update(int id, const QString &detail, double progress)
{
    const int i = indexOf(id);
    if (i < 0)
        return;
    m_rows[i].detail = detail;
    m_rows[i].progress = progress;
    emit dataChanged(index(i), index(i), {DetailRole, ProgressRole});
}

void JobListModel::remove(int id)
{
    const int i = indexOf(id);
    if (i < 0)
        return;
    beginRemoveRows({}, i, i);
    m_rows.removeAt(i);
    endRemoveRows();
    emit countChanged();
}

void JobListModel::reveal(qint64 now, qint64 after)
{
    for (int i = 0; i < m_rows.size(); ++i) {
        if (!m_rows[i].shown && now - m_rows[i].started >= after) {
            m_rows[i].shown = true;
            emit dataChanged(index(i), index(i), {ShownRole});
        }
    }
}

// ============================================================== FileOps

FileOps::FileOps(QObject *parent)
    : QObject(parent)
{
    m_clock.start();
    // Quick jobs finish before this fires, so they never flash a progress card.
    m_revealTimer.setInterval(100);
    connect(&m_revealTimer, &QTimer::timeout, this, [this] {
        m_jobs.reveal(m_clock.elapsed(), 350);
        if (m_running.isEmpty())
            m_revealTimer.stop();
    });

    if (auto *cb = QGuiApplication::clipboard()) {
        connect(cb, &QClipboard::dataChanged, this, &FileOps::readClipboard);
        readClipboard();
    }
}

FileOps::~FileOps()
{
    for (FileJob *j : std::as_const(m_running))
        j->cancel();
}

QString FileOps::undoLabel() const
{
    return m_undo.isEmpty() ? QString() : m_undo.last().label;
}

void FileOps::pushUndo(const UndoEntry &e)
{
    m_undo.push_back(e);
    while (m_undo.size() > 30)
        m_undo.removeFirst();
    emit undoChanged();
}

// ---------------------------------------------------------------- clipboard

void FileOps::setClipboard(const QStringList &paths, bool cut)
{
    if (paths.isEmpty())
        return;
    auto *mime = new QMimeData;
    QList<QUrl> urls;
    QByteArray gnome = cut ? "cut" : "copy";
    for (const QString &p : paths) {
        const QUrl u = QUrl::fromLocalFile(p);
        urls << u;
        gnome += '\n' + u.toEncoded();
    }
    mime->setUrls(urls);
    mime->setData(QStringLiteral("x-special/gnome-copied-files"), gnome);
    mime->setData(QStringLiteral("application/x-kde-cutselection"), cut ? "1" : "0");
    mime->setText(paths.join(QLatin1Char('\n')));
    QGuiApplication::clipboard()->setMimeData(mime);
    // Wayland may deliver dataChanged late; reflect our own change right away.
    m_clipPaths = paths;
    m_clipCut = cut;
    emit clipboardChanged();
}

void FileOps::readClipboard()
{
    const QMimeData *mime = QGuiApplication::clipboard()->mimeData();
    QStringList paths;
    bool cut = false;
    if (mime) {
        const QString gnomeType = QStringLiteral("x-special/gnome-copied-files");
        if (mime->hasFormat(gnomeType)) {
            const QList<QByteArray> lines = mime->data(gnomeType).split('\n');
            cut = !lines.isEmpty() && lines.first().trimmed() == "cut";
            for (int i = 1; i < lines.size(); ++i) {
                const QUrl u = QUrl::fromEncoded(lines.at(i).trimmed());
                if (u.isLocalFile())
                    paths << u.toLocalFile();
            }
        } else if (mime->hasUrls()) {
            for (const QUrl &u : mime->urls())
                if (u.isLocalFile())
                    paths << u.toLocalFile();
            cut = mime->data(QStringLiteral("application/x-kde-cutselection")).trimmed() == "1";
        }
    }
    if (paths != m_clipPaths || cut != m_clipCut) {
        m_clipPaths = paths;
        m_clipCut = cut;
        emit clipboardChanged();
    }
}

int FileOps::paste(const QString &destDir)
{
    if (m_clipPaths.isEmpty())
        return -1;
    const QStringList paths = m_clipPaths;
    if (m_clipCut) {
        // A cut can only be pasted once.
        QGuiApplication::clipboard()->clear();
        m_clipPaths.clear();
        m_clipCut = false;
        emit clipboardChanged();
        return move(paths, destDir);
    }
    return copy(paths, destDir);
}

// ---------------------------------------------------------------- jobs

int FileOps::start(FileJob *job, const QString &label)
{
    const int id = job->id;
    m_running.insert(id, job);
    static const char *kinds[] = {"copy", "move", "move", "trash", "delete", "restore"};
    JobListModel::Row row;
    row.id = id;
    row.kind = QString::fromLatin1(kinds[job->kind]);
    row.label = label;
    row.progress = -1;
    row.started = m_clock.elapsed();
    m_jobs.add(row);
    m_revealTimer.start();

    connect(job, &FileJob::progress, this, &FileOps::onProgress, Qt::QueuedConnection);
    connect(job, &FileJob::conflict, this, &FileOps::conflict, Qt::QueuedConnection);
    connect(job, &FileJob::finished, this, &FileOps::onFinished, Qt::QueuedConnection);
    (void)QtConcurrent::run([job] { job->run(); });
    return id;
}

void FileOps::onProgress(int id, qint64 doneBytes, qint64 totalBytes, int doneItems, int totalItems,
                         const QString &current)
{
    double p = -1;
    QString detail;
    if (totalBytes > 0) {
        p = double(doneBytes) / double(totalBytes);
        const QLocale c = QLocale::c();
        auto fmt = [&c](qint64 b) {
            if (b < 1000) return QStringLiteral("%1 B").arg(b);
            const char *u[] = {"kB", "MB", "GB", "TB"};
            double v = b; int i = -1;
            while (v >= 1000 && i < 3) { v /= 1000; ++i; }
            return QStringLiteral("%1 %2").arg(c.toString(v, 'f', v < 10 ? 1 : 0), QString::fromLatin1(u[i]));
        };
        detail = QStringLiteral("%1 of %2").arg(fmt(doneBytes), fmt(totalBytes));
    } else if (totalItems > 0) {
        p = double(doneItems) / double(totalItems);
        detail = QStringLiteral("%1 of %2").arg(doneItems).arg(totalItems);
    }
    if (!current.isEmpty())
        detail = current + QStringLiteral("  ·  ") + detail;
    m_jobs.update(id, detail, std::min(1.0, p));
}

void FileOps::onFinished(int id)
{
    FileJob *job = m_running.take(id);
    if (!job)
        return;
    m_jobs.remove(id);

    const int n = job->doneCount;
    const bool cancelled = job->cancelled();
    QString kind;
    switch (job->kind) {
    case FileJob::Copy:
        kind = QStringLiteral("copy");
        if (job->recordUndo && !job->undoable.isEmpty())
            pushUndo({UndoEntry::Copy, QStringLiteral("Undo copy"), job->undoable, {}, {}});
        break;
    case FileJob::Move:
    case FileJob::MovePairs:
        kind = QStringLiteral("move");
        if (job->recordUndo && !job->moved.isEmpty())
            pushUndo({UndoEntry::Move, QStringLiteral("Undo move"), {}, job->moved, {}});
        if (job->kind == FileJob::Move && n > 0 && job->errors.isEmpty())
            emit message(QStringLiteral("Moved %1 to %2")
                             .arg(n == 1 && !job->created.isEmpty()
                                      ? QStringLiteral("“%1”").arg(QFileInfo(job->created.first()).fileName())
                                      : itemsText(n),
                                  folderName(job->dest)),
                         job->recordUndo, false);
        break;
    case FileJob::Trash:
        kind = QStringLiteral("trash");
        if (!job->trashed.isEmpty()) {
            if (job->recordUndo)
                pushUndo({UndoEntry::Trash, QStringLiteral("Undo move to Trash"), {}, {}, job->trashed});
            const QString what = job->trashed.size() == 1
                ? QStringLiteral("“%1”").arg(QFileInfo(job->trashed.first().original).fileName())
                : itemsText(job->trashed.size());
            emit message(QStringLiteral("Moved %1 to Trash").arg(what), job->recordUndo, false);
        }
        break;
    case FileJob::Delete:
        kind = QStringLiteral("delete");
        if (n > 0 && job->errors.isEmpty())
            emit message(QStringLiteral("Deleted %1").arg(itemsText(n)), false, false);
        break;
    case FileJob::Restore:
        kind = QStringLiteral("restore");
        if (job->announce && n > 0 && job->errors.isEmpty())
            emit message(n == 1 ? QStringLiteral("Restored “%1” to %2")
                                      .arg(QFileInfo(job->created.first()).fileName(),
                                           folderName(QFileInfo(job->created.first()).absolutePath()))
                                : QStringLiteral("Restored %1").arg(itemsText(n)),
                         false, false);
        break;
    }

    if (!job->errors.isEmpty()) {
        QString text = QStringLiteral("Couldn't finish: ") + job->errors.first();
        if (job->errors.size() > 1)
            text += QStringLiteral(" (and %1 more)").arg(job->errors.size() - 1);
        emit message(text, false, true);
    } else if (cancelled) {
        emit message(n == 0 ? QStringLiteral("Cancelled")
                            : QStringLiteral("Cancelled — %1 done before stopping").arg(itemsText(n)),
                     n > 0 && job->recordUndo && (job->kind == FileJob::Copy || job->kind == FileJob::Move),
                     false);
    }

    QString dest = job->dest;
    if (dest.isEmpty() && !job->created.isEmpty())
        dest = QFileInfo(job->created.first()).absolutePath();
    emit jobDone(id, kind, dest, job->created);
    job->deleteLater();
}

int FileOps::copy(const QStringList &paths, const QString &destDir)
{
    if (paths.isEmpty())
        return -1;
    auto *job = new FileJob(m_nextId++, FileJob::Copy, this);
    job->sources = paths;
    job->dest = QDir::cleanPath(destDir);
    return start(job, QStringLiteral("Copying %1 to %2").arg(describe(paths), folderName(job->dest)));
}

int FileOps::move(const QStringList &paths, const QString &destDir)
{
    if (paths.isEmpty())
        return -1;
    auto *job = new FileJob(m_nextId++, FileJob::Move, this);
    job->sources = paths;
    job->dest = QDir::cleanPath(destDir);
    return start(job, QStringLiteral("Moving %1 to %2").arg(describe(paths), folderName(job->dest)));
}

int FileOps::trash(const QStringList &paths)
{
    if (paths.isEmpty())
        return -1;
    auto *job = new FileJob(m_nextId++, FileJob::Trash, this);
    job->sources = paths;
    return start(job, QStringLiteral("Moving %1 to Trash").arg(describe(paths)));
}

int FileOps::deletePermanently(const QStringList &paths)
{
    if (paths.isEmpty())
        return -1;
    auto *job = new FileJob(m_nextId++, FileJob::Delete, this);
    job->sources = paths;
    return start(job, QStringLiteral("Deleting %1").arg(describe(paths)));
}

int FileOps::restore(const QStringList &trashPaths)
{
    QList<TrashedItem> items;
    for (const QString &p : trashPaths) {
        const QString info = trashInfoFor(p);
        if (info.isEmpty())
            continue;
        QFile f(info);
        if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
            continue;
        QString orig;
        while (!f.atEnd()) {
            const QByteArray line = f.readLine().trimmed();
            if (line.startsWith("Path="))
                orig = QUrl::fromPercentEncoding(line.mid(5));
        }
        if (orig.isEmpty())
            continue;
        if (!orig.startsWith(QLatin1Char('/'))) {
            // Relative to the drive root holding this .Trash-$uid / .Trash/$uid.
            const QString td = QFileInfo(QFileInfo(p).absolutePath()).absolutePath();
            int cut = td.lastIndexOf(QLatin1String("/.Trash-"));
            if (cut < 0)
                cut = td.lastIndexOf(QLatin1String("/.Trash/"));
            orig = (cut >= 0 ? td.left(cut) : QString()) + QLatin1Char('/') + orig;
        }
        items << TrashedItem{orig, p, info};
    }
    if (items.isEmpty())
        return -1;
    auto *job = new FileJob(m_nextId++, FileJob::Restore, this);
    job->restoreItems = items;
    job->recordUndo = false;
    job->announce = true;
    return start(job, QStringLiteral("Restoring %1").arg(itemsText(items.size())));
}

int FileOps::emptyTrash()
{
    QStringList all;
    for (const QString &td : FsHelper::trashDirs()) {
        const QDir files(td + QStringLiteral("/files"));
        for (const QString &n : files.entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System))
            all << files.absoluteFilePath(n);
        // Orphaned .trashinfo files (their file is already gone).
        const QDir info(td + QStringLiteral("/info"));
        for (const QString &n : info.entryList({QStringLiteral("*.trashinfo")}, QDir::Files | QDir::Hidden))
            if (!lexists(files.absoluteFilePath(n.chopped(10))))
                QFile::remove(info.absoluteFilePath(n));
    }
    if (all.isEmpty())
        return -1;
    auto *job = new FileJob(m_nextId++, FileJob::Delete, this);
    job->sources = all;
    return start(job, QStringLiteral("Emptying the Trash"));
}

void FileOps::cancel(int jobId)
{
    if (FileJob *j = m_running.value(jobId))
        j->cancel();
}

void FileOps::resolveConflict(int jobId, int action, bool applyAll)
{
    if (FileJob *j = m_running.value(jobId))
        j->answerConflict(action, applyAll);
}

// ---------------------------------------------------------------- quick ops

QString FileOps::validateName(const QString &dir, const QString &name, const QString &currentName) const
{
    const QString n = name.trimmed();
    if (n.isEmpty())
        return QStringLiteral("The name can't be empty");
    if (n.contains(QLatin1Char('/')))
        return QStringLiteral("Names can't contain “/”");
    if (n == QLatin1String(".") || n == QLatin1String(".."))
        return QStringLiteral("“%1” isn't a valid name").arg(n);
    if (enc(n).size() > 255)
        return QStringLiteral("The name is too long");
    if (n != currentName && lexists(joinPath(dir, n))) {
        // Case-only renames on case-sensitive filesystems are fine; anything else clashes.
        return QStringLiteral("Something called “%1” is already here").arg(n);
    }
    return {};
}

QString FileOps::rename(const QString &path, const QString &newNameIn)
{
    const QString newName = newNameIn.trimmed();
    const QFileInfo fi(path);
    const QString dir = fi.absolutePath();
    if (newName == fi.fileName())
        return {};
    const QString err = validateName(dir, newName, fi.fileName());
    if (!err.isEmpty())
        return err;
    const QString target = joinPath(dir, newName);
    if (::rename(enc(path).constData(), enc(target).constData()) != 0)
        return errnoText(errno);
    pushUndo({UndoEntry::Rename, QStringLiteral("Undo rename"), {}, {PathPair(path, target)}, {}});
    return {};
}

QString FileOps::createFolder(const QString &dir)
{
    QString path = joinPath(dir, QStringLiteral("New folder"));
    for (int n = 2; lexists(path) && n < 10000; ++n)
        path = joinPath(dir, QStringLiteral("New folder %1").arg(n));
    if (::mkdir(enc(path).constData(), 0755) != 0) {
        emit message(QStringLiteral("Couldn't create a folder here: ") + errnoText(errno), false, true);
        return {};
    }
    pushUndo({UndoEntry::NewFolder, QStringLiteral("Undo new folder"), {path}, {}, {}});
    return path;
}

void FileOps::undo()
{
    if (m_undo.isEmpty())
        return;
    const UndoEntry e = m_undo.takeLast();
    emit undoChanged();

    switch (e.type) {
    case UndoEntry::Rename: {
        const PathPair p = e.pairs.first();
        if (lexists(p.first)) {
            emit message(QStringLiteral("Can't undo: “%1” exists again").arg(QFileInfo(p.first).fileName()),
                         false, true);
            return;
        }
        if (::rename(enc(p.second).constData(), enc(p.first).constData()) != 0) {
            emit message(QStringLiteral("Can't undo the rename: ") + errnoText(errno), false, true);
            return;
        }
        emit jobDone(-1, QStringLiteral("undo"), QFileInfo(p.first).absolutePath(), {p.first});
        return;
    }
    case UndoEntry::Links: {
        for (const QString &p : e.paths) {
            struct stat st;
            if (::lstat(enc(p).constData(), &st) == 0 && S_ISLNK(st.st_mode))
                ::unlink(enc(p).constData());
        }
        return;
    }
    case UndoEntry::NewFolder: {
        const QString p = e.paths.first();
        if (::rmdir(enc(p).constData()) != 0)
            emit message(QStringLiteral("Can't undo: the folder isn't empty anymore"), false, true);
        return;
    }
    case UndoEntry::Copy: {
        // Copies go to the trash rather than being deleted, just in case.
        auto *job = new FileJob(m_nextId++, FileJob::Trash, this);
        job->sources = e.paths;
        job->recordUndo = false;
        start(job, QStringLiteral("Undoing copy"));
        return;
    }
    case UndoEntry::Move: {
        auto *job = new FileJob(m_nextId++, FileJob::MovePairs, this);
        for (const PathPair &p : e.pairs)
            job->pairs << PathPair(p.second, p.first);
        job->recordUndo = false;
        job->dest = QFileInfo(e.pairs.first().first).absolutePath();
        start(job, QStringLiteral("Moving %1 back").arg(itemsText(e.pairs.size())));
        return;
    }
    case UndoEntry::Trash: {
        auto *job = new FileJob(m_nextId++, FileJob::Restore, this);
        job->restoreItems = e.trashed;
        job->recordUndo = false;
        job->dest = QFileInfo(e.trashed.first().original).absolutePath();
        start(job, QStringLiteral("Restoring %1").arg(itemsText(e.trashed.size())));
        return;
    }
    }
}

namespace {
QStringList localPaths(const QStringList &urls)
{
    QStringList out;
    for (const QString &u : urls) {
        const QUrl url(u);
        if (url.isLocalFile())
            out << QDir::cleanPath(url.toLocalFile());
        else if (u.startsWith(QLatin1Char('/')))
            out << QDir::cleanPath(u);
    }
    return out;
}
} // namespace

QString FileOps::uriList(const QStringList &paths) const
{
    QString out;
    for (const QString &p : paths)
        out += QString::fromUtf8(QUrl::fromLocalFile(p).toEncoded()) + QStringLiteral("\r\n");
    return out;
}

int FileOps::dropAction(const QStringList &urls, const QString &destDir, int modifiers) const
{
    const QStringList paths = localPaths(urls);
    if (paths.isEmpty())
        return 0;
    if (FsHelper::isTrashPath(destDir)) {
        // From the trash into the trash: nothing to do.
        for (const QString &p : paths)
            if (!p.contains(QLatin1String("/Trash/files/")) && !p.contains(QLatin1String("/.Trash")))
                return 4;
        return 0;
    }
    if (!isRealDir(destDir))
        return 0;
    const bool ctrl = modifiers & Qt::ControlModifier;
    const bool shift = modifiers & Qt::ShiftModifier;
    if (ctrl && shift)
        return 3;
    bool allHere = true;
    for (const QString &p : paths) {
        if (QFileInfo(p).absolutePath() != destDir)
            allHere = false;
        // Dropping a folder into itself or below it is never allowed.
        if (isRealDir(p) && isInside(destDir, p))
            return 0;
    }
    if (ctrl)
        return 1;
    if (allHere)
        return 0; // dropped back where it came from
    if (shift)
        return 2;
    struct stat a, b;
    if (::stat(enc(paths.first()).constData(), &a) == 0 && ::stat(enc(destDir).constData(), &b) == 0
        && a.st_dev == b.st_dev)
        return 2;
    return 1;
}

int FileOps::drop(const QStringList &urls, const QString &destDir, int modifiers)
{
    const QStringList paths = localPaths(urls);
    if (paths.isEmpty()) {
        emit message(QStringLiteral("Only files and folders can be dropped here"), false, true);
        return 0;
    }
    const int action = dropAction(urls, destDir, modifiers);
    switch (action) {
    case 1: copy(paths, destDir); break;
    case 2: move(paths, destDir); break;
    case 4: trash(paths); break;
    case 3: {
        QStringList made;
        for (const QString &p : paths) {
            QString target = joinPath(destDir, QFileInfo(p).fileName());
            if (lexists(target))
                target = uniquePath(destDir, QFileInfo(p).fileName(), isRealDir(p), false);
            if (::symlink(enc(p).constData(), enc(target).constData()) == 0)
                made << target;
            else
                emit message(QStringLiteral("Couldn't create a link: ") + errnoText(errno), false, true);
        }
        if (!made.isEmpty()) {
            pushUndo({UndoEntry::Links, QStringLiteral("Undo link"), made, {}, {}});
            emit jobDone(-1, QStringLiteral("link"), destDir, made);
        }
        break;
    }
    default: break;
    }
    return action;
}

bool FileOps::openTerminal(const QString &dir)
{
    QStringList candidates;
    const QString env = qEnvironmentVariable("TERMINAL");
    if (!env.isEmpty())
        candidates << env;
    candidates << QStringLiteral("kitty") << QStringLiteral("foot") << QStringLiteral("alacritty")
               << QStringLiteral("wezterm") << QStringLiteral("ghostty") << QStringLiteral("konsole")
               << QStringLiteral("gnome-terminal") << QStringLiteral("xterm");
    for (const QString &c : candidates) {
        const QString exe = QStandardPaths::findExecutable(c);
        if (exe.isEmpty())
            continue;
        QStringList args;
        if (c == QLatin1String("wezterm"))
            args << QStringLiteral("start") << QStringLiteral("--cwd") << dir;
        if (QProcess::startDetached(exe, args, dir))
            return true;
    }
    emit message(QStringLiteral("No terminal found. Set $TERMINAL to your terminal."), false, true);
    return false;
}
