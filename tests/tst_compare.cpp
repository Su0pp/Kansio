#include "compare.h"
#include "fileops.h"
#include "helpers.h"

#include <fcntl.h>
#include <unistd.h>

// Comparing the two sides of split view, and copying the differences.
class TestCompare : public QObject
{
    Q_OBJECT

    std::unique_ptr<QTemporaryDir> m_dir;
    std::unique_ptr<FolderCompare> m_cmp;
    std::unique_ptr<FileOps> m_ops;
    QString l, r;
    QStringList m_messages;
    bool m_error = false;

    // A file with a date, in seconds
    static void put(const QString &path, const QByteArray &data, qint64 time = 1000000000, long ns = 0)
    {
        ::put(path, data);
        const timespec t[2] = {{time, ns}, {time, ns}};
        ::utimensat(AT_FDCWD, QFile::encodeName(path).constData(), t, 0);
    }
    bool compare(bool contents = false, bool hidden = false)
    {
        const QString error = m_cmp->start(l, r, contents, hidden);
        return error.isEmpty() && done();
    }
    bool done() { return QTest::qWaitFor([this] { return !m_cmp->running(); }, 20000); }
    // "a/b newerLeft copyRight*" for each row; * is ticked
    QStringList rows() const
    {
        QStringList out;
        for (int i = 0; i < m_cmp->rowCount(); ++i) {
            const auto get = [&](int role) { return m_cmp->data(m_cmp->index(i), role); };
            out << QString("%1 %2 %3%4").arg(get(FolderCompare::RelRole).toString(), get(FolderCompare::StateRole).toString(),
                                             get(FolderCompare::ActionRole).toString(), get(FolderCompare::CheckedRole).toBool() ? "*" : "");
        }
        return out;
    }
    bool copy(bool keepReplaced)
    {
        const QVariantMap plan = m_cmp->plan();
        m_messages.clear();
        m_ops->copyDifferences(plan["pairs"].toList(), plan["extras"].toStringList(), keepReplaced);
        return finished();
    }
    bool finished() { return QTest::qWaitFor([this] { return m_ops->jobs()->count() == 0; }, 20000); }
    // Everything in a folder with its contents, to compare whole states
    static QStringList snapshot(const QString &dir)
    {
        QStringList out;
        QDirIterator it(dir, QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            it.next();
            const QFileInfo fi = it.fileInfo();
            out << it.filePath().mid(dir.size()) + (fi.isSymLink() ? " -> " + fi.symLinkTarget() : fi.isDir() ? "/" : " = " + QString::fromUtf8(contents(it.filePath())));
        }
        out.sort();
        return out;
    }

    // One of everything
    void variety()
    {
        for (const QString &d : {l, r}) {
            put(d + "/same", "same");
            put(d + "/deep/er/same", "same");
        }
        put(l + "/fresh", "fresh");
        put(l + "/folder/x", "x");
        put(l + "/folder/sub/.y", "yy");
        put(r + "/extra", "extra");
        put(l + "/deep/er/edited", "new", 2000);
        put(r + "/deep/er/edited", "old", 1000);
        put(l + "/behind", "old", 1000);
        put(r + "/behind", "new", 2000);
        put(l + "/odd", "one");
        put(r + "/odd", "three");
    }

private slots:
    void init()
    {
        m_dir = std::make_unique<QTemporaryDir>(QDir::homePath() + "/work-XXXXXX");
        l = m_dir->filePath("le ft");
        r = m_dir->filePath("right");
        QDir().mkpath(l);
        QDir().mkpath(r);
        m_cmp = std::make_unique<FolderCompare>();
        m_ops = std::make_unique<FileOps>();
        connect(m_ops.get(), &FileOps::message, this, [this](const QString &m, bool, bool e) { m_messages << m; m_error = e; });
    }
    void cleanup()
    {
        m_ops.reset();
        m_cmp.reset();
        m_dir.reset();
    }

    void differences()
    {
        variety();
        QVERIFY(compare());
        QCOMPARE(rows(), QStringList({"behind newerRight copyRight", "deep/er/edited newerLeft copyRight*", "extra onlyRight removeRight",
                                      "folder onlyLeft copyRight*", "fresh onlyLeft copyRight*", "odd different copyRight"}));
        QCOMPARE(m_cmp->same(), 2.0);
        const QModelIndex folder = m_cmp->index(3);
        QCOMPARE(folder.data(FolderCompare::FilesRole).toInt(), 2); // the hidden one too: it gets copied
        QCOMPARE(folder.data(FolderCompare::LeftSizeRole).toInt(), 3);
        m_cmp->setDirection("left");
        QCOMPARE(rows(), QStringList({"behind newerRight copyLeft*", "deep/er/edited newerLeft copyLeft", "extra onlyRight copyLeft*",
                                      "folder onlyLeft removeLeft", "fresh onlyLeft removeLeft", "odd different copyLeft"}));
        m_cmp->setDirection("both");
        QCOMPARE(rows(), QStringList({"behind newerRight copyLeft*", "deep/er/edited newerLeft copyRight*", "extra onlyRight copyLeft*",
                                      "folder onlyLeft copyRight*", "fresh onlyLeft copyRight*", "odd different "}));
        m_cmp->toggle(5); // nothing to do for it, so it can't be ticked
        m_cmp->tick("all");
        QCOMPARE(m_cmp->ticked()["count"].toInt(), 5);
    }
    void marks()
    {
        variety();
        QVERIFY(compare());
        QCOMPARE(m_cmp->mark(l + "/fresh"), QStringLiteral("only"));
        QCOMPARE(m_cmp->mark(l + "/folder"), QStringLiteral("only"));
        QCOMPARE(m_cmp->mark(l + "/folder/sub/.y"), QStringLiteral("only"));
        QCOMPARE(m_cmp->mark(r + "/extra"), QStringLiteral("only"));
        for (const QString &d : {l, r}) {
            QCOMPARE(m_cmp->mark(d + "/deep"), QStringLiteral("inside"));
            QCOMPARE(m_cmp->mark(d + "/deep/er"), QStringLiteral("inside"));
            QCOMPARE(m_cmp->mark(d + "/same"), QString());
            QCOMPARE(m_cmp->mark(d + "/odd"), QStringLiteral("differs"));
        }
        QCOMPARE(m_cmp->mark(l + "/deep/er/edited"), QStringLiteral("newer"));
        QCOMPARE(m_cmp->mark(r + "/deep/er/edited"), QStringLiteral("older"));
        QCOMPARE(m_cmp->mark(m_dir->path()), QString());
        QCOMPARE(m_cmp->counterpart(l + "/deep/er"), r + "/deep/er");
        QCOMPARE(m_cmp->counterpart(r), l);
        QCOMPARE(m_cmp->counterpart(m_dir->path()), QString());
        QCOMPARE(m_cmp->counterpart(l + "2"), QString());
    }
    // USB sticks keep dates to 2 seconds
    void coarseDates()
    {
        put(l + "/a", "x", 1001, 700000000);
        put(r + "/a", "x", 1000);
        put(l + "/b", "x", 1005);
        put(r + "/b", "x", 1000);
        QVERIFY(compare());
        QCOMPARE(rows(), QStringList{"b newerLeft copyRight*"});
    }
    void byContents()
    {
        const QByteArray big(3 << 20, 'x');
        QByteArray other = big;
        other[2 << 20] = 'y';
        put(l + "/redated", big, 1000);
        put(r + "/redated", big, 9000);
        put(l + "/sneaky", big);
        put(r + "/sneaky", other);
        put(l + "/edited", other, 1000);
        put(r + "/edited", big, 9000);
        QVERIFY(compare());
        QCOMPARE(rows(), QStringList({"edited newerRight copyRight", "redated newerRight copyRight"}));
        QVERIFY(compare(true));
        QCOMPARE(rows(), QStringList({"edited newerRight copyRight", "sneaky different copyRight"}));
    }
    void oddThings()
    {
        put(l + "/thing", "file here");
        put(r + "/thing/x", "folder there");
        put(l + "/.hidden", "h");
        put(l + "/.Trash-1000/files/x", "t");
        QVERIFY(!sh(l, "ln -s same link; ln -s one retarget; ln -s /nowhere abs; mkfifo pipe; mkdir empty").isNull());
        QVERIFY(!sh(r, "ln -s same link; ln -s two retarget; touch -h -d 2001-01-01 retarget; ln -s /nowhere abs").isNull());
        QVERIFY(compare());
        QCOMPARE(rows(), QStringList({"empty onlyLeft copyRight*", "retarget newerLeft copyRight*", "thing different "}));
        QVERIFY(compare(false, true));
        QCOMPARE(rows().first(), QStringLiteral(".hidden onlyLeft copyRight*"));
        QCOMPARE(m_cmp->count(), 4);
    }
    void unreadableFoldersArentEmpty()
    {
        if (::geteuid() == 0) QSKIP("root can read everything");
        put(l + "/closed/x", "x");
        put(r + "/closed/x", "x");
        ::chmod(QFile::encodeName(r + "/closed").constData(), 0);
        QVERIFY(compare());
        ::chmod(QFile::encodeName(r + "/closed").constData(), 0755);
        QCOMPARE(rows(), QStringList());
        QCOMPARE(m_cmp->unreadable(), 1);
    }
    void refusals()
    {
        QDir().mkpath(l + "/in");
        QVERIFY(!m_cmp->start(l, l, false, false).isEmpty());
        QVERIFY(!m_cmp->start(l, l + "/in", false, false).isEmpty());
        QVERIFY(!m_cmp->start(l + "/in", l, false, false).isEmpty());
        QVERIFY(!m_cmp->start(l, r + "/none", false, false).isEmpty());
        QVERIFY(!m_cmp->active());
        QDir().mkpath(l + "2"); // starts the same, but isn't inside
        QCOMPARE(m_cmp->start(l, l + "2", false, false), QString());
    }

    void copyThemAndBack_data()
    {
        QTest::addColumn<QString>("direction");
        for (const char *d : {"right", "left", "both"})
            QTest::newRow(d) << d;
    }
    void copyThemAndBack()
    {
        QFETCH(QString, direction);
        variety();
        QVERIFY(compare());
        m_cmp->setDirection(direction);
        m_cmp->tick("all"); // replacing newer ones and removing extras too
        const QStringList before = snapshot(l) + snapshot(r);
        QVERIFY(copy(true));
        QVERIFY2(!m_error, qPrintable(m_messages.join('|')));
        const QStringList after = snapshot(l) + snapshot(r);
        m_cmp->refresh();
        QVERIFY(done());
        QCOMPARE(rows(), direction == "both" ? QStringList{"odd different "} : QStringList());
        if (direction == "right") {
            QCOMPARE(contents(r + "/behind"), QByteArray("old"));
            QVERIFY(!there(r + "/extra"));
            QCOMPARE(contents(r + "/folder/sub/.y"), QByteArray("yy"));
        }
        for (int i = 0; i < 2; ++i) {
            m_ops->undo();
            QVERIFY(finished());
            QCOMPARE(snapshot(l) + snapshot(r), before);
            QVERIFY(!m_ops->canUndo());
            m_ops->redo();
            QVERIFY(finished());
            QCOMPARE(snapshot(l) + snapshot(r), after);
        }
    }
    void withoutKeepingReplaced()
    {
        variety();
        QVERIFY(compare());
        QVERIFY(copy(false));
        QCOMPARE(contents(r + "/deep/er/edited"), QByteArray("new"));
        m_ops->undo();
        QVERIFY(finished());
        QVERIFY(!there(r + "/fresh") && !there(r + "/folder"));
        QCOMPARE(contents(r + "/deep/er/edited"), QByteArray("new")); // the old one is gone, so this stays
    }
    // Between comparing and copying, either side may have been worked on.
    void changedMeanwhile()
    {
        variety();
        put(l + "/fresh2", "2");
        QVERIFY(compare());
        put(r + "/deep/er/edited", "worked on this", 3000);
        put(r + "/fresh", "made here too");
        QFile::remove(l + "/fresh2");
        const QVariantMap plan = m_cmp->plan();
        QCOMPARE(plan["skipped"].toInt(), 3);
        QCOMPARE(plan["pairs"].toList().size(), 1);
        QVERIFY(copy(true));
        QCOMPARE(contents(r + "/deep/er/edited"), QByteArray("worked on this"));
        QCOMPARE(contents(r + "/fresh"), QByteArray("made here too"));
    }
    void damagedCopyReplacesNothing()
    {
        put(l + "/a", "new", 2000);
        put(r + "/a", "old", 1000);
        QVERIFY(compare());
        TestHooks::noClone = true;
        TestHooks::damage = "a";
        m_ops->setProperty("verifyCopies", true);
        const QStringList before = snapshot(r);
        QVERIFY(copy(true));
        TestHooks::damage.clear();
        TestHooks::noClone = false;
        QVERIFY(m_error);
        QCOMPARE(snapshot(r), before);
        QVERIFY(!m_ops->canUndo());
    }
    void cancelled()
    {
        putRandom(l + "/a", 2 << 20);
        putRandom(l + "/b/big", 40 << 20);
        QVERIFY(compare());
        TestHooks::noClone = true;
        TestHooks::slowMs = 15;
        const int id = m_ops->copyDifferences(m_cmp->plan()["pairs"].toList(), {}, true);
        QVERIFY(QTest::qWaitFor([&] { return QFileInfo(r + "/b/big").size() > 0; }, 10000));
        m_ops->cancel(id);
        QVERIFY(finished());
        TestHooks::slowMs = 0;
        TestHooks::noClone = false;
        QVERIFY(same(l + "/a", r + "/a") && !there(r + "/b/big"));
        m_ops->undo();
        QVERIFY(finished());
        QVERIFY(QDir(r).isEmpty());
    }
    void goingAwayWhileComparing()
    {
        l = bigFolder();
        r = "/etc";
        QCOMPARE(m_cmp->start(l, r, false, true), QString());
        m_cmp->stop();
        QVERIFY(!m_cmp->active() && !m_cmp->running());
        QCOMPARE(m_cmp->start(l, r, false, true), QString());
        m_cmp.reset();
    }
};

KANSIO_TEST_MAIN(TestCompare)
#include "tst_compare.moc"
