#include "fileops.h"
#include "outside.h"
#include "fshelper.h"

#include <QClipboard>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QMap>
#include <QMimeData>
#include <QProcess>
#include <climits>
#include <cstdio>
#include <dirent.h>
#include <QRegularExpression>
#include <QPointer>
#include <QRandomGenerator>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QThread>
#include <QUrl>
#include <QtConcurrent/QtConcurrentRun>

#include <archive.h>
#include <archive_entry.h>
#include <algorithm>
#include <cerrno>
#include <cmath>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <linux/fs.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <grp.h>
#include <pwd.h>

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

constexpr qint64 kBigJob = 64 << 20;
constexpr qint64 kChunk = 1 << 20;
constexpr qint64 kSteady = 16 << 20;

// The physical drives behind a path: "nvme0n1" for any partition or encrypted volume on it,
// or the share's name for a network folder.
QStringList drivesOf(const QString &path)
{
    // Nearest folder that exists (a destination may not yet)
    QString at = path;
    while (!QFileInfo::exists(at) && at != QLatin1String("/"))
        at = QFileInfo(at).absolutePath();
    const QString device = QString::fromLocal8Bit(QStorageInfo(at).device());
    QStringList out, todo;
    const QString node = QFileInfo(device).canonicalFilePath(); // /dev/mapper/x -> /dev/dm-0
    if (node.startsWith(QLatin1String("/dev/")))
        todo << node.mid(5);
    for (int i = 0; i < todo.size() && i < 64; ++i) {
        const QString sys = QFileInfo(QStringLiteral("/sys/class/block/") + todo[i]).canonicalFilePath();
        if (sys.isEmpty()) {
            out << todo[i];
            continue;
        }
        const QStringList under = QDir(sys + QStringLiteral("/slaves")).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
        if (!under.isEmpty())
            todo << under;
        else if (QFile::exists(sys + QStringLiteral("/partition")))
            out << QFileInfo(QFileInfo(sys).path()).fileName();
        else
            out << QFileInfo(sys).fileName();
    }
    out.removeDuplicates();
    return out.isEmpty() ? QStringList{device} : out;
}

bool onUsb(const QString &path)
{
    for (const QString &d : drivesOf(path))
        if (QFileInfo(QStringLiteral("/sys/class/block/") + d).canonicalFilePath().contains(QLatin1String("/usb")))
            return true;
    return false;
}

dev_t deviceOf(const QString &path)
{
    struct stat st;
    return ::lstat(enc(path).constData(), &st) == 0 ? st.st_dev : 0;
}

// XXH64 (Yann Collet, public algorithm): quick enough to never hold a copy up.
quint64 hash64(const char *data, size_t len)
{
    constexpr quint64 P1 = 11400714785074694791ull, P2 = 14029467366897019727ull, P3 = 1609587929392839161ull,
                      P4 = 9650029242287828579ull, P5 = 2870177450012600261ull;
    auto rot = [](quint64 v, int n) { return (v << n) | (v >> (64 - n)); };
    auto r64 = [](const char *p) { quint64 v; std::memcpy(&v, p, 8); return v; };
    auto r32 = [](const char *p) { quint32 v; std::memcpy(&v, p, 4); return quint64(v); };
    auto round = [&](quint64 acc, quint64 in) { return rot(acc + in * P2, 31) * P1; };
    const char *p = data, *end = data + len;
    quint64 h;
    if (len >= 32) {
        quint64 a = P1 + P2, b = P2, c = 0, d = 0 - P1;
        for (; p + 32 <= end; p += 32) {
            a = round(a, r64(p));
            b = round(b, r64(p + 8));
            c = round(c, r64(p + 16));
            d = round(d, r64(p + 24));
        }
        h = rot(a, 1) + rot(b, 7) + rot(c, 12) + rot(d, 18);
        for (quint64 v : {a, b, c, d})
            h = (h ^ round(0, v)) * P1 + P4;
    } else {
        h = P5;
    }
    h += len;
    for (; p + 8 <= end; p += 8)
        h = rot(h ^ round(0, r64(p)), 27) * P1 + P4;
    if (p + 4 <= end) {
        h = rot(h ^ (r32(p) * P1), 23) * P2 + P3;
        p += 4;
    }
    for (; p < end; ++p)
        h = rot(h ^ (quint8(*p) * P5), 11) * P1;
    h = (h ^ (h >> 33)) * P2;
    h = (h ^ (h >> 29)) * P3;
    return h ^ (h >> 32);
}

// Reads until the buffer is full or the file ends. -1: error.
qint64 readFull(QFile &f, char *buf, qint64 size)
{
    qint64 got = 0;
    while (got < size) {
        const qint64 n = f.read(buf + got, size - got);
        if (n < 0)
            return -1;
        if (n == 0)
            break;
        got += n;
    }
    return got;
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

void FileJob::setPaused(bool on)
{
    QMutexLocker lock(&m_mutex);
    m_paused = on;
    m_wait.wakeAll();
}

void FileJob::go()
{
    QMutexLocker lock(&m_mutex);
    m_go = true;
    m_wait.wakeAll();
}

bool FileJob::stopped()
{
    if (m_paused) {
        QMutexLocker lock(&m_mutex);
        while (m_paused && !m_cancel)
            m_wait.wait(&m_mutex);
    }
    return m_cancel;
}

bool FileJob::takeTurn(qint64 bytes, const QStringList &paths)
{
    // Small ones are over before a queue would make any sense.
    qint64 big = kBigJob;
#ifdef KANSIO_TESTS
    if (TestHooks::bigJob > 0)
        big = TestHooks::bigJob;
#endif
    if (!mayQueue || bytes < big)
        return !m_cancel;
    QStringList drives;
    for (const QString &p : paths) {
        for (const QString &d : drivesOf(p))
            if (!drives.contains(d))
                drives << d;
    }
    QMutexLocker lock(&m_mutex);
    emit turnWanted(id, drives);
    while (!m_go && !m_cancel)
        m_wait.wait(&m_mutex);
    return !m_cancel;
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
    // Reading back is the second half of the work.
    const double share = verify && m_totalBytes > 0 ? double(m_doneBytes + m_checkedBytes) / (2.0 * double(m_totalBytes)) : -1;
    emit progress(id, m_doneBytes, m_totalBytes, m_doneItems, m_totalItems, current, share);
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
    return askConflictInfo(info, cat);
}

int FileJob::askConflictInfo(const QVariantMap &info, int cat)
{
    if (m_remember[cat] != Ask)
        return m_remember[cat];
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
    case Extract: runExtract(); break;
    case Compress: runCompress(); break;
    case Sync: runSync(); break;
    case Swap: runTrash(); runRestore(); break;
    }
    tick(QString(), true);
    emit finished(id);
}

// ---------------------------------------------------------------- copy

bool FileJob::cloneFile(int from, int to)
{
#ifdef KANSIO_TESTS
    if (TestHooks::noClone)
        return false;
#endif
    return ::ioctl(to, FICLONE, from) == 0;
}

qint64 FileJob::bytesToCopy(const QStringList &paths, const QList<qint64> &sizes, const QString &dest)
{
    qint64 bytes = 0;
    QHash<dev_t, bool> known; // by the drive they're on
    for (int i = 0; i < paths.size(); ++i) {
        const dev_t dev = deviceOf(paths[i]);
        auto it = known.constFind(dev);
        if (it == known.constEnd()) {
            // Any file with something in it will do for the trial.
            QString sample;
            if (!isRealDir(paths[i])) {
                sample = paths[i];
            } else {
                QDirIterator dir(paths[i], QDir::Files | QDir::Hidden | QDir::NoSymLinks, QDirIterator::Subdirectories);
                for (int n = 0; n < 2000 && dir.hasNext(); ++n) {
                    dir.next();
                    if (dir.fileInfo().size() > 0) {
                        sample = dir.filePath();
                        break;
                    }
                }
            }
            bool ok = false;
            struct stat st;
            if (!sample.isEmpty() && ::lstat(enc(sample).constData(), &st) == 0 && S_ISREG(st.st_mode) && st.st_size > 0) {
                const int in = ::open(enc(sample).constData(), O_RDONLY | O_CLOEXEC);
                // Has no name, so nothing is left behind whatever happens.
                const int out = in < 0 ? -1 : ::open(enc(dest).constData(), O_TMPFILE | O_WRONLY | O_CLOEXEC, 0600);
                ok = out >= 0 && cloneFile(in, out);
                if (out >= 0)
                    ::close(out);
                if (in >= 0)
                    ::close(in);
                it = known.insert(dev, ok);
            }
        }
        if (it == known.constEnd() || !*it)
            bytes += sizes.value(i);
    }
    return bytes;
}

bool FileJob::copyFile(const QString &src, const QString &dst)
{
    QFile in(src);
    if (!in.open(QIODevice::ReadOnly)) {
        addError(src, errnoText(errno ? errno : EACCES));
        return false;
    }
    // Unbuffered: a full disk shows up at the write that hit it, never after the last one.
    QFile out(dst);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Unbuffered)) {
        addError(src, QStringLiteral("Couldn't write: ") + errnoText(errno ? errno : EACCES));
        return false;
    }
    QByteArray buf(kChunk, Qt::Uninitialized);
    const QString name = QFileInfo(src).fileName();
    QList<quint64> sums;
    qint64 size = 0;
    auto giveUp = [&](const QString &why) {
        if (!why.isEmpty())
            addError(src, why);
        out.close();
        QFile::remove(dst);
        return false;
    };
    // The copy is the very same data on the drive then, so there's nothing to read back either.
    const bool cloned = in.size() > 0 && cloneFile(in.handle(), out.handle());
    if (cloned) {
        m_doneBytes += in.size();
        m_checkedBytes += in.size();
        tick(name);
    }
    qint64 pushed = 0;
    while (!cloned) {
        if (stopped())
            return giveUp({});
        const qint64 n = readFull(in, buf.data(), buf.size());
        if (n < 0)
            return giveUp(QStringLiteral("Read error"));
        if (n == 0)
            break;
        for (qint64 put = 0; put < n;) {
            const qint64 w = out.write(buf.constData() + put, n - put);
            if (w <= 0)
                return giveUp(QStringLiteral("Couldn't write (disk full?)"));
            put += w;
        }
        if (verify)
            sums << hash64(buf.constData(), size_t(n));
        size += n;
        m_doneBytes += n;
        // Linux takes writes to a slow drive into memory at full speed and then stands still
        // for a long time. Handing them on steadily keeps the speed and time left true, and
        // little is unwritten at the end.
        if (m_steady && size - pushed >= kSteady) {
            if (pushed >= kSteady)
                ::sync_file_range(out.handle(), pushed - kSteady, kSteady,
                                  SYNC_FILE_RANGE_WAIT_BEFORE | SYNC_FILE_RANGE_WRITE | SYNC_FILE_RANGE_WAIT_AFTER);
            ::sync_file_range(out.handle(), pushed, kSteady, SYNC_FILE_RANGE_WRITE);
            pushed += kSteady;
        }
#ifdef KANSIO_TESTS
        if (TestHooks::slowMs > 0)
            QThread::msleep(ulong(TestHooks::slowMs));
#endif
        tick(name);
    }
    const bool check = verify && !cloned;
    if (check) {
        // Onto the drive, and out of memory, so what's compared is what the drive has.
        if (::fdatasync(out.handle()) != 0)
            return giveUp(QStringLiteral("Couldn't write: ") + errnoText(errno));
        ::posix_fadvise(out.handle(), 0, 0, POSIX_FADV_DONTNEED);
    }
    out.close();
    if (check) {
        if (!matches(dst, sums, size, name)) {
            QFile::remove(dst);
            if (!m_cancel)
                addError(src, QStringLiteral("The copy came out different from the original, so it was removed"));
            return false;
        }
        ++verifiedFiles;
    }
    out.setPermissions(in.permissions());
    struct stat st;
    if (::stat(enc(src).constData(), &st) == 0)
        copyTimes(st, dst);
    return true;
}

bool FileJob::matches(const QString &dst, const QList<quint64> &sums, qint64 size, const QString &name)
{
#ifdef KANSIO_TESTS
    if (!TestHooks::damage.isEmpty() && name == TestHooks::damage) {
        QFile bad(dst);
        if (bad.open(QIODevice::ReadWrite) && bad.seek(size / 2)) {
            char c = 0;
            bad.peek(&c, 1);
            c = char(~c);
            bad.write(&c, 1);
        }
    }
#endif
    QFile f(dst);
    if (!f.open(QIODevice::ReadOnly) || f.size() != size)
        return false;
    QByteArray buf(kChunk, Qt::Uninitialized);
    const QString label = QStringLiteral("Checking ") + name;
    for (const quint64 sum : sums) {
        if (stopped())
            return false;
        const qint64 n = readFull(f, buf.data(), buf.size());
        if (n <= 0 || hash64(buf.constData(), size_t(n)) != sum)
            return false;
        m_checkedBytes += n;
        tick(label);
    }
    return true;
}

bool FileJob::copyEntry(const QString &src, QString dst, bool topLevel, QString *finalDst, bool replace)
{
    if (stopped())
        return false;
    struct stat st;
    if (::lstat(enc(src).constData(), &st) != 0) {
        addError(src, errnoText(errno));
        return false;
    }
    const bool srcDir = S_ISDIR(st.st_mode);
    bool merge = false;
    bool replaceFile = false;

    if (replace && !srcDir && lexists(dst) && !isRealDir(dst)) {
        replaceFile = true;
    } else if (lexists(dst)) {
        const int a = askConflict(src, dst);
        if (a == CancelJob)
            return false;
        if (a == Skip) {
            const Size s = measure(src);
            m_doneBytes += s.bytes;
            m_checkedBytes += s.bytes;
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
        if (replaceFile && m_trashReplaced) {
            TrashedItem old;
            if (!trashOne(dst, old))
                return false;
            trashed << old;
        } else if (replaceFile) {
            ::unlink(enc(dst).constData());
        }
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
            if (stopped())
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
            TrashedItem old;
            const bool kept = ok && m_trashReplaced;
            if (kept && !trashOne(dst, old)) {
                QFile::remove(tmp);
                ++m_doneItems;
                return false;
            }
            if (ok && ::rename(enc(tmp).constData(), enc(dst).constData()) != 0) {
                addError(src, errnoText(errno));
                QFile::remove(tmp);
                ok = false;
                if (kept && ::rename(enc(old.trashFile).constData(), enc(dst).constData()) == 0)
                    ::unlink(enc(old.infoFile).constData());
            } else if (kept) {
                trashed << old;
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

void FileJob::runSync()
{
    // By the drive they go to: both directions can be in one job.
    QHash<dev_t, QString> places;
    QHash<dev_t, QStringList> from;
    QHash<dev_t, QList<qint64>> sizes;
    QStringList all = sources;
    for (const PathPair &p : pairs) {
        const Size sz = measure(p.first);
        m_totalBytes += sz.bytes;
        m_totalItems += sz.items;
        const QString dir = QFileInfo(p.second).absolutePath();
        const dev_t dev = deviceOf(dir);
        places.insert(dev, dir);
        from[dev] << p.first;
        sizes[dev] << sz.bytes;
    }
    m_totalItems += int(sources.size());
    qint64 bytes = 0;
    QHash<dev_t, bool> usb;
    for (auto it = places.cbegin(); it != places.cend(); ++it) {
        bytes += bytesToCopy(from.value(it.key()), sizes.value(it.key()), it.value());
        usb.insert(it.key(), onUsb(it.value()));
        all << it.value() << from.value(it.key()).constFirst();
    }
    if (!takeTurn(bytes, all))
        return;
    m_trashReplaced = keepReplaced;
    for (const PathPair &p : std::as_const(pairs)) {
        if (stopped())
            return;
        const QString dir = QFileInfo(p.second).absolutePath();
        const bool existed = lexists(p.second);
        if (existed && (isRealDir(p.second) || isRealDir(p.first))) {
            addError(p.second, QStringLiteral("There's something else with that name now"));
            continue;
        }
        m_steady = usb.value(deviceOf(dir));
        const qsizetype before = trashed.size();
        const bool ok = copyEntry(p.first, p.second, true, nullptr, true);
        // Undo takes away what's new, half-done folders too, and what the old version of which
        // can come back for.
        if (lexists(p.second) && (!existed || trashed.size() > before)) {
            undoable << p.second;
            created << p.second;
        }
        if (ok)
            ++doneCount;
        tick(QFileInfo(p.second).fileName(), true);
    }
    m_trashReplaced = false;
    for (const QString &s : std::as_const(sources)) {
        if (stopped())
            return;
        TrashedItem t;
        if (trashOne(s, t)) {
            trashed << t;
            ++doneCount;
        }
        ++m_doneItems;
        tick(QFileInfo(s).fileName());
    }
}

void FileJob::runCopy()
{
    QList<qint64> sizes;
    for (const QString &s : sources) {
        const Size sz = measure(s);
        sizes << sz.bytes;
        m_totalBytes += sz.bytes;
        m_totalItems += sz.items;
    }
    // Instant copies don't need to wait for anybody.
    if (!takeTurn(bytesToCopy(sources, sizes, dest), sources + QStringList{dest}))
        return;
    m_steady = onUsb(dest);
#ifdef KANSIO_TESTS
    m_steady = m_steady || TestHooks::steady;
#endif
    for (const QString &src : sources) {
        if (stopped())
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
                if (stopped())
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
        const qint64 bytes = measure(dst).bytes; // keeps the bar honest for mixed jobs
        m_doneBytes += bytes;
        m_checkedBytes += bytes;
        return true;
    }
    if (errno != EXDEV) {
        addError(src, errnoText(errno));
        return false;
    }
    // Different drive: copy, then remove the original only if everything copied.
    // A file being replaced stays until its successor is complete.
    const int errorsBefore = errors.size();
    if (!copyEntry(src, dst, true, nullptr, true) || errors.size() != errorsBefore || stopped())
        return false;
    return removeRecursive(src);
}

void FileJob::runMove()
{
    // Within a drive a move is only a rename; between drives it's a copy.
    const dev_t to = deviceOf(dest);
    QStringList across;
    QList<qint64> sizes;
    for (const QString &s : sources) {
        const Size sz = measure(s);
        m_totalBytes += sz.bytes;
        m_totalItems += sz.items;
        if (deviceOf(s) != to) {
            across << s;
            sizes << sz.bytes;
        }
    }
    if (!takeTurn(bytesToCopy(across, sizes, dest), sources + QStringList{dest}))
        return;
    if (!across.isEmpty())
        m_steady = onUsb(dest);
    for (const QString &src : sources) {
        if (stopped())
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
        if (stopped())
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
    if (stopped())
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
        if (stopped())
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
        if (stopped())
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
    m_totalItems += int(restoreItems.size());
    for (const TrashedItem &t : restoreItems) {
        if (stopped())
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


// ---------------------------------------------------------------- archives (libarchive)

namespace {

struct ReadArchive {
    archive *a = nullptr;
    explicit ReadArchive(const QString &path, const QString &pass)
    {
        a = archive_read_new();
        archive_read_support_filter_all(a);
        archive_read_support_format_all(a);
        if (!pass.isEmpty())
            archive_read_add_passphrase(a, pass.toUtf8().constData());
        if (archive_read_open_filename(a, enc(path).constData(), 1 << 16) != ARCHIVE_OK) {
            err = QString::fromLocal8Bit(archive_error_string(a));
            archive_read_free(a);
            a = nullptr;
        }
    }
    ~ReadArchive() { if (a) archive_read_free(a); }
    QString err;
};

QString cleanEntryPath(const char *raw)
{
    QString p = QString::fromUtf8(raw ? raw : "");
    while (p.startsWith(QLatin1String("./")))
        p = p.mid(2);
    while (p.startsWith(QLatin1Char('/')))
        p = p.mid(1);
    return p;
}

bool looksLikePassphraseError(const QString &e)
{
    const QString l = e.toLower();
    return l.contains(QLatin1String("passphrase")) || l.contains(QLatin1String("encrypt"))
        || l.contains(QLatin1String("password")) || l.contains(QLatin1String("decrypt"));
}

// 7-Zip's command-line program, under any of its names (7zip ships 7z and 7zz, p7zip 7z/7za).
QString find7z()
{
    for (const char *n : { "7zz", "7z", "7za" }) {
        const QString exe = QStandardPaths::findExecutable(QLatin1String(n));
        if (!exe.isEmpty())
            return exe;
    }
    return {};
}

bool is7zFile(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) && f.read(6) == QByteArray("7z\xBC\xAF\x27\x1C", 6);
}

// The last thing 7-Zip complained about, for the error list.
QString sevenZipError(const QString &output)
{
    QStringList lines;
    for (QString l : output.split(QLatin1Char('\n'))) {
        l.remove(QLatin1Char('\b'));
        l = l.trimmed();
        if (!l.isEmpty() && !l.endsWith(QLatin1Char('%')) && !l.contains(QRegularExpression(QStringLiteral("^\\d+%"))))
            lines << l;
    }
    for (int i = 0; i < lines.size(); ++i) {
        if (lines.at(i).startsWith(QLatin1String("ERROR"))) {
            QString msg = lines.at(i).section(QLatin1Char(':'), 1).trimmed();
            if ((msg.isEmpty() || msg.contains(QLatin1Char('/'))) && i + 1 < lines.size())
                msg = lines.at(i + 1);
            if (!msg.isEmpty())
                return msg;
        }
    }
    return QStringLiteral("7-Zip couldn't do it");
}

QString archiveBaseName(const QString &path)
{
    const QString n = QFileInfo(path).fileName();
    static const char *exts[] = {".tar.gz", ".tar.xz", ".tar.zst", ".tar.bz2", ".tar.lz4", ".tar.lzma",
                                 ".tgz", ".tbz2", ".txz", ".zip", ".7z", ".rar", ".tar", ".gz", ".xz",
                                 ".zst", ".bz2", ".iso", ".cpio", ".cab", ".jar", ".deb", ".rpm"};
    for (const char *e : exts)
        if (n.endsWith(QLatin1String(e), Qt::CaseInsensitive) && n.size() > int(strlen(e)))
            return n.left(n.size() - int(strlen(e)));
    return QFileInfo(path).completeBaseName();
}

} // namespace

bool FileJob::planExtract(const QString &archivePath, const QSet<QString> &roots, bool rootIsDir,
                          qint64 total, int entries, ExtractPlan &plan)
{
    // One top-level item lands directly in dest, anything else gets its own folder named
    // after the archive. If that name is taken, ask like a copy would: merge into it (files
    // inside that already exist are asked about one by one), keep both (a " (2)" name), or
    // skip the archive.
    plan.single = roots.size() == 1 && !forceFolder;
    plan.topName = plan.single ? *roots.cbegin() : archiveBaseName(archivePath);
    plan.topIsDir = plan.single ? rootIsDir : true;
    plan.topTarget = joinPath(dest, plan.topName);
    plan.merging = false;
    if (!lexists(plan.topTarget))
        return true;
    const bool dstDir = isRealDir(plan.topTarget);
    const int cat = (plan.topIsDir && dstDir) ? 1 : (plan.topIsDir != dstDir) ? 2 : 0;
    const QFileInfo di(plan.topTarget), ai(archivePath);
    const int a = askConflictInfo({
        {"name", plan.topName}, {"source", archivePath}, {"target", plan.topTarget},
        {"folder", folderName(dest)}, {"srcIsDir", plan.topIsDir}, {"dstIsDir", dstDir},
        {"srcSize", plan.topIsDir ? qint64(0) : total}, {"dstSize", di.size()},
        {"srcModified", ai.lastModified().toMSecsSinceEpoch()},
        {"dstModified", di.lastModified().toMSecsSinceEpoch()},
        {"mismatch", cat == 2},
    }, cat);
    if (a == CancelJob)
        return false;
    if (a == Skip) {
        m_doneBytes += total;
        m_doneItems += entries;
        return false;
    }
    if (a == KeepBoth)
        plan.topTarget = uniquePath(dest, plan.topName, plan.topIsDir, false);
    else if (plan.topIsDir && dstDir)
        plan.merging = true;
    // Replace on a single file: it's written over (libarchive unlinks it first).
    return true;
}

bool FileJob::extractOne(const QString &archivePath)
{
    // Pass 1: what's inside (top-level names, total size, encryption)
    QSet<QString> roots;
    bool rootIsDir = false;
    qint64 total = 0;
    int entries = 0;
    {
        ReadArchive r(archivePath, passphrase);
        if (!r.a) {
            if (is7zFile(archivePath) && looksLikePassphraseError(r.err)) {
                if (passphrase.isEmpty()) {
                    needsPassphrase = true;
                    return false;
                }
                return extract7z(archivePath);
            }
            addError(archivePath, r.err.isEmpty() ? QStringLiteral("Not an archive Kansio can open") : r.err);
            return false;
        }
        archive_entry *e;
        int rc;
        while ((rc = archive_read_next_header(r.a, &e)) == ARCHIVE_OK || rc == ARCHIVE_WARN) {
            if (stopped())
                return false;
            if (archive_entry_is_encrypted(e)) {
                if (passphrase.isEmpty()) {
                    needsPassphrase = true;
                    return false;
                }
                // libarchive decrypts zip and rar, but not 7z.
                if (archive_format(r.a) == ARCHIVE_FORMAT_7ZIP)
                    return extract7z(archivePath);
            }
            const QString p = cleanEntryPath(archive_entry_pathname(e));
            if (p.isEmpty())
                continue;
            const QString top = p.section(QLatin1Char('/'), 0, 0);
            roots.insert(top);
            if (p.contains(QLatin1Char('/')) || archive_entry_filetype(e) == AE_IFDIR)
                rootIsDir = true;
            total += std::max<qint64>(0, archive_entry_size(e));
            ++entries;
            archive_read_data_skip(r.a);
        }
        if (rc == ARCHIVE_FATAL) {
            const QString err = QString::fromLocal8Bit(archive_error_string(r.a));
            if (looksLikePassphraseError(err)) {
                // A 7z with encrypted names stops right at the start.
                if (!passphrase.isEmpty() && is7zFile(archivePath))
                    return extract7z(archivePath);
                needsPassphrase = true;
                return false;
            }
            addError(archivePath, err);
            return false;
        }
    }
    if (entries == 0) {
        addError(archivePath, QStringLiteral("The archive is empty"));
        return false;
    }
    m_totalBytes += total;
    m_totalItems += entries;

    ExtractPlan plan;
    if (!planExtract(archivePath, roots, rootIsDir, total, entries, plan))
        return false;
    const bool single = plan.single;
    const bool merging = plan.merging;
    const QString topTarget = plan.topTarget;
    const QString topName = plan.topName;
    const QString renameFrom = single ? topName : QString();
    const QString renameTo = single ? QFileInfo(topTarget).fileName() : QString();
    const QString prefix = single ? dest : topTarget;
    const QString createdTop = topTarget;
    if (!single && !merging) {
        if (::mkdir(enc(createdTop).constData(), 0755) != 0) {
            addError(archivePath, errnoText(errno));
            return false;
        }
    }
    auto mapPath = [&](const QString &p) {
        QString rel = p;
        if (single && renameTo != renameFrom) {
            if (rel == renameFrom)
                rel = renameTo;
            else if (rel.startsWith(renameFrom + QLatin1Char('/')))
                rel = renameTo + rel.mid(renameFrom.size());
        }
        return joinPath(prefix, rel);
    };
    // When merging, only what this extraction made is removed if it fails.
    QStringList madeHere;

    // Pass 2: extract, with paths rewritten and kept inside the target.
    ReadArchive r(archivePath, passphrase);
    if (!r.a) {
        addError(archivePath, r.err);
        return false;
    }
    archive *w = archive_write_disk_new();
    // Paths are rewritten to absolute ones inside the target below (after stripping any
    // leading "/" and refusing ".."), so libarchive's no-absolute-paths check can't be used;
    // its ".." and symlink checks stay on as a second line of defence.
    archive_write_disk_set_options(w, ARCHIVE_EXTRACT_TIME | ARCHIVE_EXTRACT_PERM
        | ARCHIVE_EXTRACT_SECURE_NODOTDOT | ARCHIVE_EXTRACT_SECURE_SYMLINKS | ARCHIVE_EXTRACT_UNLINK);
    archive_write_disk_set_standard_lookup(w);

    bool ok = true;
    archive_entry *e;
    int rc;
    const QString name = QFileInfo(archivePath).fileName();
    while ((rc = archive_read_next_header(r.a, &e)) == ARCHIVE_OK || rc == ARCHIVE_WARN) {
        if (stopped()) {
            ok = false;
            break;
        }
        const QString p = cleanEntryPath(archive_entry_pathname(e));
        if (p.isEmpty() || p.split(QLatin1Char('/')).contains(QStringLiteral(".."))) {
            archive_read_data_skip(r.a);
            continue; // never write outside the target
        }
        QString target = mapPath(p);
        if (merging && lexists(target)) {
            const bool entryDir = archive_entry_filetype(e) == AE_IFDIR;
            const bool dstDir = isRealDir(target);
            if (entryDir && dstDir) {
                // Folder already there: nothing to ask, its contents are merged.
            } else {
                const int cat = (entryDir && dstDir) ? 1 : (entryDir != dstDir) ? 2 : 0;
                const QFileInfo di(target);
                const int a = askConflictInfo({
                    {"name", di.fileName()}, {"source", archivePath}, {"target", target},
                    {"folder", folderName(di.absolutePath())}, {"srcIsDir", entryDir}, {"dstIsDir", dstDir},
                    {"srcSize", qint64(std::max<la_int64_t>(0, archive_entry_size(e)))}, {"dstSize", di.size()},
                    {"srcModified", qint64(archive_entry_mtime(e)) * 1000},
                    {"dstModified", di.lastModified().toMSecsSinceEpoch()},
                    {"mismatch", cat == 2},
                }, cat);
                if (a == CancelJob) {
                    ok = false;
                    break;
                }
                if (a == Skip) {
                    m_doneBytes += std::max<la_int64_t>(0, archive_entry_size(e));
                    ++m_doneItems;
                    archive_read_data_skip(r.a);
                    continue;
                }
                if (a == KeepBoth) {
                    target = uniquePath(QFileInfo(target).absolutePath(), QFileInfo(target).fileName(), entryDir, false);
                    madeHere << target;
                }
                // Replace: written over below.
            }
        } else if (merging) {
            madeHere << target;
        }
        const QByteArray full = enc(target);
        archive_entry_set_pathname(e, full.constData());
        if (const char *hl = archive_entry_hardlink(e)) {
            const QString hp = cleanEntryPath(hl);
            if (hp.split(QLatin1Char('/')).contains(QStringLiteral(".."))) {
                archive_read_data_skip(r.a);
                continue;
            }
            const QByteArray hfull = enc(mapPath(hp));
            archive_entry_set_hardlink(e, hfull.constData());
        }
        if (archive_write_header(w, e) != ARCHIVE_OK) {
            const QString err = QString::fromLocal8Bit(archive_error_string(w));
            if (archive_errno(w) != 0 || !err.isEmpty())
                addError(p, err);
        } else if (archive_entry_size(e) > 0) {
            const void *buf;
            size_t size;
            la_int64_t offset;
            int d;
            while ((d = archive_read_data_block(r.a, &buf, &size, &offset)) == ARCHIVE_OK) {
                if (stopped()) {
                    ok = false;
                    break;
                }
                if (archive_write_data_block(w, buf, size, offset) != ARCHIVE_OK) {
                    addError(p, QString::fromLocal8Bit(archive_error_string(w)));
                    break;
                }
                m_doneBytes += qint64(size);
                tick(name);
            }
            if (d == ARCHIVE_FATAL || d == ARCHIVE_FAILED) {
                const QString err = QString::fromLocal8Bit(archive_error_string(r.a));
                if (looksLikePassphraseError(err))
                    needsPassphrase = true;
                else
                    addError(p, err);
                ok = false;
            }
        }
        archive_write_finish_entry(w);
        ++m_doneItems;
        tick(name);
        if (!ok)
            break;
    }
    if (rc == ARCHIVE_FATAL) {
        const QString err = QString::fromLocal8Bit(archive_error_string(r.a));
        if (looksLikePassphraseError(err))
            needsPassphrase = true;
        else
            addError(archivePath, err);
        ok = false;
    }
    archive_write_close(w);
    archive_write_free(w);

    if (!ok) {
        // Cancelled, wrong passphrase or broken archive: don't leave half an extraction.
        // Merging into a folder that was already there: take back only what was added.
        if (merging) {
            for (auto it = madeHere.crbegin(); it != madeHere.crend(); ++it)
                removeRecursive(*it);
        } else {
            removeRecursive(createdTop);
        }
        return false;
    }
    created << createdTop;
    if (!merging)
        undoable << createdTop; // a merge can't be undone by deleting the folder
    return true;
}

int FileJob::run7z(const QStringList &args, const QString &workDir, int passphraseCopies, qint64 weight,
                   const QString &label, QString *output)
{
    QProcess p;
    p.setWorkingDirectory(workDir);
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.start(find7z(), args);
    if (!p.waitForStarted(5000)) {
        *output = QStringLiteral("ERROR: Couldn't start 7-Zip");
        return 2;
    }
    // The passphrase goes in on stdin (7-Zip asks for it), never on the command line where
    // other programs could see it. Creating an archive asks twice (enter, then confirm).
    const QByteArray pw = passphrase.toUtf8() + '\n';
    for (int i = 0; i < passphraseCopies; ++i)
        p.write(pw);
    p.closeWriteChannel();

    static const QRegularExpression pct(QStringLiteral("(\\d+)%"));
    const qint64 base = m_doneBytes;
    QByteArray all;
    while (!p.waitForFinished(100)) {
        if (p.state() == QProcess::NotRunning)
            break;
        if (m_paused && !m_cancel) {
            const pid_t pid = pid_t(p.processId());
            if (pid > 0) ::kill(pid, SIGSTOP);
            stopped();
            if (pid > 0) ::kill(pid, SIGCONT);
        }
        if (m_cancel) {
            p.kill();
            p.waitForFinished(3000);
            return -1;
        }
        const QByteArray chunk = p.readAll();
        if (chunk.isEmpty())
            continue;
        all += chunk;
        // Progress is redrawn in place ("  42% 3 - name"); take the latest figure.
        int last = -1;
        auto it = pct.globalMatch(QString::fromLocal8Bit(chunk));
        while (it.hasNext())
            last = it.next().captured(1).toInt();
        if (last >= 0) {
            m_doneBytes = base + weight * std::min(last, 100) / 100;
            tick(label);
        }
    }
    all += p.readAll();
    *output = QString::fromLocal8Bit(all);
    if (stopped())
        return -1;
    if (p.exitStatus() != QProcess::NormalExit)
        return 2;
    m_doneBytes = base + weight;
    tick(label);
    return p.exitCode();
}

bool FileJob::mergeMove(const QString &from, const QString &to, const QString &archivePath, QStringList &madeHere)
{
    const QStringList names = QDir(from).entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
    for (const QString &name : names) {
        if (stopped())
            return false;
        const QString src = joinPath(from, name);
        QString dst = joinPath(to, name);
        const bool srcDir = isRealDir(src);
        bool replacing = false;
        if (lexists(dst)) {
            const bool dstDir = isRealDir(dst);
            if (srcDir && dstDir) {
                // Folder already there: its contents are merged.
                if (!mergeMove(src, dst, archivePath, madeHere))
                    return false;
                continue;
            }
            const int cat = (srcDir != dstDir) ? 2 : 0;
            const QFileInfo si(src), di(dst);
            const int a = askConflictInfo({
                {"name", name}, {"source", archivePath}, {"target", dst},
                {"folder", folderName(to)}, {"srcIsDir", srcDir}, {"dstIsDir", dstDir},
                {"srcSize", si.size()}, {"dstSize", di.size()},
                {"srcModified", si.lastModified().toMSecsSinceEpoch()},
                {"dstModified", di.lastModified().toMSecsSinceEpoch()},
                {"mismatch", cat == 2},
            }, cat);
            if (a == CancelJob)
                return false;
            if (a == Skip)
                continue;
            if (a == KeepBoth) {
                dst = uniquePath(to, name, srcDir, false);
            } else {
                replacing = true;
                // rename() replaces a file by itself; a folder on either side has to go first.
                if (srcDir || dstDir)
                    removeRecursive(dst);
            }
        }
        if (::rename(enc(src).constData(), enc(dst).constData()) != 0) {
            addError(dst, errnoText(errno));
            continue;
        }
        if (!replacing)
            madeHere << dst;
    }
    return true;
}

bool FileJob::extract7z(const QString &archivePath)
{
    if (find7z().isEmpty()) {
        addError(archivePath, QStringLiteral("Password-protected 7z archives need 7-Zip (the 7zip package)"));
        return false;
    }
    // A hidden folder next to where things end up, so putting them in place is a rename.
    // Its name carries this process's id: one left behind by a Kansio that was killed or
    // crashed mid-way is cleared out here the next time.
    static const QRegularExpression leftover(QStringLiteral("^\\.kansio-unpack-(\\d+)-[0-9a-z]+$"));
    for (const QString &n : QDir(dest).entryList({ QStringLiteral(".kansio-unpack-*") }, QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot)) {
        const auto m = leftover.match(n);
        const pid_t pid = m.hasMatch() ? pid_t(m.captured(1).toLongLong()) : 0;
        if (pid > 0 && pid != ::getpid() && ::kill(pid, 0) != 0 && errno == ESRCH)
            removeRecursive(joinPath(dest, n));
    }
    QString staging;
    for (int i = 0; i < 50 && staging.isEmpty(); ++i) {
        const QString candidate = joinPath(dest, QStringLiteral(".kansio-unpack-%1-%2").arg(::getpid())
                                                     .arg(QString::number(QRandomGenerator::global()->generate(), 36)));
        if (::mkdir(enc(candidate).constData(), 0700) == 0)
            staging = candidate;
        else if (errno != EEXIST)
            break;
    }
    if (staging.isEmpty()) {
        addError(archivePath, errnoText(errno));
        return false;
    }
    const QString label = QFileInfo(archivePath).fileName();
    const qint64 weight = std::max<qint64>(1, QFileInfo(archivePath).size());
    m_totalBytes += weight;
    QString out;
    const int code = run7z({ QStringLiteral("x"), QStringLiteral("-y"), QStringLiteral("-bso0"), QStringLiteral("-bse1"),
                             QStringLiteral("-bsp1"), QStringLiteral("-o") + staging, QStringLiteral("--"), archivePath },
                           dest, 1, weight, label, &out);
    if (code != 0 && code != 1) {
        removeRecursive(staging);
        if (code == -1)
            return false;
        if (out.contains(QLatin1String("Wrong password"), Qt::CaseInsensitive))
            needsPassphrase = true;
        else
            addError(archivePath, sevenZipError(out));
        return false;
    }

    // What came out, then the same placing as any other archive
    const QStringList top = QDir(staging).entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
    if (top.isEmpty()) {
        removeRecursive(staging);
        addError(archivePath, QStringLiteral("The archive is empty"));
        return false;
    }
    const Size size = measure(staging);
    m_totalItems += size.items;
    const QSet<QString> roots(top.cbegin(), top.cend());
    const bool rootIsDir = top.size() > 1 || isRealDir(joinPath(staging, top.first()));
    ExtractPlan plan;
    if (!planExtract(archivePath, roots, rootIsDir, 0, size.items, plan)) {
        removeRecursive(staging);
        return false;
    }
    const QString from = plan.single ? joinPath(staging, plan.topName) : staging;
    QStringList madeHere;
    bool ok = true;
    if (plan.merging) {
        ok = mergeMove(from, plan.topTarget, archivePath, madeHere);
    } else {
        if (lexists(plan.topTarget) && (isRealDir(plan.topTarget) || isRealDir(from)))
            removeRecursive(plan.topTarget); // Replace where a folder is involved
        if (::rename(enc(from).constData(), enc(plan.topTarget).constData()) != 0) {
            addError(archivePath, errnoText(errno));
            ok = false;
        } else if (!plan.single) {
            ::chmod(enc(plan.topTarget).constData(), 0755); // was the private staging folder
        }
    }
    if (lexists(staging))
        removeRecursive(staging);
    m_doneItems += size.items;
    if (!ok || stopped()) {
        for (auto it = madeHere.crbegin(); it != madeHere.crend(); ++it)
            removeRecursive(*it);
        return false;
    }
    created << plan.topTarget;
    if (!plan.merging)
        undoable << plan.topTarget;
    return true;
}

void FileJob::runExtract()
{
    qint64 bytes = 0;
    for (const QString &a : sources)
        bytes += QFileInfo(a).size();
    if (!takeTurn(bytes, sources + QStringList{dest}))
        return;
    for (const QString &a : sources) {
        if (stopped() || needsPassphrase)
            break;
        if (extractOne(a)) {
            ++doneCount;
            TrashedItem item;
            if (trashArchive && !stopped() && trashOne(a, item))
                trashed << item;
        } else if (needsPassphrase) {
            left = sources.mid(sources.indexOf(a));
        }
        tick(QFileInfo(a).fileName(), true);
    }
}

void FileJob::runCompress()
{
    for (const QString &s : sources) {
        const Size sz = measure(s);
        m_totalBytes += sz.bytes;
        m_totalItems += sz.items;
    }
    if (!takeTurn(m_totalBytes, sources + QStringList{dest}))
        return;
    const QString ext = archiveFormat == QLatin1String("zip") ? QStringLiteral(".zip")
                      : archiveFormat == QLatin1String("7z") ? QStringLiteral(".7z")
                      : QStringLiteral(".") + archiveFormat;
    QString target = joinPath(dest, archiveName + ext);
    if (lexists(target))
        target = uniquePath(dest, archiveName + ext, false, false);
    const QString tmp = target + QStringLiteral(".kansio-part");

    // libarchive can't encrypt 7z: 7-Zip does those.
    if (archiveFormat == QLatin1String("7z") && !passphrase.isEmpty()) {
        if (find7z().isEmpty()) {
            addError(target, QStringLiteral("Password-protected 7z archives need 7-Zip (the 7zip package)"));
            return;
        }
        // Grouped by folder, since 7-Zip stores names relative to where it runs.
        QMap<QString, QStringList> groups;
        QMap<QString, qint64> groupBytes;
        for (const QString &s : std::as_const(sources)) {
            const QFileInfo fi(s);
            groups[fi.absolutePath()] << fi.fileName();
            groupBytes[fi.absolutePath()] += measure(s).bytes;
        }
        int run = 0;
        for (auto it = groups.cbegin(); it != groups.cend(); ++it, ++run) {
            QStringList args{ QStringLiteral("a"), QStringLiteral("-t7z"),
                              hideNames ? QStringLiteral("-mhe=on") : QStringLiteral("-mhe=off"),
                              QStringLiteral("-snl"), QStringLiteral("-spd"), QStringLiteral("-bso0"),
                              QStringLiteral("-bse1"), QStringLiteral("-bsp1"), QStringLiteral("-p"), tmp,
                              QStringLiteral("--") };
            args << it.value();
            QString out;
            // Adding to the archive made by an earlier group asks for its password first.
            const int code = run7z(args, it.key(), run == 0 ? 2 : 3, groupBytes.value(it.key()),
                                   QFileInfo(target).fileName(), &out);
            if (code != 0 && code != 1) {
                if (code != -1)
                    addError(target, sevenZipError(out));
                QFile::remove(tmp);
                return;
            }
            if (code == 1)
                addError(target, QStringLiteral("Some files couldn't be read: ") + sevenZipError(out));
        }
        m_doneItems = m_totalItems;
        if (::rename(enc(tmp).constData(), enc(target).constData()) != 0) {
            addError(target, errnoText(errno));
            QFile::remove(tmp);
            return;
        }
        created << target;
        undoable << target;
        doneCount = sources.size();
        return;
    }

    archive *a = archive_write_new();
    int rc = ARCHIVE_OK;
    if (archiveFormat == QLatin1String("zip")) {
        rc = archive_write_set_format_zip(a);
        if (!passphrase.isEmpty() && rc == ARCHIVE_OK) {
            rc = archive_write_set_options(a, "zip:encryption=aes256");
            if (rc == ARCHIVE_OK)
                rc = archive_write_set_passphrase(a, passphrase.toUtf8().constData());
        }
    } else if (archiveFormat == QLatin1String("7z")) {
        rc = archive_write_set_format_7zip(a);
    } else {
        rc = archive_write_set_format_pax_restricted(a);
        if (rc == ARCHIVE_OK) {
            if (archiveFormat == QLatin1String("tar.gz")) rc = archive_write_add_filter_gzip(a);
            else if (archiveFormat == QLatin1String("tar.zst")) rc = archive_write_add_filter_zstd(a);
            else if (archiveFormat == QLatin1String("tar.xz")) rc = archive_write_add_filter_xz(a);
        }
    }
    if (rc != ARCHIVE_OK || archive_write_open_filename(a, enc(tmp).constData()) != ARCHIVE_OK) {
        addError(target, QString::fromLocal8Bit(archive_error_string(a)));
        archive_write_free(a);
        QFile::remove(tmp);
        return;
    }

    QByteArray buf(1 << 16, Qt::Uninitialized);
    bool ok = true;
    auto addPath = [&](const QString &path, const QString &rel) {
        struct stat st;
        if (::lstat(enc(path).constData(), &st) != 0) {
            addError(path, errnoText(errno));
            return;
        }
        archive_entry *e = archive_entry_new();
        archive_entry_copy_stat(e, &st);
        const QByteArray relEnc = rel.toUtf8();
        archive_entry_set_pathname_utf8(e, relEnc.constData());
        if (S_ISLNK(st.st_mode)) {
            QByteArray target(PATH_MAX, Qt::Uninitialized);
            const ssize_t n = ::readlink(enc(path).constData(), target.data(), target.size());
            if (n >= 0) {
                target.truncate(n);
                archive_entry_set_symlink(e, target.constData());
            }
        }
        if (archive_write_header(a, e) != ARCHIVE_OK) {
            addError(path, QString::fromLocal8Bit(archive_error_string(a)));
        } else if (S_ISREG(st.st_mode)) {
            QFile f(path);
            if (f.open(QIODevice::ReadOnly)) {
                qint64 n;
                while ((n = f.read(buf.data(), buf.size())) > 0) {
                    if (stopped()) {
                        ok = false;
                        break;
                    }
                    if (archive_write_data(a, buf.constData(), size_t(n)) < 0) {
                        addError(path, QString::fromLocal8Bit(archive_error_string(a)));
                        ok = false;
                        break;
                    }
                    m_doneBytes += n;
                    tick(QFileInfo(path).fileName());
                }
            } else {
                addError(path, QStringLiteral("Couldn't read it"));
            }
        }
        archive_entry_free(e);
        ++m_doneItems;
    };

    for (const QString &src : std::as_const(sources)) {
        if (!ok || stopped())
            break;
        const QString base = QFileInfo(src).absolutePath();
        auto relOf = [&base](const QString &p) {
            return base == QLatin1String("/") ? p.mid(1) : p.mid(base.size() + 1);
        };
        addPath(src, relOf(src));
        if (isRealDir(src)) {
            QDirIterator it(src, QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System,
                            QDirIterator::Subdirectories);
            while (ok && !stopped() && it.hasNext()) {
                const QString p = it.next();
                addPath(p, relOf(p));
            }
        }
    }
    const bool closed = archive_write_close(a) == ARCHIVE_OK;
    archive_write_free(a);
    if (!ok || stopped() || !closed) {
        QFile::remove(tmp);
        return;
    }
    if (::rename(enc(tmp).constData(), enc(target).constData()) != 0) {
        addError(target, errnoText(errno));
        QFile::remove(tmp);
        return;
    }
    created << target;
    undoable << target;
    doneCount = sources.size();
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
    case StateRole: return r.state;
    case PaceRole: return r.pace;
    }
    return {};
}

QHash<int, QByteArray> JobListModel::roleNames() const
{
    return {{JobIdRole, "jobId"}, {KindRole, "kind"}, {LabelRole, "label"},
            {DetailRole, "detail"}, {ProgressRole, "progress"}, {ShownRole, "shown"}, {StateRole, "jobState"}, {PaceRole, "pace"}};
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

void JobListModel::update(int id, const QString &detail, double progress, const QString &pace)
{
    const int i = indexOf(id);
    if (i < 0)
        return;
    m_rows[i].detail = detail;
    m_rows[i].progress = progress;
    m_rows[i].pace = m_rows[i].state == QLatin1String("running") ? pace : QString();
    emit dataChanged(index(i), index(i), {DetailRole, ProgressRole, PaceRole});
}

void JobListModel::setState(int id, const QString &state)
{
    const int i = indexOf(id);
    if (i < 0 || m_rows[i].state == state)
        return;
    m_rows[i].state = state;
    m_rows[i].pace.clear();
    emit dataChanged(index(i), index(i), {StateRole, PaceRole});
    emit countChanged();
}

QString JobListModel::state(int id) const
{
    const int i = indexOf(id);
    return i < 0 ? QString() : m_rows[i].state;
}

QString JobListModel::label(int id) const
{
    const int i = indexOf(id);
    return i < 0 ? QString() : m_rows[i].label;
}

QList<int> JobListModel::ids() const
{
    QList<int> out;
    for (const Row &r : m_rows)
        out << r.id;
    return out;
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

static QPointer<FileOps> s_fileOps;

FileOps *FileOps::instance()
{
    return s_fileOps;
}

FileOps::FileOps(QObject *parent)
    : QObject(parent)
{
    s_fileOps = this;
    m_pool.setMaxThreadCount(256);
    m_clock.start();
    // Quick jobs finish before this fires, so they never flash a progress card.
    m_revealTimer.setInterval(100);
    connect(&m_revealTimer, &QTimer::timeout, this, [this] {
        m_jobs.reveal(m_clock.elapsed(), 350);
        if (m_running.isEmpty() && m_outside.isEmpty())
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
    m_pool.waitForDone();
}

QString FileOps::undoLabel() const
{
    return m_undo.isEmpty() ? QString() : QStringLiteral("Undo ") + m_undo.last().label;
}

QString FileOps::redoLabel() const
{
    return m_redo.isEmpty() ? QString() : QStringLiteral("Redo ") + m_redo.last().label;
}

void FileOps::pushUndo(const UndoEntry &e)
{
    ++m_epoch;
    m_redo.clear();
    keep(e, false);
}

void FileOps::keep(const UndoEntry &e, bool forRedo)
{
    QList<UndoEntry> &list = forRedo ? m_redo : m_undo;
    list.push_back(e);
    while (list.size() > 30)
        list.removeFirst();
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
    static const char *kinds[] = {"copy", "move", "move", "trash", "delete", "restore", "extract", "compress",
                                  "copy", "move"}; // as in FileJob::Kind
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
    connect(job, &FileJob::turnWanted, this, [this](int id, const QStringList &drives) {
        m_turns << Turn{id, drives, false, m_jobs.state(id) == QLatin1String("paused")};
        schedule();
    }, Qt::QueuedConnection);
    m_pool.start([job] { job->run(); });
    return id;
}

namespace {
QString shortSize(double v)
{
    if (v < 1000)
        return QStringLiteral("%1 B").arg(int(v));
    const char *u[] = {"kB", "MB", "GB", "TB"};
    int i = -1;
    while (v >= 1000 && i < 3) {
        v /= 1000;
        ++i;
    }
    return QStringLiteral("%1 %2").arg(QLocale::c().toString(v, 'f', v < 10 ? 1 : 0), QString::fromLatin1(u[i]));
}
} // namespace

void FileOps::onProgress(int id, qint64 doneBytes, qint64 totalBytes, int doneItems, int totalItems,
                         const QString &current, double share)
{
    double p = -1;
    QString detail, pace;
    if (totalBytes > 0) {
        // Reading back counts as work too.
        const double total = double(totalBytes) * (share >= 0 ? 2 : 1);
        const double done = share >= 0 ? share * total : double(doneBytes);
        Pace &r = m_pace[id];
        const qint64 now = m_clock.elapsed();
        r.samples << std::pair{now, done};
        while (r.samples.size() > 2 && now - r.samples[1].first > 6000)
            r.samples.removeFirst();
        // Numbers that change all the time can't be read.
        if (now - r.shownAt >= 900) {
            r.shownAt = now;
            r.text = paceText(r.samples, total);
        }
        pace = r.text;
        p = double(doneBytes) / double(totalBytes);
        detail = QStringLiteral("%1 of %2").arg(shortSize(double(doneBytes)), shortSize(double(totalBytes)));
    } else if (totalItems > 0) {
        p = double(doneItems) / double(totalItems);
        detail = QStringLiteral("%1 of %2").arg(doneItems).arg(totalItems);
    }
    if (!current.isEmpty())
        detail = current + QStringLiteral("  ·  ") + detail;
    if (share >= 0)
        p = share;
    m_jobs.update(id, detail, std::min(1.0, p), pace);
}

QString FileOps::paceText(const QList<std::pair<qint64, double>> &samples, double total)
{
    if (samples.size() < 2)
        return {};
    const double ms = double(samples.last().first - samples.first().first);
    const double bytes = samples.last().second - samples.first().second;
    if (ms < 1500 || bytes <= 0)
        return {};
    const double perSecond = bytes * 1000 / ms;
    const double left = std::max(0.0, total - samples.last().second) / perSecond;
    QString time;
    if (left < 5) {
        time = QStringLiteral("a few seconds left");
    } else if (left < 55) {
        time = QStringLiteral("%1 s left").arg(int(std::ceil(left / 5)) * 5);
    } else {
        const int min = int(std::lround(left / 60));
        time = min < 60 ? QStringLiteral("%1 min left").arg(std::max(1, min))
             : min < 24 * 60 ? min % 60 ? QStringLiteral("%1 h %2 min left").arg(min / 60).arg(min % 60)
                                        : QStringLiteral("%1 h left").arg(min / 60)
                             : QStringLiteral("more than a day left");
    }
    return shortSize(perSecond) + QStringLiteral("/s  ·  ") + time;
}

void FileOps::onFinished(int id)
{
    FileJob *job = m_running.take(id);
    if (!job)
        return;
    m_jobs.remove(id);
    m_pace.remove(id);
    m_turns.removeIf([id](const Turn &t) { return t.id == id; });
    schedule();
    const bool wasHistory = m_history.contains(id);
    if (wasHistory)
        finishHistory(job, m_history.take(id));

    const int n = job->doneCount;
    const bool cancelled = job->cancelled();
    QString kind;
    switch (job->kind) {
    case FileJob::Copy:
        kind = QStringLiteral("copy");
        if (job->recordUndo && !job->undoable.isEmpty())
            pushUndo({UndoEntry::Copy, QStringLiteral("copy"), job->undoable, {}, {}});
        break;
    case FileJob::Move:
    case FileJob::MovePairs:
        kind = QStringLiteral("move");
        if (job->recordUndo && !job->moved.isEmpty())
            pushUndo({UndoEntry::Move, QStringLiteral("move"), {}, job->moved, {}});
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
                pushUndo({UndoEntry::Trash, QStringLiteral("move to Trash"), {}, {}, job->trashed});
            const QString what = job->trashed.size() == 1
                ? QStringLiteral("“%1”").arg(QFileInfo(job->trashed.first().original).fileName())
                : itemsText(job->trashed.size());
            emit message(QStringLiteral("Moved %1 to Trash").arg(what), job->recordUndo, false);
        }
        break;
    case FileJob::Delete:
        kind = QStringLiteral("delete");
        if (job->olderThan > 0) {
            if (n > 0)
                emit message(QStringLiteral("Cleaned up the Trash: deleted %1").arg(itemsText(n)), false, false);
            job->errors.clear(); // it runs by itself, so it doesn't complain on every start either
        } else if (n > 0 && job->errors.isEmpty()) {
            emit message(QStringLiteral("Deleted %1").arg(itemsText(n)), false, false);
        }
        break;
    case FileJob::Extract:
        kind = QStringLiteral("extract");
        if (!job->trashed.isEmpty()) {
            pushUndo({UndoEntry::Swap, QStringLiteral("extract"), job->undoable, {}, job->trashed});
            if (job->errors.isEmpty() && !job->needsPassphrase && !cancelled)
                emit message(QStringLiteral("Extracted, moved %1 to Trash")
                                 .arg(job->trashed.size() == 1
                                          ? QStringLiteral("“%1”").arg(QFileInfo(job->trashed.first().original).fileName())
                                          : itemsText(job->trashed.size())),
                             true, false);
        } else if (job->recordUndo && !job->undoable.isEmpty()) {
            pushUndo({UndoEntry::Copy, QStringLiteral("extract"), job->undoable, {}, {}});
        }
        if (job->needsPassphrase) {
            emit passphraseNeeded(job->left, job->dest, job->forceFolder, !job->passphrase.isEmpty(),
                                  job->trashArchive);
            job->errors.clear(); // the prompt replaces the error message
        }
        break;
    case FileJob::Compress:
        kind = QStringLiteral("compress");
        if (job->recordUndo && !job->undoable.isEmpty())
            pushUndo({UndoEntry::Copy, QStringLiteral("compress"), job->undoable, {}, {}});
        break;
    case FileJob::Sync: {
        kind = QStringLiteral("copy");
        if (!job->undoable.isEmpty() || !job->trashed.isEmpty())
            pushUndo({UndoEntry::Swap, QStringLiteral("copying differences"), job->undoable, {}, job->trashed});
        const int gone = int(std::count_if(job->trashed.cbegin(), job->trashed.cend(), [job](const TrashedItem &t) {
            return job->sources.contains(t.original);
        }));
        if (n > 0 && job->errors.isEmpty() && !cancelled)
            emit message((n > gone ? QStringLiteral("Copied %1").arg(itemsText(n - gone)) : QString())
                             + (gone && n > gone ? QStringLiteral(", moved %1 to Trash").arg(itemsText(gone))
                                : gone ? QStringLiteral("Moved %1 to Trash").arg(itemsText(gone)) : QString()),
                         true, false);
        break;
    }
    case FileJob::Swap:
        kind = QStringLiteral("undo");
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
                     n > 0 && job->recordUndo && (job->kind == FileJob::Copy || job->kind == FileJob::Move || job->kind == FileJob::Sync),
                     false);
    }

    QString dest = job->dest;
    if (dest.isEmpty() && !job->created.isEmpty())
        dest = QFileInfo(job->created.first()).absolutePath();
    if (job->verifiedFiles > 0 && job->errors.isEmpty() && !cancelled)
        emit message(QStringLiteral("%1 %2 and checked: every file matches")
                         .arg(job->kind != FileJob::Move ? QStringLiteral("Copied") : QStringLiteral("Moved"), itemsText(n)),
                     job->recordUndo, false);
    emit jobDone(id, kind, dest, job->created);
    job->deleteLater();
    if (wasHistory && !m_steps.isEmpty())
        step(m_steps.takeFirst());
}

// ---------------------------------------------------------------- taking turns

// Gives waiting jobs their turn, oldest first, once nothing before them uses the same drives.
void FileOps::schedule()
{
    for (int i = 0; i < m_turns.size(); ++i) {
        Turn &t = m_turns[i];
        if (t.granted || t.paused)
            continue;
        int inTheWay = 0;
        for (int k = 0; m_queue && k < m_turns.size() && !inTheWay; ++k) {
            const Turn &o = m_turns[k];
            // A paused job steps aside.
            if (k == i || o.paused || (!o.granted && k > i))
                continue;
            for (const QString &d : t.drives)
                if (o.drives.contains(d))
                    inTheWay = o.id;
        }
        if (inTheWay) {
            m_jobs.setState(t.id, QStringLiteral("waiting"));
            m_jobs.update(t.id, QStringLiteral("Waiting for: ") + m_jobs.label(inTheWay), 0);
            continue;
        }
        t.granted = true;
        m_jobs.setState(t.id, QStringLiteral("running"));
        if (FileJob *j = m_running.value(t.id))
            j->go();
    }
}

void FileOps::setQueueJobs(bool on)
{
    if (on == m_queue)
        return;
    m_queue = on;
    emit optionsChanged();
    schedule();
}

void FileOps::startNow(int jobId)
{
    for (Turn &t : m_turns) {
        if (t.id != jobId || t.granted)
            continue;
        t.granted = true;
        t.paused = false;
        m_jobs.setState(jobId, QStringLiteral("running"));
        if (FileJob *j = m_running.value(jobId)) {
            j->setPaused(false);
            j->go();
        }
    }
}

void FileOps::setPaused(int jobId, bool on)
{
    FileJob *j = m_running.value(jobId);
    if (!j && !m_outside.contains(jobId))
        return;
    m_pace.remove(jobId); // time spent paused says nothing about the speed
    m_jobs.setState(jobId, on ? QStringLiteral("paused") : QStringLiteral("running"));
    if (j)
        j->setPaused(on);
    else
        emit pauseRequested(jobId, on);
    for (Turn &t : m_turns)
        if (t.id == jobId)
            t.paused = on;
    schedule();
}

void FileOps::setAllPaused(bool on)
{
    // Newest first when pausing, so no waiting job gets a turn on the way.
    QList<int> ids = m_jobs.ids();
    if (on)
        std::reverse(ids.begin(), ids.end());
    for (int id : std::as_const(ids))
        if ((m_jobs.state(id) == QLatin1String("paused")) != on)
            setPaused(id, on);
}

int FileOps::copy(const QStringList &paths, const QString &destDir)
{
    if (paths.isEmpty())
        return -1;
    auto *job = new FileJob(m_nextId++, FileJob::Copy, this);
    job->sources = paths;
    job->dest = QDir::cleanPath(destDir);
    job->verify = m_verify;
    return start(job, QStringLiteral("Copying %1 to %2").arg(describe(paths), folderName(job->dest)));
}

int FileOps::move(const QStringList &paths, const QString &destDir)
{
    if (paths.isEmpty())
        return -1;
    auto *job = new FileJob(m_nextId++, FileJob::Move, this);
    job->sources = paths;
    job->dest = QDir::cleanPath(destDir);
    job->verify = m_verify;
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

QStringList FileOps::olderInTrash(int days)
{
    QStringList out;
    if (days <= 0)
        return out;
    const QDateTime limit = QDateTime::currentDateTime().addDays(-days);
    for (const QString &td : FsHelper::trashDirs()) {
        const QDir info(td + QStringLiteral("/info"));
        for (const QString &n : info.entryList({QStringLiteral("*.trashinfo")}, QDir::Files | QDir::Hidden)) {
            const QString path = td + QStringLiteral("/files/") + n.chopped(10);
            QFile f(info.absoluteFilePath(n));
            if (!lexists(path) || !f.open(QIODevice::ReadOnly | QIODevice::Text))
                continue;
            while (!f.atEnd()) {
                const QByteArray line = f.readLine().trimmed();
                if (!line.startsWith("DeletionDate="))
                    continue;
                const QDateTime when = QDateTime::fromString(QString::fromLatin1(line.mid(13)), Qt::ISODate);
                if (when.isValid() && when < limit)
                    out << path;
                break;
            }
        }
    }
    return out;
}

int FileOps::cleanTrash(int days)
{
    const QStringList old = olderInTrash(days);
    if (old.isEmpty())
        return -1;
    auto *job = new FileJob(m_nextId++, FileJob::Delete, this);
    job->sources = old;
    job->olderThan = days;
    return start(job, QStringLiteral("Cleaning up the Trash"));
}

bool FileOps::has7z() const
{
    return !find7z().isEmpty();
}

bool FileOps::isArchive(const QString &path) const
{
    static const QStringList exts{".zip", ".7z", ".rar", ".tar", ".tar.gz", ".tgz", ".tar.xz", ".txz",
                                  ".tar.zst", ".tar.bz2", ".tbz2", ".tar.lz4", ".tar.lzma", ".gz", ".xz",
                                  ".zst", ".bz2", ".iso", ".cpio", ".cab", ".lha", ".lzh", ".ar", ".xar",
                                  ".deb", ".rpm", ".apk", ".jar", ".cbz", ".cbr", ".cb7"};
    const QString n = QFileInfo(path).fileName().toLower();
    for (const QString &e : exts)
        if (n.endsWith(e))
            return QFileInfo(path).isFile();
    return false;
}

int FileOps::extract(const QStringList &archives, const QString &destDir, bool intoFolder,
                     const QString &passphrase, bool trashArchive)
{
    if (archives.isEmpty())
        return -1;
    auto *job = new FileJob(m_nextId++, FileJob::Extract, this);
    job->sources = archives;
    job->dest = QDir::cleanPath(destDir);
    job->forceFolder = intoFolder;
    job->trashArchive = trashArchive;
    job->passphrase = passphrase;
    return start(job, QStringLiteral("Extracting %1").arg(describe(archives)));
}

int FileOps::compress(const QStringList &paths, const QString &destDir, const QString &name,
                      const QString &format, const QString &passphrase, bool hideNames)
{
    if (paths.isEmpty() || name.trimmed().isEmpty())
        return -1;
    auto *job = new FileJob(m_nextId++, FileJob::Compress, this);
    job->sources = paths;
    job->dest = QDir::cleanPath(destDir);
    job->archiveName = name.trimmed();
    job->archiveFormat = format;
    job->passphrase = passphrase;
    job->hideNames = hideNames;
    return start(job, QStringLiteral("Compressing %1").arg(describe(paths)));
}

void FileOps::cancel(int jobId)
{
    if (FileJob *j = m_running.value(jobId))
        j->cancel();
    else if (m_outside.contains(jobId))
        emit cancelRequested(jobId);
}

int FileOps::copyDifferences(const QVariantList &pairs, const QStringList &extras, bool keepReplaced)
{
    auto *job = new FileJob(m_nextId++, FileJob::Sync, this);
    for (const QVariant &v : pairs) {
        const QStringList p = v.toStringList();
        if (p.size() == 2)
            job->pairs << PathPair(p[0], p[1]);
    }
    job->sources = extras;
    job->keepReplaced = keepReplaced;
    job->verify = m_verify;
    if (job->pairs.isEmpty() && extras.isEmpty()) {
        delete job;
        return -1;
    }
    return start(job, job->pairs.isEmpty() ? QStringLiteral("Moving %1 to Trash").arg(itemsText(extras.size()))
                                           : QStringLiteral("Copying %1").arg(itemsText(job->pairs.size())));
}

int FileOps::beginOutsideJob(const QString &label)
{
    JobListModel::Row row;
    row.id = m_nextId++;
    row.kind = QStringLiteral("action");
    row.label = label;
    row.progress = -1;
    row.started = m_clock.elapsed();
    m_outside.insert(row.id);
    m_jobs.add(row);
    m_revealTimer.start();
    return row.id;
}

void FileOps::updateOutsideJob(int id, const QString &detail, double progress)
{
    if (m_outside.contains(id))
        m_jobs.update(id, detail, progress);
}

void FileOps::endOutsideJob(int id)
{
    if (m_outside.remove(id))
        m_jobs.remove(id);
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
    pushUndo({UndoEntry::Rename, QStringLiteral("rename"), {}, {PathPair(path, target)}, {}});
    return {};
}

// Renames pairs (from, to) safely: everything to a temporary name first, then to the
// final names, so swaps (a->b, b->a) and chains work. Rolls back if anything fails.
static QString renamePairsSafely(const QList<PathPair> &pairs)
{
    QList<PathPair> temps;
    int n = 0;
    for (const PathPair &p : pairs) {
        QString tmp;
        do {
            tmp = QFileInfo(p.first).absolutePath() + QStringLiteral("/.kansio-rename-%1").arg(n++);
        } while (lexists(tmp));
        if (::rename(enc(p.first).constData(), enc(tmp).constData()) != 0) {
            const QString err = errnoText(errno);
            for (const PathPair &t : std::as_const(temps))
                ::rename(enc(t.second).constData(), enc(t.first).constData());
            return QStringLiteral("“%1”: %2").arg(QFileInfo(p.first).fileName(), err);
        }
        temps << PathPair(p.first, tmp);
    }
    for (int i = 0; i < pairs.size(); ++i) {
        if (lexists(pairs[i].second)
            || ::rename(enc(temps[i].second).constData(), enc(pairs[i].second).constData()) != 0) {
            const QString err = lexists(pairs[i].second) ? QStringLiteral("Something with that name already exists")
                                                         : errnoText(errno);
            // Undo what's done so far, then put the rest back.
            for (int j = 0; j < i; ++j)
                ::rename(enc(pairs[j].second).constData(), enc(temps[j].second).constData());
            for (const PathPair &t : std::as_const(temps))
                ::rename(enc(t.second).constData(), enc(t.first).constData());
            return QStringLiteral("“%1”: %2").arg(QFileInfo(pairs[i].first).fileName(), err);
        }
    }
    return {};
}

QString FileOps::batchRename(const QVariantList &pairsIn)
{
    QList<PathPair> pairs;
    QSet<QString> targets;
    for (const QVariant &v : pairsIn) {
        const QVariantList l = v.toList();
        const QString from = l.value(0).toString();
        const QString name = l.value(1).toString().trimmed();
        const QString dir = QFileInfo(from).absolutePath();
        if (name.isEmpty() || name == QFileInfo(from).fileName())
            continue;
        if (name.contains(QLatin1Char('/')) || name == QLatin1String(".") || name == QLatin1String(".."))
            return QStringLiteral("“%1” isn't a valid name").arg(name);
        const QString to = joinPath(dir, name);
        if (targets.contains(to))
            return QStringLiteral("Two items would both be called “%1”").arg(name);
        targets.insert(to);
        pairs << PathPair(from, to);
    }
    if (pairs.isEmpty())
        return {};
    const QString err = renamePairsSafely(pairs);
    if (!err.isEmpty())
        return err;
    pushUndo({UndoEntry::Rename, QStringLiteral("rename"), {}, pairs, {}});
    emit message(QStringLiteral("Renamed %1").arg(itemsText(pairs.size())), true, false);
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
    pushUndo({UndoEntry::NewFolder, QStringLiteral("new folder"), {path}, {}, {}});
    return path;
}

static QString templatesDir()
{
    // ~/.config/user-dirs.dirs: XDG_TEMPLATES_DIR="$HOME/Templates"
    QString config = qEnvironmentVariable("XDG_CONFIG_HOME");
    if (config.isEmpty()) config = QDir::homePath() + QStringLiteral("/.config");
    QFile f(config + QStringLiteral("/user-dirs.dirs"));
    if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        for (const QByteArray &raw : f.readAll().split('\n')) {
            const QByteArray line = raw.trimmed();
            if (!line.startsWith("XDG_TEMPLATES_DIR="))
                continue;
            QString v = QString::fromUtf8(line.mid(18)).trimmed();
            if (v.startsWith(QLatin1Char('"')) && v.endsWith(QLatin1Char('"')) && v.size() >= 2)
                v = v.mid(1, v.size() - 2);
            v.replace(QLatin1String("$HOME"), QDir::homePath());
            // Pointing it at home itself means "no templates".
            if (QDir(v) == QDir::home())
                return {};
            return v;
        }
    }
    return QDir::homePath() + QStringLiteral("/Templates");
}

QVariantList FileOps::templates() const
{
    QVariantList out;
    const QString dir = templatesDir();
    if (dir.isEmpty())
        return out;
    const QFileInfoList list = QDir(dir).entryInfoList(QDir::Files | QDir::Readable, QDir::Name | QDir::IgnoreCase);
    for (const QFileInfo &fi : list) {
        if (out.size() >= 12)
            break;
        out << QVariantMap{ { QStringLiteral("path"), fi.absoluteFilePath() },
                            { QStringLiteral("name"), fi.completeBaseName().isEmpty() ? fi.fileName() : fi.completeBaseName() } };
    }
    return out;
}

QString FileOps::createFile(const QString &dir, const QString &templatePath)
{
    const QString base = templatePath.isEmpty() ? QStringLiteral("New file.txt") : QFileInfo(templatePath).fileName();
    const QFileInfo bi(base);
    const QString stem = bi.completeBaseName().isEmpty() ? base : bi.completeBaseName();
    const QString ext = bi.completeBaseName().isEmpty() || bi.suffix().isEmpty() ? QString() : QLatin1Char('.') + bi.suffix();
    QString path = joinPath(dir, base);
    for (int n = 2; lexists(path) && n < 10000; ++n)
        path = joinPath(dir, QStringLiteral("%1 %2%3").arg(stem).arg(n).arg(ext));
    // O_EXCL: never overwrite something that appeared in the meantime.
    const int fd = ::open(enc(path).constData(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
    if (fd < 0) {
        emit message(QStringLiteral("Couldn't create a file here: ") + errnoText(errno), false, true);
        return {};
    }
    bool ok = true;
    if (!templatePath.isEmpty()) {
        QFile in(templatePath);
        if (in.open(QIODevice::ReadOnly)) {
            while (ok && !in.atEnd()) {
                const QByteArray chunk = in.read(1 << 16);
                qsizetype done = 0;
                while (done < chunk.size()) {
                    const ssize_t w = ::write(fd, chunk.constData() + done, size_t(chunk.size() - done));
                    if (w < 0) { ok = false; break; }
                    done += w;
                }
            }
        } else {
            ok = false;
        }
    }
    ::close(fd);
    if (!ok) {
        ::unlink(enc(path).constData());
        emit message(QStringLiteral("Couldn't copy the template “%1”").arg(QFileInfo(templatePath).fileName()), false, true);
        return {};
    }
    // Undo removes it only while it's still as created (same size), so no work is lost.
    pushUndo({UndoEntry::NewFile, QStringLiteral("new file"), {path, QString::number(QFileInfo(path).size())}, {}, {}, {}, 0});
    return path;
}

// ---------------------------------------------------------------- undo and redo

// One step back or forward. While one is still running (moving files back, say), further
// steps wait: they build on its result.
void FileOps::step(bool redo)
{
    if (!m_history.isEmpty()) {
        m_steps << redo;
        return;
    }
    QList<UndoEntry> &list = redo ? m_redo : m_undo;
    if (list.isEmpty()) {
        m_steps.clear();
        return;
    }
    const UndoEntry e = list.takeLast();
    emit undoChanged();
    if (redo)
        redoOne(e);
    else
        undoOne(e);
    if (m_history.isEmpty() && !m_steps.isEmpty())
        step(m_steps.takeFirst());
}

void FileOps::startHistory(FileJob *job, const QString &label, const UndoEntry &e, bool redo)
{
    job->recordUndo = false;
    job->mayQueue = false;
    m_history.insert(job->id, HistoryJob{e, redo, m_epoch});
    start(job, label);
}

// What an undo did becomes the thing to redo, and the other way round.
void FileOps::finishHistory(FileJob *job, const HistoryJob &h)
{
    // Something new was done meanwhile: going forward from here no longer makes sense.
    if (!h.redo && h.epoch != m_epoch)
        return;
    UndoEntry e = h.entry;
    bool any = false;
    switch (e.type) {
    case UndoEntry::Copy:  // undone: the copies went to the trash; redone: they came back
        e.trashed = job->trashed;
        e.paths = job->created;
        any = h.redo ? !e.paths.isEmpty() : !e.trashed.isEmpty();
        break;
    case UndoEntry::Move:
        e.pairs.clear();
        for (const PathPair &p : std::as_const(job->moved))
            e.pairs << (h.redo ? p : PathPair(p.second, p.first));
        any = !e.pairs.isEmpty();
        break;
    case UndoEntry::Swap:
        e.trashed = job->trashed;
        e.paths = job->created;
        any = !e.trashed.isEmpty() || !e.paths.isEmpty();
        break;
    case UndoEntry::Trash:
        e.trashed = job->trashed;
        e.paths = job->created;
        any = h.redo ? !e.trashed.isEmpty() : !e.paths.isEmpty();
        break;
    default:
        break;
    }
    if (any)
        keep(e, !h.redo);
    else if (job->cancelled())
        keep(h.entry, h.redo); // stopped before anything happened: as it was
}

void FileOps::undoOne(UndoEntry e)
{
    switch (e.type) {
    case UndoEntry::Rename: {
        QList<PathPair> back;
        for (const PathPair &p : std::as_const(e.pairs))
            back << PathPair(p.second, p.first);
        const QString err = renamePairsSafely(back);
        if (!err.isEmpty()) {
            emit message(QStringLiteral("Can't undo the rename: ") + err, false, true);
            return;
        }
        QStringList restored;
        for (const PathPair &p : std::as_const(e.pairs))
            restored << p.first;
        keep(e, true);
        emit jobDone(-1, QStringLiteral("undo"), QFileInfo(e.pairs.first().first).absolutePath(), restored);
        return;
    }
    case UndoEntry::Links: {
        e.pairs.clear();
        for (const QString &p : std::as_const(e.paths)) {
            struct stat st;
            if (::lstat(enc(p).constData(), &st) != 0 || !S_ISLNK(st.st_mode))
                continue;
            QByteArray target(PATH_MAX, Qt::Uninitialized);
            const ssize_t len = ::readlink(enc(p).constData(), target.data(), size_t(target.size()));
            if (::unlink(enc(p).constData()) == 0 && len > 0)
                e.pairs << PathPair(QFile::decodeName(target.left(len)), p);
        }
        if (!e.pairs.isEmpty())
            keep(e, true);
        return;
    }
    case UndoEntry::NewFile: {
        const QString p = e.paths.value(0);
        QFile f(p);
        if (!f.exists())
            return;
        if (QString::number(f.size()) != e.paths.value(1)) {
            emit message(QStringLiteral("Can't undo: the file has been changed since"), false, true);
            return;
        }
        // Templates are small; a huge one just can't be redone.
        struct stat st;
        const bool again = f.size() <= (16 << 20) && ::stat(enc(p).constData(), &st) == 0 && f.open(QIODevice::ReadOnly);
        if (again) {
            e.content = f.readAll();
            e.mode = int(st.st_mode & 07777);
        }
        f.close();
        if (::unlink(enc(p).constData()) == 0 && again)
            keep(e, true);
        return;
    }
    case UndoEntry::NewFolder: {
        const QString p = e.paths.first();
        if (::rmdir(enc(p).constData()) != 0)
            emit message(QStringLiteral("Can't undo: the folder isn't empty anymore"), false, true);
        else
            keep(e, true);
        return;
    }
    case UndoEntry::Copy: {
        // Copies go to the trash rather than being deleted, just in case.
        auto *job = new FileJob(m_nextId++, FileJob::Trash, this);
        job->sources = e.paths;
        startHistory(job, QStringLiteral("Undoing copy"), e, false);
        return;
    }
    case UndoEntry::Move: {
        auto *job = new FileJob(m_nextId++, FileJob::MovePairs, this);
        for (const PathPair &p : std::as_const(e.pairs))
            job->pairs << PathPair(p.second, p.first);
        job->dest = QFileInfo(e.pairs.first().first).absolutePath();
        startHistory(job, QStringLiteral("Moving %1 back").arg(itemsText(e.pairs.size())), e, false);
        return;
    }
    case UndoEntry::Swap: {
        auto *job = new FileJob(m_nextId++, FileJob::Swap, this);
        job->sources = e.paths;
        job->restoreItems = e.trashed;
        startHistory(job, QStringLiteral("Undoing copy"), e, false);
        return;
    }
    case UndoEntry::Trash: {
        auto *job = new FileJob(m_nextId++, FileJob::Restore, this);
        job->restoreItems = e.trashed;
        job->dest = QFileInfo(e.trashed.first().original).absolutePath();
        startHistory(job, QStringLiteral("Restoring %1").arg(itemsText(e.trashed.size())), e, false);
        return;
    }
    }
}

void FileOps::redoOne(const UndoEntry &e)
{
    auto failed = [this](const QString &why) { emit message(QStringLiteral("Can't redo: ") + why, false, true); };
    switch (e.type) {
    case UndoEntry::Rename: {
        const QString err = renamePairsSafely(e.pairs);
        if (!err.isEmpty()) {
            failed(err);
            return;
        }
        QStringList now;
        for (const PathPair &p : e.pairs)
            now << p.second;
        keep(e, false);
        emit jobDone(-1, QStringLiteral("undo"), QFileInfo(now.first()).absolutePath(), now);
        return;
    }
    case UndoEntry::Links: {
        UndoEntry made = e;
        made.paths.clear();
        for (const PathPair &p : e.pairs) {
            if (::symlink(enc(p.first).constData(), enc(p.second).constData()) == 0)
                made.paths << p.second;
            else
                failed(errnoText(errno));
        }
        if (made.paths.isEmpty())
            return;
        keep(made, false);
        emit jobDone(-1, QStringLiteral("link"), QFileInfo(made.paths.first()).absolutePath(), made.paths);
        return;
    }
    case UndoEntry::NewFile: {
        const QString p = e.paths.first();
        const int fd = ::open(enc(p).constData(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
        if (fd < 0) {
            failed(errnoText(errno));
            return;
        }
        const bool ok = ::write(fd, e.content.constData(), size_t(e.content.size())) == e.content.size();
        ::fchmod(fd, mode_t(e.mode));
        ::close(fd);
        if (!ok) {
            ::unlink(enc(p).constData());
            failed(QStringLiteral("Not enough free space"));
            return;
        }
        keep(e, false);
        emit jobDone(-1, QStringLiteral("undo"), QFileInfo(p).absolutePath(), {p});
        return;
    }
    case UndoEntry::NewFolder: {
        const QString p = e.paths.first();
        if (::mkdir(enc(p).constData(), 0777) != 0) {
            failed(errnoText(errno));
            return;
        }
        keep(e, false);
        emit jobDone(-1, QStringLiteral("undo"), QFileInfo(p).absolutePath(), {p});
        return;
    }
    case UndoEntry::Copy: {
        auto *job = new FileJob(m_nextId++, FileJob::Restore, this);
        job->restoreItems = e.trashed;
        job->dest = QFileInfo(e.trashed.first().original).absolutePath();
        startHistory(job, QStringLiteral("Bringing %1 back").arg(itemsText(e.trashed.size())), e, true);
        return;
    }
    case UndoEntry::Move: {
        auto *job = new FileJob(m_nextId++, FileJob::MovePairs, this);
        job->pairs = e.pairs;
        job->dest = QFileInfo(e.pairs.first().second).absolutePath();
        startHistory(job, QStringLiteral("Moving %1 again").arg(itemsText(e.pairs.size())), e, true);
        return;
    }
    case UndoEntry::Swap: {
        auto *job = new FileJob(m_nextId++, FileJob::Swap, this);
        job->sources = e.paths;
        job->restoreItems = e.trashed;
        startHistory(job, QStringLiteral("Copying again"), e, true);
        return;
    }
    case UndoEntry::Trash: {
        auto *job = new FileJob(m_nextId++, FileJob::Trash, this);
        job->sources = e.paths;
        startHistory(job, QStringLiteral("Moving %1 to Trash").arg(itemsText(e.paths.size())), e, true);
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
            pushUndo({UndoEntry::Links, QStringLiteral("link"), made, {}, {}});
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
        if (Outside::start(exe, args, dir))
            return true;
    }
    emit message(QStringLiteral("No terminal found. Set $TERMINAL to your terminal."), false, true);
    return false;
}

// ---------------------------------------------------------------- permissions

QVariantList FileOps::users() const
{
    QVariantList out;
    const uid_t me = ::getuid();
    ::setpwent();
    while (struct passwd *p = ::getpwent()) {
        const bool login = p->pw_uid == 0 || (p->pw_uid >= 1000 && p->pw_uid < 60000);
        if (!login && p->pw_uid != me) continue;
        out << QVariantMap{ { QStringLiteral("name"), QString::fromLocal8Bit(p->pw_name) },
                            { QStringLiteral("uid"), int(p->pw_uid) }, { QStringLiteral("me"), p->pw_uid == me } };
    }
    ::endpwent();
    std::sort(out.begin(), out.end(), [](const QVariant &a, const QVariant &b) {
        const QVariantMap x = a.toMap(), y = b.toMap();
        if (x.value("me").toBool() != y.value("me").toBool()) return x.value("me").toBool();
        return x.value("uid").toInt() < y.value("uid").toInt();
    });
    return out;
}

QVariantList FileOps::groups() const
{
    QList<gid_t> mine(256);
    int n = ::getgroups(int(mine.size()), mine.data());
    mine.resize(std::max(0, n));
    mine << ::getgid();
    QVariantList out;
    ::setgrent();
    while (struct group *g = ::getgrent()) {
        out << QVariantMap{ { QStringLiteral("name"), QString::fromLocal8Bit(g->gr_name) },
                            { QStringLiteral("gid"), int(g->gr_gid) },
                            { QStringLiteral("mine"), mine.contains(g->gr_gid) } };
    }
    ::endgrent();
    std::sort(out.begin(), out.end(), [](const QVariant &a, const QVariant &b) {
        const QVariantMap x = a.toMap(), y = b.toMap();
        if (x.value("mine").toBool() != y.value("mine").toBool()) return x.value("mine").toBool();
        return x.value("name").toString() < y.value("name").toString();
    });
    return out;
}

namespace {
bool validName(const QString &n)
{
    static const QRegularExpression rx(QStringLiteral("^[A-Za-z_][A-Za-z0-9_.-]*\\$?$"));
    return n.isEmpty() || rx.match(n).hasMatch();
}

// chmod's symbolic form with X ("u=rwX,g=rX,o=rX") for a recursive change.
QString symbolic(int mode)
{
    QString out;
    const char *who[] = { "u", "g", "o" };
    for (int i = 0; i < 3; ++i) {
        const int bits = (mode >> (6 - 3 * i)) & 7;
        if (i) out += QLatin1Char(',');
        out += QLatin1String(who[i]) + QLatin1Char('=');
        if (bits & 4) out += QLatin1Char('r');
        if (bits & 2) out += QLatin1Char('w');
        if (bits & 1) out += QLatin1Char('X');
    }
    return out;
}
} // namespace

void FileOps::changePermissions(const QStringList &paths, int mode, const QString &owner,
                                const QString &group, bool recursive)
{
    if (!validName(owner) || !validName(group)) {
        emit message(QStringLiteral("That user or group name isn't valid"), false, true);
        return;
    }
    QPointer<FileOps> self(this);
    (void)QtConcurrent::run([self, paths, mode, owner, group, recursive]() {
        uid_t uid = uid_t(-1);
        gid_t gid = gid_t(-1);
        QString error;
        if (!owner.isEmpty()) {
            if (struct passwd *p = ::getpwnam(owner.toLocal8Bit().constData())) uid = p->pw_uid;
            else error = QStringLiteral("No user called “%1”").arg(owner);
        }
        if (!group.isEmpty()) {
            if (struct group *g = ::getgrnam(group.toLocal8Bit().constData())) gid = g->gr_gid;
            else error = QStringLiteral("No group called “%1”").arg(group);
        }
        int changed = 0;
        QStringList needAdmin;
        auto apply = [&](const QByteArray &p, const struct stat &st, bool top) -> bool {
            if (S_ISLNK(st.st_mode))
                return true; // links have no permissions of their own; leave their targets alone
            if (uid != uid_t(-1) || gid != gid_t(-1)) {
                if ((uid != uid_t(-1) && st.st_uid != uid) || (gid != gid_t(-1) && st.st_gid != gid)) {
                    if (::lchown(p.constData(), uid, gid) != 0) {
                        if (errno == EPERM || errno == EACCES) return false;
                        error = QString::fromLocal8Bit(p) + QStringLiteral(": ") + QString::fromLocal8Bit(std::strerror(errno));
                    }
                }
            }
            if (mode >= 0) {
                int bits = mode & 0777;
                if (!top && !S_ISDIR(st.st_mode))
                    bits = (bits & 0666) | ((st.st_mode & 0111) ? (bits & 0111) : 0); // X: run only if it could already
                const mode_t want = (st.st_mode & 07000) | mode_t(bits);
                if ((st.st_mode & 07777) != want && ::chmod(p.constData(), want) != 0) {
                    if (errno == EPERM || errno == EACCES) return false;
                    error = QString::fromLocal8Bit(p) + QStringLiteral(": ") + QString::fromLocal8Bit(std::strerror(errno));
                }
            }
            ++changed;
            return true;
        };
        for (const QString &path : paths) {
            if (!error.isEmpty()) break;
            const QByteArray top = QFile::encodeName(path);
            struct stat st;
            if (::lstat(top.constData(), &st) != 0) continue;
            bool ok = apply(top, st, true);
            if (ok && recursive && S_ISDIR(st.st_mode)) {
                QList<QByteArray> stack{ top };
                while (ok && !stack.isEmpty()) {
                    const QByteArray dir = stack.takeLast();
                    DIR *dp = ::opendir(dir.constData());
                    if (!dp) {
                        if (errno == EACCES) ok = false;
                        continue;
                    }
                    while (dirent *de = ::readdir(dp)) {
                        const char *n = de->d_name;
                        if (n[0] == '.' && (n[1] == 0 || (n[1] == '.' && n[2] == 0))) continue;
                        const QByteArray child = dir + '/' + n;
                        struct stat cs;
                        if (::lstat(child.constData(), &cs) != 0) continue;
                        if (!apply(child, cs, false)) { ok = false; break; }
                        if (S_ISDIR(cs.st_mode) && cs.st_dev == st.st_dev) stack.append(child);
                    }
                    ::closedir(dp);
                }
            }
            if (!ok) needAdmin << path;
        }
        QMetaObject::invokeMethod(qApp, [self, changed, needAdmin, error]() {
            if (self) emit self->permissionsDone(changed, needAdmin, error);
        }, Qt::QueuedConnection);
    });
}

void FileOps::changePermissionsAsAdmin(const QStringList &paths, int mode, const QString &owner,
                                       const QString &group, bool recursive)
{
    if (!validName(owner) || !validName(group) || paths.isEmpty())
        return;
    if (QStandardPaths::findExecutable(QStringLiteral("pkexec")).isEmpty()) {
        emit message(QStringLiteral("Changing these needs pkexec (polkit), which isn't installed"), false, true);
        return;
    }
    // One password prompt: a fixed script, with every value passed as an argument (no
    // file name or user name is ever part of the script text).
    static const QString script = QStringLiteral(
        "o=\"$1\"; m=\"$2\"; r=\"$3\"; shift 3\n"
        // pkexec sets a PATH of its own, without the one place where NixOS has these
        "PATH=\"$PATH:/run/current-system/sw/bin\"\n"
        "set -e\n"
        "if [ -n \"$o\" ]; then chown $r -- \"$o\" \"$@\"; fi\n"
        "if [ -n \"$m\" ]; then chmod $r -- \"$m\" \"$@\"; fi\n");
    QString ownerSpec;
    if (!owner.isEmpty() || !group.isEmpty())
        ownerSpec = owner + (group.isEmpty() ? QString() : QLatin1Char(':') + group);
    QString modeSpec;
    if (mode >= 0)
        modeSpec = recursive ? symbolic(mode) : QString::number(mode & 0777, 8).rightJustified(3, QLatin1Char('0'));
    QStringList args{ QStringLiteral("/bin/sh"), QStringLiteral("-c"), script, QStringLiteral("kansio"),
                      ownerSpec, modeSpec, recursive ? QStringLiteral("-R") : QString() };
    args << paths;
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [this, p](int code, QProcess::ExitStatus st) {
        p->deleteLater();
        if (st == QProcess::NormalExit && code == 0) {
            emit permissionsDone(1, {}, {});
            return;
        }
        if (code == 126 || code == 127) {
            emit message(QStringLiteral("Not changed: the administrator password wasn't given"), false, true);
            return;
        }
        const QString err = QString::fromLocal8Bit(p->readAllStandardError()).trimmed().section(QLatin1Char('\n'), -1);
        emit permissionsDone(0, {}, err.isEmpty() ? QStringLiteral("Changing permissions failed") : err);
    });
    p->start(QStringLiteral("pkexec"), args);
}

QVariantMap FileOps::permissionsOf(const QStringList &paths) const
{
    QVariantMap out;
    bool first = true, mixed = false, anyDir = false, allDir = true, anyFile = false, mine = true;
    mode_t mode = 0;
    uid_t uid = 0;
    gid_t gid = 0;
    bool sameOwner = true, sameGroup = true;
    for (const QString &p : paths) {
        struct stat st;
        if (::stat(QFile::encodeName(p).constData(), &st) != 0) continue;
        const bool dir = S_ISDIR(st.st_mode);
        anyDir |= dir;
        allDir &= dir;
        anyFile |= !dir;
        mine &= st.st_uid == ::getuid();
        if (first) {
            mode = st.st_mode & 0777; uid = st.st_uid; gid = st.st_gid;
            first = false;
        } else {
            mixed |= (st.st_mode & 0777) != mode;
            sameOwner &= st.st_uid == uid;
            sameGroup &= st.st_gid == gid;
        }
    }
    auto uname = [](uid_t u) { struct passwd *p = ::getpwuid(u); return p ? QString::fromLocal8Bit(p->pw_name) : QString::number(u); };
    auto gname = [](gid_t g) { struct group *p = ::getgrgid(g); return p ? QString::fromLocal8Bit(p->gr_name) : QString::number(g); };
    out[QStringLiteral("mode")] = int(mode);
    out[QStringLiteral("mixed")] = mixed;
    out[QStringLiteral("owner")] = sameOwner ? uname(uid) : QString();
    out[QStringLiteral("group")] = sameGroup ? gname(gid) : QString();
    out[QStringLiteral("anyDir")] = anyDir;
    out[QStringLiteral("allDir")] = anyDir && allDir;
    out[QStringLiteral("anyFile")] = anyFile;
    out[QStringLiteral("mine")] = mine;
    return out;
}
