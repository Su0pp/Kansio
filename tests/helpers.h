#pragma once

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QProcess>
#include <QRandomGenerator>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>
#include <functional>
#include <memory>
#include <sys/stat.h>
#include <sys/statvfs.h>

// Everything happens in a temporary folder that also is the home folder, so tests never see
// or touch the real one (its Trash and settings included).
#define KANSIO_TEST_MAIN(Class) \
    int main(int argc, char **argv) \
    { \
        QTemporaryDir home; \
        home.setAutoRemove(true); \
        qputenv("HOME", home.path().toUtf8()); \
        qputenv("XDG_CONFIG_HOME", (home.path() + "/.config").toUtf8()); \
        qputenv("XDG_DATA_HOME", (home.path() + "/.local/share").toUtf8()); \
        qputenv("XDG_CACHE_HOME", (home.path() + "/.cache").toUtf8()); \
        qputenv("GIT_CONFIG_GLOBAL", (home.path() + "/gitconfig").toUtf8()); \
        qputenv("GIT_CONFIG_NOSYSTEM", "1"); \
        QGuiApplication app(argc, argv); \
        Class test; \
        return QTest::qExec(&test, argc, argv); \
    }

inline QByteArray contents(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("<can't be read>");
}

inline void put(const QString &path, const QByteArray &data)
{
    QDir().mkpath(QFileInfo(path).path());
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size())
        qFatal("Couldn't write %s", qPrintable(path));
}

inline void putRandom(const QString &path, qint64 bytes)
{
    QByteArray data(bytes, Qt::Uninitialized);
    QRandomGenerator::global()->fillRange(reinterpret_cast<quint32 *>(data.data()), bytes / 4);
    put(path, data);
}

// Also true for links that lead nowhere
inline bool there(const QString &path)
{
    struct stat st;
    return ::lstat(QFile::encodeName(path).constData(), &st) == 0;
}

inline bool same(const QString &a, const QString &b)
{
    return there(a) && there(b) && contents(a) == contents(b);
}

// A folder with a lot in it that can only be read. NixOS has next to nothing in /usr.
inline QString bigFolder()
{
    return QFileInfo::exists(QStringLiteral("/nix/store")) ? QStringLiteral("/nix/store") : QStringLiteral("/usr");
}

// Runs a shell command in a folder; its output, or a null array if it failed.
inline QByteArray sh(const QString &folder, const QString &command)
{
    QProcess p;
    p.setWorkingDirectory(folder);
    p.start(QStringLiteral("sh"), {QStringLiteral("-c"), command});
    p.waitForFinished(-1);
    const QByteArray out = p.readAllStandardOutput().trimmed();
    return p.exitCode() == 0 ? (out.isNull() ? QByteArray("") : out) : QByteArray();
}

// A folder on another drive than `path`, or null. KANSIO_TEST_DRIVE names one to use.
inline std::unique_ptr<QTemporaryDir> otherDrive(const QString &path)
{
    struct stat here;
    if (::stat(QFile::encodeName(path).constData(), &here) != 0)
        return nullptr;
    for (const QString &c : {qEnvironmentVariable("KANSIO_TEST_DRIVE"), QStringLiteral("/dev/shm"), QStringLiteral("/tmp"),
                             QStringLiteral("/var/tmp"), qEnvironmentVariable("XDG_RUNTIME_DIR")}) {
        struct stat st;
        struct statvfs fs;
        if (c.isEmpty() || ::stat(QFile::encodeName(c).constData(), &st) != 0 || st.st_dev == here.st_dev
            || ::statvfs(QFile::encodeName(c).constData(), &fs) != 0 || quint64(fs.f_bavail) * fs.f_frsize < (50 << 20))
            continue;
        auto dir = std::make_unique<QTemporaryDir>(c + QStringLiteral("/kansio-test-XXXXXX"));
        if (dir->isValid())
            return dir;
    }
    return nullptr;
}

// Ids of the running programs of this name with `text` among their arguments
inline QStringList processes(const QByteArray &program, const QByteArray &text)
{
    QStringList out;
    for (const QString &pid : QDir(QStringLiteral("/proc")).entryList(QDir::Dirs)) {
        if (!pid[0].isDigit())
            continue;
        const QByteArray line = contents(QStringLiteral("/proc/") + pid + QStringLiteral("/cmdline"));
        const QByteArray name = line.left(line.indexOf('\0'));
        if (name.mid(name.lastIndexOf('/') + 1).startsWith(program) && line.contains(text))
            out << pid;
    }
    return out;
}

// 'T' for a stopped process
inline char processState(const QString &pid)
{
    const QByteArray s = contents(QStringLiteral("/proc/") + pid + QStringLiteral("/stat"));
    const qsizetype at = s.lastIndexOf(')');
    return at > 0 && at + 2 < s.size() ? s[at + 2] : '?';
}
