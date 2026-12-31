#include "diskscan.h"
#include "helpers.h"

// Disk usage (against du) and the duplicate finder.
class TestDiskScan : public QObject
{
    Q_OBJECT

    std::unique_ptr<QTemporaryDir> m_dir;
    QString d;

    static bool scan(DiskUsage &u, const QString &path)
    {
        u.start(path);
        return QTest::qWaitFor([&] { return !u.running(); }, 60000);
    }
    bool find(DuplicateFinder &f, double least, bool hidden)
    {
        f.start(d, least, hidden);
        return QTest::qWaitFor([&] { return f.finished(); }, 60000);
    }
    QStringList group(const DuplicateFinder &f, int wanted) const
    {
        QStringList out;
        int at = -1;
        for (int i = 0; i < f.rowCount(); ++i) {
            if (f.data(f.index(i), DuplicateFinder::HeaderRole).toBool())
                ++at;
            else if (at == wanted)
                out << f.data(f.index(i), DuplicateFinder::PathRole).toString().mid(d.size() + 1);
        }
        out.sort();
        return out;
    }

private slots:
    void init()
    {
        m_dir = std::make_unique<QTemporaryDir>(QDir::homePath() + "/work-XXXXXX");
        d = QFileInfo(m_dir->path()).canonicalFilePath() + "/top";
        QDir().mkpath(d);
    }
    void cleanup() { m_dir.reset(); }

    void sizes()
    {
        putRandom(d + "/a b/five", 5 << 20);
        putRandom(d + "/a b/deep/er/three", 3 << 20);
        put(d + "/.hidden/x", "hi");
        QDir().mkpath(d + "/empty");
        // Counted once, by what's on the drive, without following links
        QVERIFY(!sh(d, "ln 'a b/five' again; truncate -s 1G sparse; ln -s / root; sync").isNull());
        DiskUsage u;
        QVERIFY(scan(u, d));
        const double du = sh(d, "du -sB1 .").split('\t').first().toDouble() - sh(d, "stat -c %b .").toDouble() * 512;
        QVERIFY2(qAbs(u.sizeOf(d) - du) <= 8192, qPrintable(QString("%1, du: %2").arg(u.sizeOf(d)).arg(du)));
        double shares = 0;
        for (const QVariant &i : u.items(d))
            shares += i.toMap().value("share").toDouble();
        QVERIFY(qAbs(shares - 1) < 1e-6);

        u.items(d + "/a b/deep/er"); // looked at, as when picking a file there
        double before = u.sizeOf(d);
        QFile::remove(d + "/a b/deep/er/three");
        u.forgetMissing({d + "/a b/deep/er/three"});
        QVERIFY(before - u.sizeOf(d) >= 3 << 20);
        QDir(d + "/a b").removeRecursively();
        u.forgetMissing({d + "/a b", d + "/never was"});
        QCOMPARE(u.sizeOf(d + "/a b"), 0.0);
    }
    void tilesFitAndDontOverlap()
    {
        for (int i = 1; i <= 12; ++i)
            putRandom(d + QString("/f%1/x").arg(i % 4) + QString::number(i), i * 100000);
        DiskUsage u;
        QVERIFY(scan(u, d));
        const QVariantList tiles = u.tiles(d, 800, 600);
        QVERIFY(tiles.size() >= 12);
        QList<std::pair<int, QRectF>> all;
        for (const QVariant &v : tiles) {
            const QVariantMap t = v.toMap();
            const QRectF r(t["x"].toDouble(), t["y"].toDouble(), t["w"].toDouble(), t["h"].toDouble());
            QVERIFY(QRectF(-0.01, -0.01, 800.02, 600.02).contains(r));
            for (const auto &[depth, o] : std::as_const(all)) {
                const QRectF i = r.intersected(o);
                QVERIFY(depth != t["depth"].toInt() || i.width() * i.height() < 0.01);
            }
            all << std::pair{t["depth"].toInt(), r};
        }
    }
    void manyFilesAreSummedUp()
    {
        for (int i = 0; i < 700; ++i)
            put(d + "/f" + QString::number(i), "x");
        DiskUsage u;
        QVERIFY(scan(u, d));
        const QVariantList items = u.items(d);
        QCOMPARE(items.size(), 301);
        QCOMPARE(items.last().toMap().value("name").toString(), QStringLiteral("400 smaller items"));
    }
    void stoppingAndStartingOver()
    {
        DiskUsage u;
        u.start(bigFolder());
        u.cancel();
        QVERIFY(!u.running());
        put(d + "/x", "x");
        u.start(bigFolder());
        QVERIFY(scan(u, d));
        QCOMPARE(u.path(), d);
        QVERIFY(u.sizeOf(d) >= 0);
        u.start(bigFolder()); // and it goes away while scanning
    }

    void duplicates()
    {
        putRandom(d + "/A", 2 << 20);
        QDir().mkpath(d + "/x/y");
        // Same: copies. Not: other names for one file, links, one byte in the middle, empty files
        QVERIFY(!sh(d, "mkdir .h; cp A x/A2; cp A 'x/y/A 3'; cp A .h/A4; ln -s A link; cp A B;"
                       " printf ZZZZ | dd of=B bs=1 seek=1000000 conv=notrunc 2>/dev/null; cp B x/B2; ln x/B2 x/B2again;"
                       " echo same > s1; echo same > s2; echo diff > s3; : > e1; : > e2").isNull());
        DuplicateFinder f;
        QVERIFY(find(f, 1, false));
        QCOMPARE(f.groups(), 3);
        QCOMPARE(group(f, 0), QStringList({"A", "x/A2", "x/y/A 3"}));
        QCOMPARE(group(f, 1).size(), 2);
        QCOMPARE(group(f, 2), QStringList({"s1", "s2"}));
        QCOMPARE(f.wasted(), 3.0 * (2 << 20) + 5);
        QVERIFY(find(f, 1e6, true));
        QCOMPARE(f.groups(), 2);
        QVERIFY(group(f, 0).contains(".h/A4"));
    }
    void oneAlwaysStays()
    {
        putRandom(d + "/A", 200000);
        QVERIFY(!sh(d, "mkdir -p x/y; cp A x/A2; cp A x/y/A3; touch -d 2001-01-01 x/y/A3; touch -d 2030-01-01 x/A2").isNull());
        DuplicateFinder f;
        QVERIFY(find(f, 1, false));
        const auto stays = [&](const char *which) {
            f.keep(which);
            QStringList left{"A", "x/A2", "x/y/A3"};
            for (const QString &p : f.takeChecked())
                left.removeOne(p.mid(d.size() + 1));
            return left.join('|');
        };
        QCOMPARE(stays("oldest"), QStringLiteral("x/y/A3"));
        QCOMPARE(stays("newest"), QStringLiteral("x/A2"));
        QCOMPARE(stays("shortest"), QStringLiteral("A"));
        f.keep("");
        QCOMPARE(f.checkedCount(), 0);
        QVERIFY(!f.toggle(0)); // the header
        QVERIFY(f.toggle(1) && f.toggle(2));
        QVERIFY(!f.toggle(3)); // the last one
        QVERIFY(f.toggle(1) && f.toggle(3));
    }
    void changedFilesAreLeftAlone()
    {
        putRandom(d + "/A", 200000);
        putRandom(d + "/B", 100000);
        QVERIFY(!sh(d, "cp A A2; cp B B2; cp B B3").isNull());
        DuplicateFinder f;
        QVERIFY(find(f, 1, false));
        f.keep("shortest");
        QCOMPARE(f.takeChecked().size(), 3);
        // The one that was to stay is no longer what it was, so its copies are precious
        QVERIFY(!sh(d, "echo more >> A; echo more >> B2").isNull());
        QCOMPARE(f.takeChecked(), QStringList{d + "/B3"});
        QFile::remove(d + "/B3");
        QFile::remove(d + "/A2");
        f.forgetMissing();
        QCOMPARE(f.groups(), 1);
    }
};

KANSIO_TEST_MAIN(TestDiskScan)
#include "tst_diskscan.moc"
