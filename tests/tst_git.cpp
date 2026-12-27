#include "git.h"
#include "helpers.h"

// Git marks, with both of git's hash formats, and that looking into a repository runs nothing
// of it.
class TestGit : public QObject
{
    Q_OBJECT

    std::unique_ptr<QTemporaryDir> m_dir;
    std::unique_ptr<GitStatus> m_git;
    QString repo;

    bool open(const QString &path)
    {
        m_git->setPath(path);
        return QTest::qWaitFor([this] { return m_git->inRepo(); }, 10000);
    }
    QString state(const char *name) const { return m_git->stateOf(m_git->path() + '/' + QString::fromUtf8(name)); }

private slots:
    void init()
    {
        if (!GitStatus::available()) QSKIP("git isn't installed");
        put(QDir::homePath() + "/gitconfig", "[user]\n\temail = a@b\n\tname = n\n");
        m_dir = std::make_unique<QTemporaryDir>(QDir::homePath() + "/work-XXXXXX");
        m_git = std::make_unique<GitStatus>();
        m_git->setActive(true);
        repo = m_dir->filePath("re po");
        QDir().mkpath(repo);
    }
    void cleanup()
    {
        m_git.reset();
        m_dir.reset();
    }

    void marks_data()
    {
        QTest::addColumn<QString>("format");
        QTest::newRow("SHA-1") << "sha1";
        QTest::newRow("SHA-256") << "sha256";
    }
    void marks()
    {
        QFETCH(QString, format);
        if (sh(repo, "git init -q -b main --object-format=" + format + " .").isNull())
            QSKIP("This git doesn't know the format");
        QVERIFY(!sh(repo, "mkdir -p sub/deep 'sp ace' clean only && touch same mod staged gone 'sp ace/f ü' sub/deep/x sub/y clean/z only/k"
                          " && echo something longer > old && git add . && git commit -qm one").isNull());
        QVERIFY(!sh(repo, "echo 1 > mod; echo 2 > staged; git add staged; echo 3 > new; git add new; git mv old 'new name'; rm gone;"
                          " echo 1 > 'sp ace/f ü'; echo 1 > sub/deep/x; mkdir -p un/a; touch un/t un/a/k 'not added' only/fresh").isNull());
        QVERIFY(open(repo));
        QCOMPARE(m_git->branch(), QStringLiteral("main"));
        QCOMPARE(state("same"), QString());
        QCOMPARE(state("mod"), QStringLiteral("modified"));
        QCOMPARE(state("staged"), QStringLiteral("staged"));
        QCOMPARE(state("new"), QStringLiteral("added"));
        QCOMPARE(state("new name"), QStringLiteral("renamed"));
        QCOMPARE(state("not added"), QStringLiteral("untracked"));
        // Folders
        QCOMPARE(state("sp ace"), QStringLiteral("modified"));
        QCOMPARE(state("sub"), QStringLiteral("modified"));
        QCOMPARE(state("only"), QStringLiteral("new"));
        QCOMPARE(state("un"), QStringLiteral("untracked"));
        QCOMPARE(state("clean"), QString());
        QCOMPARE(state(".git"), QString());
        QCOMPARE(m_git->changes(), 10);

        QVERIFY(open(repo + "/sp ace"));
        QCOMPARE(state("f ü"), QStringLiteral("modified"));
        QCOMPARE(m_git->changes(), 1);
        QVERIFY(open(repo + "/un"));
        QCOMPARE(state("a"), QStringLiteral("untracked"));
        QVERIFY(open(repo + "/un/a"));
        QCOMPARE(state("k"), QStringLiteral("untracked"));
        QVERIFY(open(repo + "/clean"));
        QCOMPARE(m_git->changes(), 0);

        // Noticed by itself
        QVERIFY(open(repo));
        sh(repo, "git add -A; git commit -qm two");
        QTRY_COMPARE(m_git->changes(), 0);
        sh(repo, "git checkout -q -b other; echo o > mod; git commit -qam o; git checkout -q main; echo p > mod; git commit -qam p; git merge other");
        QTRY_COMPARE(state("mod"), QStringLiteral("conflict"));
        sh(repo, "git merge --abort; git checkout -q --detach");
        QTRY_VERIFY(m_git->detached());
        QCOMPARE(m_git->branch().size(), 8);
    }
    void aheadAndBehind()
    {
        QVERIFY(!sh(repo, "git init -q -b main . && touch f && git add . && git commit -qm one && git init -q --bare ../up.git"
                          " && git remote add origin ../up.git && git push -qu origin main && touch g && git add . && git commit -qm two"
                          " && git push -q && git reset -q --hard HEAD~1 && touch h && git add . && git commit -qm three"
                          " && touch i && git add . && git commit -qm four").isNull());
        QVERIFY(open(repo));
        QCOMPARE(m_git->ahead(), 2);
        QCOMPARE(m_git->behind(), 1);
    }
    void otherKindsOfFolders()
    {
        QVERIFY(!sh(repo, "git init -q -b main . && mkdir sub && touch sub/y && git add . && git commit -qm one && git worktree add -q ../wt -b wt"
                          " && echo q > sub/y && ln -s \"$PWD/sub\" ../link && mkdir ../empty && cd ../empty && git init -q -b main . && touch k").isNull());
        QVERIFY(open(m_dir->filePath("wt")));
        QCOMPARE(m_git->branch(), QStringLiteral("wt"));
        QVERIFY(open(m_dir->filePath("empty"))); // no commits yet
        QCOMPARE(state("k"), QStringLiteral("untracked"));
        QVERIFY(open(m_dir->filePath("link")));
        QCOMPARE(state("y"), QStringLiteral("modified"));
        m_git->setPath(m_dir->path());
        QTest::qWait(400);
        QVERIFY(!m_git->inRepo());
    }
    // A downloaded repository could name programs in its settings that "git status" would run.
    void nothingIsRun()
    {
        QVERIFY(!sh(repo, "git init -q . && echo a > f && echo '* filter=x' > .gitattributes && git add . && git commit -qm one && echo b > f"
                          " && mkdir -p .git/hooks && T=\"$PWD/../PWNED\" && git config core.fsmonitor \"touch '$T.fsm'; false\""
                          " && git config filter.x.clean \"touch '$T.clean'; cat\" && git config filter.x.process \"touch '$T.process'\""
                          " && git config filter.x.required true && printf '#!/bin/sh\\ntouch \"%s.hook\"\\n' \"$T\" > .git/hooks/post-index-change"
                          " && chmod +x .git/hooks/post-index-change && touch -d '1 hour ago' f").isNull());
        QVERIFY(open(repo));
        QCOMPARE(state("f"), QStringLiteral("modified"));
        const auto traces = [&] { return QDir(m_dir->path()).entryList({"PWNED*"}); };
        QCOMPARE(traces(), QStringList());
        sh(repo, "git status");
        QVERIFY2(!traces().isEmpty(), "the trap doesn't work, so this test shows nothing");
    }
};

KANSIO_TEST_MAIN(TestGit)
#include "tst_git.moc"
