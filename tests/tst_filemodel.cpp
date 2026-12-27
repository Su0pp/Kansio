#include "filemodel.h"
#include "fileops.h"
#include "fshelper.h"
#include "helpers.h"

#include <QDateTime>
#include <QFileInfo>
#include <QRandomGenerator>
#include <QSignalSpy>
#include <sys/time.h>

// What a folder shows and in which order: sorting and grouping.
class TestFileModel : public QObject
{
    Q_OBJECT

    std::unique_ptr<QTemporaryDir> m_dir;
    std::unique_ptr<FileModel> m_model;

    static void age(const QString &path, const QDateTime &when)
    {
        const timeval t{time_t(when.toSecsSinceEpoch()), 0};
        const timeval both[2] = {t, t};
        QVERIFY(::utimes(QFile::encodeName(path).constData(), both) == 0);
    }
    void put(const QString &name, int daysAgo = 0)
    {
        ::put(m_dir->filePath(name), "x");
        age(m_dir->filePath(name), QDateTime::currentDateTime().addDays(-daysAgo));
    }
    void open()
    {
        QSignalSpy loaded(m_model.get(), &FileModel::folderLoaded);
        m_model->navigate(m_dir->path());
        QVERIFY(loaded.wait(10000));
    }
    // "Label: name name | Label: name", the way the view draws it
    QString shown() const
    {
        const QStringList names = m_model->names();
        QStringList out;
        int next = 0;
        for (const QVariant &v : m_model->groups()) {
            const QVariantMap g = v.toMap();
            if (g["first"].toInt() != next)
                return QStringLiteral("groups don't follow each other");
            const int count = g["count"].toInt();
            out << g["label"].toString() + ": " + names.mid(next, count).join(' ');
            next += count;
        }
        if (next != (out.isEmpty() ? 0 : names.size()))
            return QStringLiteral("groups don't cover everything");
        return out.join(" | ");
    }

private slots:
    void init()
    {
        m_dir = std::make_unique<QTemporaryDir>(QDir::homePath() + QStringLiteral("/work-XXXXXX"));
        m_model = std::make_unique<FileModel>();
    }
    void cleanup()
    {
        m_model.reset();
        m_dir.reset();
    }

    void dateGroup_data()
    {
        QTest::addColumn<QString>("when");
        QTest::addColumn<QString>("label");
        // Now is Thursday 2026-08-20 15:00, and weeks start on Monday (the 17th).
        QTest::newRow("this morning") << "2026-08-20T00:00:00" << "Today";
        QTest::newRow("clock is off") << "2027-01-01T00:00:00" << "Today";
        QTest::newRow("a minute before midnight") << "2026-08-19T23:59:59" << "Yesterday";
        QTest::newRow("tuesday") << "2026-08-18T12:00:00" << "Earlier this week";
        QTest::newRow("monday") << "2026-08-17T00:00:00" << "Earlier this week";
        QTest::newRow("sunday") << "2026-08-16T23:59:59" << "Last week";
        QTest::newRow("a week before monday") << "2026-08-10T00:00:00" << "Last week";
        QTest::newRow("the 9th") << "2026-08-09T23:59:59" << "Earlier this month";
        QTest::newRow("the 1st") << "2026-08-01T00:00:00" << "Earlier this month";
        QTest::newRow("july 31") << "2026-07-31T23:59:59" << "Last month";
        QTest::newRow("july 1") << "2026-07-01T00:00:00" << "Last month";
        QTest::newRow("june") << "2026-06-30T23:59:59" << "Earlier this year";
        QTest::newRow("january") << "2026-01-01T00:00:00" << "Earlier this year";
        QTest::newRow("last year") << "2025-12-31T23:59:59" << "2025";
        QTest::newRow("long ago") << "1999-05-05T12:00:00" << "1999";
    }
    void dateGroup()
    {
        QFETCH(QString, when);
        QFETCH(QString, label);
        const DateGroups g(QDateTime::fromString("2026-08-20T15:00:00", Qt::ISODate), Qt::Monday);
        QCOMPARE(g.label(g.of(QDateTime::fromString(when, Qt::ISODate).toMSecsSinceEpoch())), label);
    }
    // January: last month and last week are in another year, and still called that.
    void dateGroupInJanuary()
    {
        const DateGroups g(QDateTime::fromString("2026-01-08T10:00:00", Qt::ISODate), Qt::Monday);
        auto label = [&](const char *when) {
            return g.label(g.of(QDateTime::fromString(QString::fromLatin1(when), Qt::ISODate).toMSecsSinceEpoch()));
        };
        QCOMPARE(label("2025-12-30T10:00:00"), QStringLiteral("Last week"));
        QCOMPARE(label("2025-12-20T10:00:00"), QStringLiteral("Last month"));
        QCOMPARE(label("2025-11-20T10:00:00"), QStringLiteral("2025"));
        QCOMPARE(g.label(g.of(0)), QStringLiteral("No date"));
    }

    void notGrouped()
    {
        put("b");
        put("a", 5000);
        open();
        QCOMPARE(m_model->names(), QStringList({"a", "b"}));
        QCOMPARE(shown(), QString());
    }
    void byDate()
    {
        put("b-new");
        put("a-new");
        put("old", 800);
        put("older", 5000);
        QDir(m_dir->path()).mkdir("folder");
        m_model->setGroupBy(FileModel::GroupDate);
        open();
        const QString y1 = QString::number(QDate::currentDate().addDays(-800).year());
        const QString y2 = QString::number(QDate::currentDate().addDays(-5000).year());
        // Folders are among the rest, first in their group.
        QCOMPARE(shown(), QString("Today: folder a-new b-new | %1: old | %2: older").arg(y1, y2));
        m_model->setSortAscending(false); // turns the names around, not the groups
        QCOMPARE(shown(), QString("Today: folder b-new a-new | %1: old | %2: older").arg(y1, y2));
        m_model->setSortKey(FileModel::SortModified);
        QVERIFY(shown().startsWith("Today: "));
        m_model->setSortAscending(true); // oldest first: the groups follow
        QVERIFY2(shown().startsWith(y2 + ": older | " + y1 + ": old | Today: "), qPrintable(shown()));
    }
    void byType()
    {
        for (const char *n : {"song.flac", "z.png", "a.jpg", "film.mkv", "letter.odt", "x.zip", "main.cpp", "app.ts",
                              "game.AppImage", "stuff.zzz", "README"})
            put(n);
        QDir(m_dir->path()).mkdir("folder");
        m_model->setGroupBy(FileModel::GroupType);
        open();
        QCOMPARE(shown(), QStringLiteral("Folders: folder | Images: a.jpg z.png | Videos: film.mkv | Music: song.flac"
                                         " | Documents: letter.odt | Archives: x.zip | Code: app.ts main.cpp"
                                         " | Apps: game.AppImage | Other files: README stuff.zzz"));
        m_model->setGroupBy(FileModel::GroupNone);
        QCOMPARE(shown(), QString());
        QCOMPARE(m_model->names().first(), QStringLiteral("folder"));
    }
    void followsTheFilter()
    {
        put("a.png");
        put("b.zip");
        m_model->setGroupBy(FileModel::GroupType);
        open();
        m_model->setFilter("b");
        QCOMPARE(shown(), QStringLiteral("Archives: b.zip"));
        m_model->setFilter("nothing");
        QCOMPARE(shown(), QString());
    }
    // Files coming, going and changing group while the folder is open
    void liveChanges()
    {
        put("a", 800);
        put("b");
        m_model->setGroupBy(FileModel::GroupDate);
        open();
        const QString year = QString::number(QDate::currentDate().addDays(-800).year());
        QSignalSpy groups(m_model.get(), &FileModel::groupsChanged);
        put("c");
        QTRY_COMPARE(shown(), QString("Today: b c | %1: a").arg(year));
        QVERIFY(groups.count() > 0);
        put("a"); // touched: moves up
        m_model->refresh();
        QTRY_COMPARE(shown(), QStringLiteral("Today: a b c"));
        QFile::remove(m_dir->filePath("b"));
        QTRY_COMPARE(shown(), QStringLiteral("Today: a c"));
    }
    // The rows a view keeps from the model's signals alone have to end up the same as the
    // model's, whatever changes between two looks at the folder.
    void viewsKeepUp_data()
    {
        QTest::addColumn<int>("sortKey");
        QTest::addColumn<int>("groupBy");
        QTest::newRow("by name") << int(FileModel::SortName) << int(FileModel::GroupNone);
        QTest::newRow("by date") << int(FileModel::SortModified) << int(FileModel::GroupNone);
        QTest::newRow("by size, grouped by date") << int(FileModel::SortSize) << int(FileModel::GroupDate);
        QTest::newRow("grouped by type") << int(FileModel::SortName) << int(FileModel::GroupType);
    }
    void viewsKeepUp()
    {
        QFETCH(int, sortKey);
        QFETCH(int, groupBy);
        FileModel &m = *m_model;
        m.setSortKey(sortKey);
        m.setGroupBy(groupBy);
        const QStringList ends{"txt", "png", "zip"};
        auto file = [&](int i) { return QString("f%1.%2").arg(i).arg(ends[i % 3]); };
        for (int i = 0; i < 40; ++i)
            put(file(i), i % 9);
        open();

        auto row = [&](int i) {
            const QModelIndex x = m.index(i);
            return x.data(FileModel::NameRole).toString() + ' ' + x.data(FileModel::SizeRole).toString() + ' '
                 + x.data(FileModel::ModifiedRole).toString();
        };
        QStringList view;
        int resets = 0;
        auto all = [&] { view.clear(); for (int i = 0; i < m.rowCount(); ++i) view << row(i); };
        all();
        connect(&m, &QAbstractItemModel::modelReset, this, [&] { ++resets; all(); });
        connect(&m, &QAbstractItemModel::rowsInserted, this, [&](const QModelIndex &, int a, int b) {
            for (int i = a; i <= b; ++i) view.insert(i, row(i));
        });
        connect(&m, &QAbstractItemModel::rowsRemoved, this, [&](const QModelIndex &, int a, int b) {
            view.remove(a, b - a + 1);
        });
        connect(&m, &QAbstractItemModel::dataChanged, this, [&](const QModelIndex &a, const QModelIndex &b, const QList<int> &roles) {
            if (roles.isEmpty()) for (int i = a.row(); i <= b.row(); ++i) view[i] = row(i);
        });

        QRandomGenerator random(7); // the same every time
        for (int round = 0; round < 25; ++round) {
            const int changes = int(random.bounded(6));
            for (int c = 0; c < changes; ++c) {
                const QString name = file(int(random.bounded(60)));
                switch (random.bounded(3)) {
                case 0: QFile::remove(m_dir->filePath(name)); break;
                case 1: put(name, int(random.bounded(40))); break;
                default: ::put(m_dir->filePath(name), QByteArray(int(random.bounded(5000)), 'x')); break;
                }
            }
            // One refresh of our own; the watcher's may come in between as well.
            QSignalSpy done(&m, &FileModel::countChanged);
            m.refresh();
            QVERIFY(done.wait(5000));
            // What a new model makes of the folder is what this one has to show.
            FileModel fresh;
            fresh.setSortKey(sortKey);
            fresh.setGroupBy(groupBy);
            QSignalSpy loaded(&fresh, &FileModel::folderLoaded);
            fresh.navigate(m_dir->path());
            QVERIFY(loaded.wait(5000));
            QTRY_COMPARE(m.names(), fresh.names());
            QCOMPARE(m.groups(), fresh.groups());
            QStringList now;
            for (int i = 0; i < m.rowCount(); ++i) now << row(i);
            QCOMPARE(view, now);
        }
        QCOMPARE(resets, 0); // few changes: rows come and go one by one
    }
    // Names, links, permissions and the like, read the way they always were.
    void whatFilesAre()
    {
        const QDir d(m_dir->path());
        put("a.tar.GZ");
        put(".bashrc");
        put(".hidden.conf");
        put("run.sh");
        put("no-suffix.");
        QFile::setPermissions(d.filePath("run.sh"), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        QVERIFY(QFile::link(d.filePath("run.sh"), d.filePath("link-to-file")));
        QVERIFY(QFile::link(d.filePath("nowhere"), d.filePath("broken")));
        d.mkpath("sub/one");
        d.mkpath("sub/two");
        QVERIFY(QFile::link(d.filePath("sub"), d.filePath("link-to-dir")));
        const QByteArray odd = QFile::encodeName(m_dir->path()) + "/\xc3\xa4 \n%41";
        QFile f(QFile::decodeName(odd));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.close();
        m_model->setShowHidden(true);
        open();
        QCOMPARE(m_model->rowCount(), 10);
        for (int i = 0; i < m_model->rowCount(); ++i) {
            const FileEntry &e = *m_model->entry(i);
            const QFileInfo fi(e.path);
            QCOMPARE(e.path, d.filePath(e.name));
            QCOMPARE(e.isLink, fi.isSymLink());
            QCOMPARE(e.isDir, fi.isDir());
            QCOMPARE(e.isHidden, e.name.startsWith('.'));
            QCOMPARE(e.isExec, !fi.isDir() && fi.isExecutable());
            // A link that leads nowhere has no date
            QCOMPARE(e.mtime, fi.exists() ? fi.lastModified().toMSecsSinceEpoch() : 0);
            if (!e.isDir)
                QCOMPARE(e.size, fi.size());
            QCOMPARE(e.childCount, e.isDir ? 2 : -1);
        }
        auto suffix = [&](const QString &n) { return m_model->entry(m_model->indexOfPath(d.filePath(n)))->suffix; };
        QCOMPARE(suffix("a.tar.GZ"), QStringLiteral("gz"));
        QCOMPARE(suffix(".bashrc"), QString());
        QCOMPARE(suffix(".hidden.conf"), QStringLiteral("conf"));
        QCOMPARE(suffix("no-suffix."), QString());
    }
    void naturalOrder()
    {
        const QStringList sorted{"1", "2a", "2B", "10", "010b", "a", "A2", "a10", "Äa", "b", "ä b"};
        for (const QString &a : sorted) {
            QCOMPARE(FsHelper::naturalCompare(a, a), 0);
            for (const QString &b : sorted)
                QCOMPARE(FsHelper::naturalCompare(a, b), -FsHelper::naturalCompare(b, a));
        }
        QVERIFY(FsHelper::naturalCompare("a2", "A10") < 0);
        QVERIFY(FsHelper::naturalCompare("File 09", "file 10") < 0);
        QVERIFY(FsHelper::naturalCompare("b", "ä") < 0);
        QCOMPARE(FsHelper::naturalCompare("Äiti", "äITI"), 0);
        QVERIFY(FsHelper::naturalCompare("Z", "_") > 0); // letters fold to small ones: _ comes first
    }
    void entry()
    {
        put("a.png");
        put("b.png");
        open();
        FileRef ref;
        QSignalSpy changed(&ref, &FileRef::changed), state(&ref, &FileRef::stateChanged);
        ref.setModel(m_model.get());
        ref.setRow(1);
        QCOMPARE(ref.property("name").toString(), QStringLiteral("b.png"));
        changed.clear();
        state.clear();
        m_model->select(1, FileModel::Replace);
        QVERIFY(ref.property("selected").toBool());
        QVERIFY(state.count() > 0);
        QCOMPARE(changed.count(), 0); // selecting doesn't redo the rest of the item
        m_model->setSortAscending(false);
        QCOMPARE(ref.property("name").toString(), QStringLiteral("a.png"));
        QVERIFY(changed.count() > 0);
        ref.setRow(7);
        QCOMPARE(ref.property("name").toString(), QString());
        m_model.reset();
        QCOMPARE(ref.property("name").toString(), QString()); // and no crash
    }
};

KANSIO_TEST_MAIN(TestFileModel)
#include "tst_filemodel.moc"
