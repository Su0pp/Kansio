#include "actions.h"
#include "fileops.h"
#include "helpers.h"
#include "outside.h"

// Custom actions: above all that no file name can be taken for a command.
class TestActions : public QObject
{
    Q_OBJECT

    std::unique_ptr<QTemporaryDir> m_dir;
    std::unique_ptr<FileOps> m_ops;
    std::unique_ptr<Actions> m_actions;
    QString d, nasty;
    QStringList m_messages;
    bool m_error = false;

    // Runs a command on these files and waits for it to end.
    bool run(const QString &command, const QStringList &files)
    {
        m_messages.clear();
        m_actions->run({{"name", "Test"}, {"command", command}, {"mode", "background"}}, files, d);
        return QTest::qWaitFor([this] { return !m_messages.isEmpty(); }, 10000);
    }
    QString fitting(const QStringList &files)
    {
        QStringList names;
        for (const QVariant &a : m_actions->forPaths(files))
            names << a.toMap().value("name").toString();
        return names.join(',');
    }

private slots:
    void init()
    {
        m_dir = std::make_unique<QTemporaryDir>(QDir::homePath() + "/work-XXXXXX");
        d = m_dir->filePath("fol der");
        nasty = d + "/a'b\"c $(touch PWN) `touch PWN2` ;x\\n.tar.gz";
        put(nasty, "hi");
        m_messages.clear();
        m_error = false;
        QFile::remove(QDir::homePath() + "/.config/kansio/actions.json");
        m_ops = std::make_unique<FileOps>();
        m_actions = std::make_unique<Actions>();
        QCoreApplication::processEvents();
        connect(m_actions.get(), &Actions::message, this, [this](const QString &m, bool e) { m_messages << m; m_error = e; });
    }
    void cleanup()
    {
        m_actions.reset();
        m_ops.reset();
        m_dir.reset();
    }

    void placeholders_data()
    {
        QTest::addColumn<QString>("words");
        QTest::addColumn<QString>("expected"); // FILE and NAME stand for the nasty ones
        QTest::newRow("plain") << "{file}" << "FILE";
        QTest::newRow("in double quotes") << "\"{name}\"" << "NAME";
        QTest::newRow("in single quotes") << "'{name}'" << "NAME";
        QTest::newRow("in a substitution") << "\"$(printf %s {name})\"" << "NAME";
        QTest::newRow("quoted in a substitution") << "\"$(printf %s \"{name}\")\"" << "NAME";
        QTest::newRow("in backticks") << "\"`printf %s {name}`\"" << "NAME";
        QTest::newRow("ending") << "{ext}" << "tar.gz";
        QTest::newRow("joined up") << "x{ext}y" << "xtar.gzy";
        QTest::newRow("apostrophe before") << "\"it's {ext}\"" << "it's tar.gz";
        QTest::newRow("escaped quotes") << "\\\"{ext}\\\"" << "\"tar.gz\"";
        // ${name} is the shell's, not ours. A Nix build has a variable of that name already.
        QTest::newRow("shell variable") << "${name}x{ext}" << "minextar.gz";
        QTest::newRow("other braces") << "'{\"a\":1}'{ext}" << "{\"a\":1}tar.gz";
    }
    void placeholders()
    {
        QFETCH(QString, words);
        QFETCH(QString, expected);
        expected.replace("FILE", nasty).replace("NAME", QFileInfo(nasty).fileName());
        qputenv("name", "mine");
        QVERIFY(run("printf %s " + words + " > {folder}/out", {nasty}));
        qunsetenv("name");
        QVERIFY2(!m_error, qPrintable(m_messages.join('|')));
        QCOMPARE(QString::fromUtf8(contents(d + "/out")), expected);
        QVERIFY(!there(d + "/PWN") && !there(d + "/PWN2"));
    }
    void namesInParts()
    {
        for (const char *n : {"/b", "/.rc", "/e."})
            put(d + n, "");
        QVERIFY(run("printf '[%s|%s]' {stem} {ext} >> {folder}/out", {d + "/b", d + "/.rc", d + "/e."}));
        QCOMPARE(contents(d + "/out"), QByteArray("[b|][.rc|][e.|]"));
    }
    void allFilesAtOnce()
    {
        put(d + "/b", "");
        QVERIFY(run("printf '<%s>' {files} > {folder}/out", {nasty, d + "/b"}));
        QCOMPARE(QString::fromUtf8(contents(d + "/out")), "<" + nasty + "><" + d + "/b>");
    }
    void runsInTheFolder()
    {
        QVERIFY(run("pwd > out", {}));
        QCOMPARE(QString::fromUtf8(contents(d + "/out").trimmed()), QFileInfo(d).canonicalFilePath());
    }
    void failures()
    {
        QVERIFY(run("echo oops >&2; exit 3", {nasty}));
        QVERIFY(m_error && m_messages.last().contains("oops"));
        put(d + "/b", "");
        put(d + "/c", "");
        QVERIFY(run("test {name} = b || { echo no; exit 1; }", {d + "/b", d + "/c", nasty}));
        QVERIFY2(m_error && m_messages.last().contains("2 of 3"), qPrintable(m_messages.last()));
    }
    void cancelStopsEverythingItStarted()
    {
        m_actions->run({{"name", "Sleep"}, {"command", "sleep 7777 & sleep 7776; {file}"}}, {nasty}, d);
        QTRY_VERIFY(!processes("sleep", "7776").isEmpty() && !processes("sleep", "7777").isEmpty());
        m_ops->cancel(m_ops->jobs()->ids().constFirst());
        QTRY_VERIFY(!m_messages.isEmpty());
        QTRY_VERIFY(processes("sleep", "777").isEmpty());
        QCOMPARE(m_ops->jobs()->count(), 0);
    }
    void appsDontWaitForEachOther()
    {
        put(d + "/b", "");
        put(d + "/c", "");
        QElapsedTimer t;
        t.start();
        m_actions->run({{"name", "App"}, {"command", "sleep 2; touch {file}.done"}, {"mode", "app"}}, {d + "/b", d + "/c"}, d);
        QTRY_VERIFY_WITH_TIMEOUT(there(d + "/b.done") && there(d + "/c.done"), 10000);
        QVERIFY2(t.elapsed() < 3900, qPrintable(QString::number(t.elapsed())));
    }
    void terminal()
    {
        put(d + "/term", "#!/bin/sh\nshift\n\"$@\" > \"" + d.toUtf8() + "/out\" 2>&1\n");
        QFile::setPermissions(d + "/term", QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        // $TERMINAL can have arguments, so no spaces in it
        const QString link = QDir::homePath() + "/fake-terminal";
        QFile::remove(link);
        QVERIFY(QFile::link(d + "/term", link));
        qputenv("TERMINAL", link.toUtf8());
        put(d + "/b", "");
        m_actions->run({{"name", "T"}, {"command", "echo {name}"}, {"mode", "terminal"}}, {d + "/b"}, d);
        QTRY_VERIFY(contents(d + "/out").contains("Done"));
        QVERIFY(contents(d + "/out").startsWith("b\n"));
        qunsetenv("TERMINAL");
    }
    void check()
    {
        QVERIFY(m_actions->check("echo 'x").contains("error"));
        QVERIFY(m_actions->check("no-such-program {file}").contains("warning"));
        QCOMPARE(m_actions->check("cp {file} \"{stem}\""), QVariantMap());
        QCOMPARE(m_actions->check("for f in {files}; do echo $f; done"), QVariantMap());
    }
    void whichFilesTheyAreFor()
    {
        auto add = [&](const char *name, const QStringList &types, const char *ext = "") {
            m_actions->save({{"name", name}, {"command", "x"}, {"types", types}, {"extensions", ext}});
        };
        add("img", {"image"}, "*.foo; .BAR");
        add("dir", {"folder"});
        add("any", {"any"});
        add("txt", {"text"});
        add("arc", {"archive"});
        for (const char *n : {"/p.PNG", "/q.bar", "/r.cpp"})
            put(d + n, "");
        put(d + "/script", "#!/bin/sh\n");
        QCOMPARE(fitting({d + "/p.PNG"}), QStringLiteral("img,any"));
        QCOMPARE(fitting({d + "/p.PNG", d + "/q.bar"}), QStringLiteral("img,any"));
        QCOMPARE(fitting({d}), QStringLiteral("dir,any"));
        QCOMPARE(fitting({d, d + "/r.cpp"}), QStringLiteral("any"));
        QCOMPARE(fitting({d + "/r.cpp"}), QStringLiteral("any,txt"));
        QCOMPARE(fitting({d + "/script"}), QStringLiteral("any,txt"));
        QCOMPARE(fitting({nasty}), QStringLiteral("any,arc"));
    }
    void keptInAFile()
    {
        const QString file = QDir::homePath() + "/.config/kansio/actions.json";
        m_actions->save({{"name", "one"}, {"command", "x"}, {"types", QStringList{"file"}}});
        m_actions->save({{"name", "two"}, {"command", "y"}, {"types", QStringList{"any"}}});
        {
            Actions again;
            QCOMPARE(again.list(), m_actions->list());
            QTest::qWait(20); // for the file to get another time
            again.moveUp(again.list().at(1).toMap().value("id").toString());
        }
        m_actions->reload();
        QCOMPARE(m_actions->list().at(0).toMap().value("name").toString(), QStringLiteral("two"));
        // One with a mistake in it is never written over
        QTest::qWait(20);
        put(file, "[ broken");
        m_actions->save({{"name", "three"}, {"command", "z"}});
        QCOMPARE(contents(file), QByteArray("[ broken"));
    }

    // What starts from here gets the user's environment, without what the Nix wrapper adds
    // for Kansio alone: Qt plugins of another version would end up in other apps.
    void environment()
    {
        qputenv("QT_PLUGIN_PATH", "/nix/store/abc-qtsvg/plugins:/run/current-system/sw/plugins:/nix/store/def-x/plugins");
        qputenv("NIXPKGS_QT6_QML_IMPORT_PATH", "/nix/store/abc-qtdeclarative/qml");
        const QProcessEnvironment env = Outside::environment();
        const QByteArray seen = [&] {
            QProcess p;
            Outside::prepare(p);
            p.start("sh", {"-c", "printf '%s|%s' \"$QT_PLUGIN_PATH\" \"${NIXPKGS_QT6_QML_IMPORT_PATH-unset}\""});
            p.waitForFinished();
            return p.readAll();
        }();
        put(d + "/f", "x");
        const bool started = Outside::start("sh", {"-c", "printf %s \"$QT_PLUGIN_PATH\" > started"}, d);
        qunsetenv("QT_PLUGIN_PATH");
        qunsetenv("NIXPKGS_QT6_QML_IMPORT_PATH");
        QCOMPARE(env.value("QT_PLUGIN_PATH"), QStringLiteral("/run/current-system/sw/plugins"));
        QVERIFY(!env.contains("NIXPKGS_QT6_QML_IMPORT_PATH"));
        QCOMPARE(env.value("PATH"), qEnvironmentVariable("PATH"));
        QCOMPARE(seen, QByteArray("/run/current-system/sw/plugins|unset"));
        QVERIFY(started);
        QTRY_COMPARE(contents(d + "/started"), QByteArray("/run/current-system/sw/plugins"));
        QVERIFY(!Outside::start("no-such-program-here", {}, d));
    }
    // Under Nix the program is .kansio-wrapped, and kansio is what sets things up for it.
    void ownProgram()
    {
        put(d + "/bin/.kansio-wrapped", "x");
        QCOMPARE(Outside::wrapperOf(d + "/bin/.kansio-wrapped"), d + "/bin/.kansio-wrapped");
        put(d + "/bin/kansio", "x");
        QCOMPARE(Outside::wrapperOf(d + "/bin/.kansio-wrapped"), d + "/bin/kansio");
        QCOMPARE(Outside::wrapperOf(d + "/bin/kansio"), d + "/bin/kansio");
    }
};

KANSIO_TEST_MAIN(TestActions)
#include "tst_actions.moc"
