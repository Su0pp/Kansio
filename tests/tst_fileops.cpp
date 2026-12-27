#include "actions.h"
#include "fileops.h"
#include "helpers.h"

#include <QSignalSpy>
#include <fcntl.h>
#include <linux/fiemap.h>
#include <linux/fs.h>
#include <sys/ioctl.h>
#include <unistd.h>

// Copying, moving, trash, undo and redo, pausing, taking turns and checking copies.
class TestFileOps : public QObject
{
    Q_OBJECT

    std::unique_ptr<QTemporaryDir> m_dir, m_far;
    std::unique_ptr<FileOps> m_ops;
    QString a, b, far;          // two folders on one drive, one on another
    QStringList m_messages;
    bool m_error = false;

    JobListModel *jobs() const { return m_ops->jobs(); }
    bool finished() { return QTest::qWaitFor([this] { return jobs()->count() == 0; }, 60000); }
    // Started, and at least a MiB of it is there
    bool under_way(const QString &file) { return QTest::qWaitFor([&] { return QFileInfo(file).size() > 0; }, 10000); }

    // Undoes and redoes the last thing three times over, checking both ends, and leaves it undone.
    void backAndForth(const std::function<bool()> &after, const std::function<bool()> &before)
    {
        for (int i = 0; i < 3; ++i) {
            QVERIFY2(after(), "after doing it");
            QVERIFY(m_ops->canUndo());
            m_ops->undo();
            QVERIFY(finished());
            QVERIFY2(before(), "after undo");
            QVERIFY(m_ops->canRedo());
            m_ops->redo();
            QVERIFY(finished());
        }
        QVERIFY(after());
        QVERIFY(!m_ops->canRedo());
        m_ops->undo();
        QVERIFY(finished());
        QVERIFY(before());
    }

private slots:
    void init()
    {
        TestHooks::slowMs = 0;
        TestHooks::noClone = true; // copies must take their time; see instantCopies()
        TestHooks::bigJob = 4 << 20;
        TestHooks::steady = false;
        TestHooks::damage.clear();
        m_dir = std::make_unique<QTemporaryDir>(QDir::homePath() + QStringLiteral("/work-XXXXXX"));
        m_far = otherDrive(m_dir->path());
        a = m_dir->filePath(QStringLiteral("a"));
        b = m_dir->filePath(QStringLiteral("b"));
        far = m_far ? m_far->path() : QString();
        QDir().mkpath(a);
        QDir().mkpath(b);
        m_ops = std::make_unique<FileOps>();
        m_messages.clear();
        m_error = false;
        connect(m_ops.get(), &FileOps::message, this, [this](const QString &m, bool, bool error) {
            m_messages << m;
            m_error = error;
        });
        put(a + "/one", "one");
        put(a + "/dir/x", "x");
        put(a + "/dir/sub/y", "yy");
    }
    void cleanup()
    {
        m_ops.reset();
        m_far.reset();
        m_dir.reset();
    }

    // ------------------------------------------------------------ undo and redo

    void redoCopy()
    {
        m_ops->copy({a + "/one", a + "/dir"}, b);
        QVERIFY(finished());
        backAndForth([&] { return contents(b + "/one") == "one" && contents(b + "/dir/sub/y") == "yy"; },
                     [&] { return !there(b + "/one") && !there(b + "/dir") && there(a + "/one"); });
    }
    void redoMove()
    {
        m_ops->move({a + "/one", a + "/dir"}, b);
        QVERIFY(finished());
        backAndForth([&] { return contents(b + "/one") == "one" && !there(a + "/one") && contents(b + "/dir/sub/y") == "yy"; },
                     [&] { return !there(b + "/one") && contents(a + "/one") == "one" && there(a + "/dir/sub/y"); });
    }
    void redoMoveBetweenDrives()
    {
        if (!m_far) QSKIP("No second drive to write to");
        m_ops->move({a + "/dir"}, far);
        QVERIFY(finished());
        backAndForth([&] { return contents(far + "/dir/sub/y") == "yy" && !there(a + "/dir"); },
                     [&] { return !there(far + "/dir") && there(a + "/dir/x"); });
    }
    void redoTrash()
    {
        m_ops->trash({a + "/one"});
        QVERIFY(finished());
        backAndForth([&] { return !there(a + "/one"); }, [&] { return contents(a + "/one") == "one"; });
    }
    void redoRename()
    {
        QCOMPARE(m_ops->rename(a + "/one", "uno"), QString());
        backAndForth([&] { return there(a + "/uno") && !there(a + "/one"); },
                     [&] { return there(a + "/one") && !there(a + "/uno"); });
    }
    void redoSwappedNames()
    {
        put(a + "/1", "first");
        put(a + "/2", "second");
        QCOMPARE(m_ops->batchRename({QVariantList{a + "/1", "2"}, QVariantList{a + "/2", "1"}}), QString());
        backAndForth([&] { return contents(a + "/1") == "second" && contents(a + "/2") == "first"; },
                     [&] { return contents(a + "/1") == "first" && contents(a + "/2") == "second"; });
    }
    void redoNewFolder()
    {
        const QString made = m_ops->createFolder(a);
        backAndForth([&] { return QFileInfo(made).isDir(); }, [&] { return !there(made); });
    }
    void redoNewFileFromTemplate()
    {
        put(m_dir->filePath("script.sh"), "#!/bin/sh\n");
        const QString made = m_ops->createFile(a, m_dir->filePath("script.sh"));
        ::chmod(QFile::encodeName(made).constData(), 0755);
        backAndForth([&] { return contents(made) == "#!/bin/sh\n" && (QFileInfo(made).permissions() & QFile::ExeOwner); },
                     [&] { return !there(made); });
    }
    void redoLink()
    {
        m_ops->drop({a + "/one"}, b, Qt::ControlModifier | Qt::ShiftModifier);
        backAndForth([&] { return QFileInfo(b + "/one").isSymLink() && contents(b + "/one") == "one"; },
                     [&] { return !there(b + "/one"); });
    }
    void redoCompress()
    {
        m_ops->compress({a + "/dir"}, b, "arc", "zip");
        QVERIFY(finished());
        backAndForth([&] { return there(b + "/arc.zip"); }, [&] { return !there(b + "/arc.zip"); });
        QCOMPARE(m_ops->redoLabel(), QStringLiteral("Redo compress"));
        // Something new: going forward again no longer makes sense
        m_ops->createFolder(b);
        QVERIFY(!m_ops->canRedo());
        QCOMPARE(m_ops->undoLabel(), QStringLiteral("Undo new folder"));
    }
    void severalStepsAtOnce()
    {
        const QString last = m_far ? far : m_dir->filePath("dir with a space");
        QDir().mkpath(last);
        m_ops->move({a + "/one"}, b);
        QVERIFY(finished());
        m_ops->rename(b + "/one", "two");
        m_ops->move({b + "/two"}, last);
        QVERIFY(finished());
        for (int i = 0; i < 3; ++i)
            m_ops->undo();
        QTRY_VERIFY(there(a + "/one") && !there(b + "/one") && !there(last + "/two"));
        QVERIFY(finished());
        for (int i = 0; i < 3; ++i)
            m_ops->redo();
        QTRY_VERIFY(there(last + "/two") && !there(a + "/one"));
    }

    // ------------------------------------------------------------ pausing and turns

    void pause()
    {
        TestHooks::slowMs = 15;
        putRandom(a + "/big", 40 << 20);
        putRandom(a + "/big2", 8 << 20);
        const int one = m_ops->copy({a + "/big"}, b);
        QVERIFY(under_way(b + "/big"));
        m_ops->setPaused(one, true);
        QTest::qWait(150);
        const qint64 at = QFileInfo(b + "/big").size();
        QTest::qWait(300);
        QCOMPARE(QFileInfo(b + "/big").size(), at);
        QVERIFY(at < (40 << 20));
        QCOMPARE(jobs()->state(one), QStringLiteral("paused"));
        // It lets others by
        const int two = m_ops->copy({a + "/big2"}, b);
        QTRY_COMPARE_WITH_TIMEOUT(jobs()->state(two), QString(), 10000);
        QVERIFY(same(a + "/big2", b + "/big2"));
        QCOMPARE(jobs()->state(one), QStringLiteral("paused"));
        m_ops->setPaused(one, false);
        QVERIFY(finished());
        QVERIFY(same(a + "/big", b + "/big"));
    }
    void bigJobsTakeTurns()
    {
        TestHooks::slowMs = 15;
        putRandom(a + "/big", 40 << 20);
        putRandom(a + "/big2", 8 << 20);
        putRandom(a + "/small", 1 << 20);
        const int one = m_ops->copy({a + "/big"}, b);
        QVERIFY(under_way(b + "/big"));
        const int two = m_ops->copy({a + "/big2"}, b);
        const int small = m_ops->copy({a + "/small"}, b);
        QTRY_COMPARE(jobs()->state(two), QStringLiteral("waiting"));
        QTRY_COMPARE(jobs()->state(small), QString()); // didn't wait
        QCOMPARE(jobs()->state(one), QStringLiteral("running"));
        QVERIFY(!there(b + "/big2"));
        QTRY_COMPARE_WITH_TIMEOUT(jobs()->state(two), QStringLiteral("running"), 20000);
        QCOMPARE(jobs()->state(one), QString());
        QVERIFY(finished());
        QVERIFY(same(a + "/big2", b + "/big2"));
    }
    void startWithoutWaiting()
    {
        TestHooks::slowMs = 15;
        putRandom(a + "/big", 40 << 20);
        putRandom(a + "/big2", 8 << 20);
        m_ops->copy({a + "/big"}, b);
        QVERIFY(under_way(b + "/big"));
        const int two = m_ops->copy({a + "/big2"}, b);
        QTRY_COMPARE(jobs()->state(two), QStringLiteral("waiting"));
        m_ops->startNow(two);
        QCOMPARE(jobs()->state(two), QStringLiteral("running"));
        QVERIFY(finished());
        QVERIFY(same(a + "/big", b + "/big") && same(a + "/big2", b + "/big2"));
    }
    void queueSwitchedOff()
    {
        TestHooks::slowMs = 15;
        m_ops->setQueueJobs(false);
        putRandom(a + "/big", 16 << 20);
        putRandom(a + "/big2", 16 << 20);
        m_ops->copy({a + "/big"}, b);
        m_ops->copy({a + "/big2"}, b);
        QVERIFY(under_way(b + "/big") && under_way(b + "/big2"));
        QCOMPARE(jobs()->count(), 2);
        QVERIFY(finished());
    }
    void pauseAll()
    {
        TestHooks::slowMs = 15;
        putRandom(a + "/big", 40 << 20);
        putRandom(a + "/big2", 8 << 20);
        QDir().mkpath(b + "/c");
        const int one = m_ops->copy({a + "/big"}, b);
        QVERIFY(under_way(b + "/big"));
        const int two = m_ops->copy({a + "/big2"}, b);
        const int three = m_ops->copy({a + "/big2"}, b + "/c");
        QTRY_VERIFY(jobs()->state(two) == "waiting" && jobs()->state(three) == "waiting");
        m_ops->setAllPaused(true);
        QTest::qWait(200);
        for (int id : {one, two, three})
            QCOMPARE(jobs()->state(id), QStringLiteral("paused"));
        QVERIFY(!there(b + "/big2"));
        m_ops->cancel(three);
        QTRY_COMPARE(jobs()->count(), 2);
        m_ops->setAllPaused(false);
        QVERIFY(finished());
        QVERIFY(same(a + "/big", b + "/big") && same(a + "/big2", b + "/big2"));
        QVERIFY(!there(b + "/c/big2"));
    }
    void cancelLeavesNothingBehind()
    {
        TestHooks::slowMs = 15;
        putRandom(a + "/big", 40 << 20);
        const int id = m_ops->copy({a + "/big"}, b);
        QVERIFY(under_way(b + "/big"));
        m_ops->setPaused(id, true);
        m_ops->cancel(id);
        QVERIFY(finished());
        QVERIFY(QDir(b).isEmpty());
    }
    void moveWithinDriveDoesntWait()
    {
        TestHooks::slowMs = 15;
        putRandom(a + "/big", 40 << 20);
        putRandom(a + "/big2", 8 << 20);
        const int one = m_ops->copy({a + "/big"}, b);
        QVERIFY(under_way(b + "/big"));
        m_ops->move({a + "/big2"}, b);
        QTRY_VERIFY_WITH_TIMEOUT(there(b + "/big2"), 2000);
        QCOMPARE(jobs()->state(one), QStringLiteral("running"));
        QVERIFY(finished());
    }
    void quitWithPausedJobs()
    {
        TestHooks::slowMs = 15;
        putRandom(a + "/big", 40 << 20);
        m_ops->copy({a + "/big"}, b);
        QVERIFY(under_way(b + "/big"));
        m_ops->setAllPaused(true);
        m_ops->copy({a + "/big"}, b + "/");
        QElapsedTimer t;
        t.start();
        m_ops.reset();
        QVERIFY(t.elapsed() < 5000);
        QVERIFY(!there(b + "/big"));
    }
    void pause7z()
    {
        if (!m_ops->has7z()) QSKIP("7-Zip isn't installed");
        putRandom(a + "/big", 60 << 20);
        const int id = m_ops->compress({a + "/big"}, b, "arc", "7z", "password");
        QStringList pids;
        QTRY_VERIFY_WITH_TIMEOUT(!(pids = processes("7z", "mhe=on")).isEmpty(), 10000);
        m_ops->setPaused(id, true);
        QTRY_COMPARE(processState(pids.first()), 'T');
        m_ops->cancel(id);
        QVERIFY(finished());
        QVERIFY(processes("7z", "mhe=on").isEmpty());
        QVERIFY(!there(b + "/arc.7z"));
    }
    void pauseCustomAction()
    {
        Actions actions;
        QCoreApplication::processEvents();
        actions.run({{"name", "Count"}, {"command", "for i in $(seq 500); do echo $i > count; sleep .02; done"}}, {}, b);
        QTRY_VERIFY(there(b + "/count"));
        const int id = jobs()->ids().constFirst();
        m_ops->setPaused(id, true);
        QTest::qWait(150);
        const QByteArray at = contents(b + "/count");
        QTest::qWait(300);
        QCOMPARE(contents(b + "/count"), at);
        m_ops->setPaused(id, false);
        QTRY_VERIFY(contents(b + "/count") != at);
        m_ops->setPaused(id, true);
        m_ops->cancel(id);
        QTRY_COMPARE_WITH_TIMEOUT(jobs()->count(), 0, 5000);
    }

    // ------------------------------------------------------------ checked copies

    void verify()
    {
        m_ops->setProperty("verifyCopies", true);
        putRandom(a + "/dir/odd", 3 << 20);
        put(a + "/dir/odd2", QByteArray((2 << 20) + 1, 'x'));
        put(a + "/dir/empty", "");
        m_ops->copy({a + "/dir"}, b);
        QVERIFY(finished());
        QVERIFY2(m_messages.join('|').contains("every file matches") && !m_error, qPrintable(m_messages.join('|')));
        for (const char *f : {"/dir/odd", "/dir/odd2", "/dir/empty", "/dir/sub/y"})
            QVERIFY(same(a + f, b + f));
    }
    void damagedCopyIsRemoved()
    {
        m_ops->setProperty("verifyCopies", true);
        TestHooks::damage = "bad";
        putRandom(a + "/bad", 3 << 20);
        m_ops->copy({a + "/bad", a + "/one"}, b);
        QVERIFY(finished());
        QVERIFY(!there(b + "/bad") && there(b + "/one"));
        QVERIFY(m_error && m_messages.last().contains("different"));
        if (!m_far) QSKIP("No second drive for the rest");
        // The original stays when its copy is bad
        m_ops->move({a + "/bad"}, far);
        QVERIFY(finished());
        QVERIFY(there(a + "/bad") && !there(far + "/bad"));
    }
    void failedReplaceKeepsTheOldFile()
    {
        m_ops->setProperty("verifyCopies", true);
        TestHooks::damage = "bad";
        putRandom(a + "/bad", 3 << 20);
        connect(m_ops.get(), &FileOps::conflict, this, [this](int id, const QVariantMap &) { m_ops->resolveConflict(id, 2, false); });
        put(b + "/bad", "old");
        m_ops->copy({a + "/bad"}, b);
        QVERIFY(finished());
        QCOMPARE(contents(b + "/bad"), QByteArray("old"));
        QCOMPARE(QDir(b).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot).size(), 1);
        if (!m_far) QSKIP("No second drive for the rest");
        put(far + "/bad", "old");
        m_ops->move({a + "/bad"}, far);
        QVERIFY(finished());
        QCOMPARE(contents(far + "/bad"), QByteArray("old"));
        QVERIFY(there(a + "/bad"));
        // and is replaced when all is well
        put(far + "/one", "old");
        m_ops->move({a + "/one"}, far);
        QVERIFY(finished());
        QCOMPARE(contents(far + "/one"), QByteArray("one"));
        QVERIFY(!there(a + "/one"));
    }
    // Writing for USB drives: handed on in pieces, with odd sizes around the piece size.
    void steadyWriting()
    {
        TestHooks::steady = true;
        m_ops->setProperty("verifyCopies", true);
        for (qint64 size : {(16 << 20) - 1, 16 << 20, (48 << 20) + 5}) {
            const QString name = QString::number(size);
            putRandom(a + "/" + name, size);
            m_ops->copy({a + "/" + name}, b);
            QVERIFY(finished());
            QVERIFY(same(a + "/" + name, b + "/" + name));
        }
    }

    // ------------------------------------------------------------ instant copies

    // Needs a btrfs or XFS folder: the home folder's drive, or one named in KANSIO_TEST_COW.
    void instantCopies()
    {
        TestHooks::noClone = false;
        QTemporaryDir cow(qEnvironmentVariable("KANSIO_TEST_COW", m_dir->path()) + "/cow-XXXXXX");
        QVERIFY(cow.isValid());
        const QString from = cow.filePath("from"), to = cow.filePath("to");
        QDir().mkpath(to);
        put(from + "/small", "hello");
        put(from + "/empty", "");
        putRandom(from + "/deep/big", 40 << 20);
        put(from + "/run.sh", "#!/bin/sh\n");
        ::chmod(QFile::encodeName(from + "/run.sh").constData(), 0750);
        if (sh(from, "cp --reflink=always deep/big probe && rm probe").isNull())
            QSKIP("Files can't share data on this drive (set KANSIO_TEST_COW to a btrfs or XFS folder)");

        TestHooks::slowMs = 40; // 1.6 s for a real copy of the big one
        m_ops->setProperty("verifyCopies", true);
        // Something else is busy on the same drive: instant copies don't wait for it
        putRandom(cow.filePath("other"), 30 << 20);
        TestHooks::noClone = true;
        const int busy = m_ops->copy({cow.filePath("other")}, to);
        QVERIFY(under_way(to + "/other"));
        TestHooks::noClone = false;
        QElapsedTimer t;
        t.start();
        const int id = m_ops->copy({from}, to);
        QTRY_COMPARE_WITH_TIMEOUT(jobs()->state(id), QString(), 1000);
        QVERIFY2(t.elapsed() < 1000, qPrintable(QString::number(t.elapsed())));
        QCOMPARE(jobs()->state(busy), QStringLiteral("running"));
        QVERIFY(finished());
        for (const char *f : {"/small", "/empty", "/deep/big", "/run.sh"})
            QVERIFY(same(from + f, to + "/from" + f));
        QVERIFY(QFileInfo(to + "/from/run.sh").permissions() & QFile::ExeOwner);
        QCOMPARE(QFileInfo(to + "/from/deep/big").lastModified(), QFileInfo(from + "/deep/big").lastModified());
        QVERIFY(sharesData(to + "/from/deep/big"));
        // Changing one leaves the other alone
        const QByteArray before = contents(from + "/deep/big");
        QFile f(to + "/from/deep/big");
        QVERIFY(f.open(QIODevice::ReadWrite) && f.write("changed") == 7);
        f.close();
        QCOMPARE(contents(from + "/deep/big"), before);
    }
    static bool sharesData(const QString &path)
    {
        QByteArray buf(sizeof(fiemap) + sizeof(fiemap_extent), '\0');
        auto *map = reinterpret_cast<fiemap *>(buf.data());
        map->fm_length = FIEMAP_MAX_OFFSET;
        map->fm_flags = FIEMAP_FLAG_SYNC;
        map->fm_extent_count = 1;
        const int fd = ::open(QFile::encodeName(path).constData(), O_RDONLY);
        const bool ok = ::ioctl(fd, FS_IOC_FIEMAP, map) == 0 && map->fm_mapped_extents == 1
            && (map->fm_extents[0].fe_flags & FIEMAP_EXTENT_SHARED);
        ::close(fd);
        return ok;
    }

    // ------------------------------------------------------------ speed and time left

    void pace_data()
    {
        QTest::addColumn<double>("perSecond");
        QTest::addColumn<double>("total");
        QTest::addColumn<QString>("text");
        QTest::newRow("done soon") << 100e6 << 640e6 << "100 MB/s  ·  a few seconds left";
        QTest::newRow("seconds") << 100e6 << 2.6e9 << "100 MB/s  ·  25 s left";
        QTest::newRow("a minute") << 100e6 << 6.2e9 << "100 MB/s  ·  1 min left";
        QTest::newRow("minutes") << 1.5e6 << 1.803e9 << "1.5 MB/s  ·  20 min left";
        QTest::newRow("hours") << 10e6 << 48.02e9 << "10 MB/s  ·  1 h 20 min left";
        QTest::newRow("whole hours") << 10e6 << 72.02e9 << "10 MB/s  ·  2 h left";
        QTest::newRow("days") << 100.0 << 1e9 << "100 B/s  ·  more than a day left";
    }
    void pace()
    {
        QFETCH(double, perSecond);
        QFETCH(double, total);
        QFETCH(QString, text);
        // Two seconds in
        QCOMPARE(FileOps::paceText({{1000, 0}, {2000, perSecond}, {3000, perSecond * 2}}, total), text);
    }
    void paceNeedsTime()
    {
        QCOMPARE(FileOps::paceText({}, 10), QString());
        QCOMPARE(FileOps::paceText({{0, 0}, {1000, 5}}, 10), QString());
        QCOMPARE(FileOps::paceText({{0, 5}, {5000, 5}}, 10), QString()); // standing still
    }
    void paceOnTheCard()
    {
        TestHooks::slowMs = 100;
        putRandom(a + "/big", 50 << 20);
        const int id = m_ops->copy({a + "/big"}, b);
        auto text = [&] { return jobs()->count() ? jobs()->data(jobs()->index(0), JobListModel::PaceRole).toString() : QString(); };
        QTRY_VERIFY_WITH_TIMEOUT(text().contains("MB/s") && text().contains("left"), 6000);
        m_ops->setPaused(id, true);
        QCOMPARE(text(), QString());
        m_ops->cancel(id);
        QVERIFY(finished());
    }

    // ------------------------------------------------------------ extracting

    void extractAndTrash()
    {
        m_ops->compress({a + "/dir"}, b, "arc", "zip");
        QVERIFY(finished());
        const QByteArray zip = contents(b + "/arc.zip");
        m_ops->extract({b + "/arc.zip"}, b, false, {}, true);
        QVERIFY(finished());
        // One step: the archive comes back and what was in it goes away
        backAndForth([&] { return same(b + "/dir/sub/y", a + "/dir/sub/y") && !there(b + "/arc.zip"); },
                     [&] { return !there(b + "/dir") && contents(b + "/arc.zip") == zip; });
    }
    void extractKeepsTheArchive()
    {
        m_ops->compress({a + "/dir"}, b, "arc", "zip");
        QVERIFY(finished());
        m_ops->extract({b + "/arc.zip"}, b, false);
        QVERIFY(finished());
        QVERIFY(there(b + "/arc.zip") && there(b + "/dir/x"));
    }
    void brokenArchiveIsntTrashed()
    {
        sh(b, "head -c 300000 /dev/urandom > data && tar czf bad.tar.gz data && rm data && truncate -s 150000 bad.tar.gz");
        put(b + "/none.zip", "not a zip");
        m_ops->extract({b + "/bad.tar.gz", b + "/none.zip"}, b, false, {}, true);
        QVERIFY(finished());
        QVERIFY(m_error);
        QVERIFY(there(b + "/bad.tar.gz") && there(b + "/none.zip"));
        QVERIFY(!there(b + "/data"));
    }
    // Saying Skip to what's already there means nothing was extracted.
    void skippedArchiveIsntTrashed()
    {
        m_ops->compress({a + "/one"}, b, "arc", "zip");
        QVERIFY(finished());
        put(b + "/one", "mine");
        connect(m_ops.get(), &FileOps::conflict, this, [this](int id, const QVariantMap &) {
            m_ops->resolveConflict(id, FileJob::Skip, false);
        });
        m_ops->extract({b + "/arc.zip"}, b, false, {}, true);
        QVERIFY(finished());
        QVERIFY(there(b + "/arc.zip"));
        QCOMPARE(contents(b + "/one"), QByteArray("mine"));
    }
    // The second of three needs a password: the first is done and not extracted again,
    // and what was asked for still holds after the password.
    void extractAndTrashWithPassword()
    {
        m_ops->compress({a + "/one"}, b, "1", "zip");
        QVERIFY(finished());
        m_ops->compress({a + "/dir"}, b, "2", "zip", "secret");
        QVERIFY(finished());
        put(a + "/three", "3");
        m_ops->compress({a + "/three"}, b, "3", "zip");
        QVERIFY(finished());
        QSignalSpy asked(m_ops.get(), &FileOps::passphraseNeeded);
        m_ops->extract({b + "/1.zip", b + "/2.zip", b + "/3.zip"}, b, false, {}, true);
        QVERIFY(finished());
        QCOMPARE(asked.count(), 1);
        const QStringList left = asked[0][0].toStringList();
        QCOMPARE(left, QStringList({b + "/2.zip", b + "/3.zip"}));
        QVERIFY(asked[0][4].toBool());
        QVERIFY(!there(b + "/1.zip") && there(b + "/one"));
        QVERIFY(there(b + "/2.zip"));
        m_ops->extract(left, b, false, "secret", true);
        QVERIFY(finished());
        QVERIFY(there(b + "/dir/x") && there(b + "/three"));
        QVERIFY(!there(b + "/2.zip") && !there(b + "/3.zip"));
    }

    // ------------------------------------------------------------ old things in the Trash

    void cleanTrash()
    {
        const QString trash = QDir::homePath() + "/.local/share/Trash";
        QDir(trash).removeRecursively();
        auto add = [&](const QString &name, const QByteArray &date) {
            put(trash + "/files/" + name, "12345");
            put(trash + "/info/" + name + ".trashinfo", "[Trash Info]\nPath=/x/" + name.toUtf8() + "\n" + date);
        };
        auto ago = [](int days, int minutes = 0) {
            return "DeletionDate=" + QDateTime::currentDateTime().addDays(-days).addSecs(-60 * minutes)
                                         .toString("yyyy-MM-ddThh:mm:ss").toLatin1() + "\n";
        };
        QDir().mkpath(trash + "/files/folder/deep");
        put(trash + "/files/folder/deep/f", "x");
        put(trash + "/info/folder.trashinfo", "[Trash Info]\nPath=/x/folder\n" + ago(400));
        add("old", ago(30, 5));
        add("almost", ago(30, -5));
        add("new", ago(0));
        add("future", ago(-50));
        add("no-date", "");
        add("bad-date", "DeletionDate=whenever\n");
        put(trash + "/files/no-info", "x");
        // A link: it goes, what it leads to stays
        put(a + "/precious", "p");
        QVERIFY(QFile::link(a, trash + "/files/link"));
        put(trash + "/info/link.trashinfo", "[Trash Info]\nPath=/x/link\n" + ago(31));

        QCOMPARE(m_ops->cleanTrash(0), -1); // off
        QCOMPARE(m_ops->oldInTrash(0), 0);
        QCOMPARE(m_ops->oldInTrash(30), 3);
        QVERIFY(m_ops->cleanTrash(30) > 0);
        QVERIFY(finished());
        QStringList left = QDir(trash + "/files").entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::System);
        QCOMPARE(left, QStringList({"almost", "bad-date", "future", "new", "no-date", "no-info"}));
        QCOMPARE(QDir(trash + "/info").entryList(QDir::Files).size(), 5);
        QCOMPARE(contents(a + "/precious"), QByteArray("p"));
        QCOMPARE(m_ops->oldInTrash(30), 0);
        QCOMPARE(m_ops->cleanTrash(30), -1); // nothing left to do
        QVERIFY(!m_ops->canUndo());
        QDir(trash).removeRecursively();
    }
};

KANSIO_TEST_MAIN(TestFileOps)
#include "tst_fileops.moc"
