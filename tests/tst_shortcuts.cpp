#include "helpers.h"
#include "shortcuts.h"

#include <QKeySequence>
#include <QSet>
#include <QSignalSpy>

// Which key does what: the defaults, changes to them, and keys that can't be used.
class TestShortcuts : public QObject
{
    Q_OBJECT

    QString m_file;
    std::unique_ptr<Shortcuts> m;

    QStringList bound(const QString &key) const
    {
        QStringList ids;
        for (const QVariant &v : m->bindings())
            if (v.toMap()["key"] == key)
                ids << v.toMap()["id"].toString();
        return ids;
    }
    void again() { m = std::make_unique<Shortcuts>(); }

private slots:
    void init()
    {
        m_file = QDir::homePath() + "/.config/kansio/shortcuts.json";
        QFile::remove(m_file);
        again();
    }

    // Two commands on one key would mean neither works.
    void defaultsAreSound()
    {
        QSet<QString> ids, keys;
        for (const QVariant &v : m->commands()) {
            const QVariantMap c = v.toMap();
            const QString id = c["id"].toString();
            QVERIFY2(!ids.contains(id), qPrintable(id));
            ids << id;
            QVERIFY(!c["label"].toString().isEmpty() && !c["section"].toString().isEmpty());
            for (const QString &k : m->keys(id)) {
                QVERIFY2(!keys.contains(k), qPrintable(k));
                keys << k;
                QCOMPARE(QKeySequence(k, QKeySequence::PortableText).toString(QKeySequence::PortableText), k);
                QCOMPARE(m->problem(k), QString());
            }
        }
        QCOMPARE(m->keys("refresh"), QStringList({"F5", "Ctrl+R"}));
        QCOMPARE(bound("Ctrl+T"), QStringList("newTab"));
        QVERIFY(!m->isChanged("newTab"));
        QVERIFY(!there(m_file)); // nothing written for just looking
    }

    void change()
    {
        QSignalSpy changed(m.get(), &Shortcuts::changed);
        m->set("newTab", {"Ctrl+N", "F8"});
        QCOMPARE(changed.count(), 1);
        QCOMPARE(bound("Ctrl+T"), QStringList());
        QCOMPARE(bound("Ctrl+N"), QStringList("newTab"));
        QCOMPARE(m->labels()["newTab"].toString(), QStringLiteral("Ctrl+N"));
        QVERIFY(m->isChanged("newTab"));
        QCOMPARE(m->changedCommands(), QStringList("newTab"));
        QCOMPARE(m->keyMap()["newTab"].toStringList(), QStringList({"Ctrl+N", "F8"}));
        again(); // remembered
        QCOMPARE(m->keys("newTab"), QStringList({"Ctrl+N", "F8"}));
        m->set("newTab", {"Ctrl+T"}); // back to what it was by hand
        QVERIFY(!m->isChanged("newTab"));
    }
    void none()
    {
        m->set("quit", {});
        again();
        QCOMPARE(m->keys("quit"), QStringList());
        QCOMPARE(m->labels()["quit"].toString(), QString());
        QVERIFY(m->isChanged("quit"));
        m->reset("quit");
        again();
        QCOMPARE(m->keys("quit"), QStringList("Ctrl+Q"));
    }
    // A key only ever does one thing: giving it to a command takes it from the other.
    void taking()
    {
        m->set("refresh", {"F5", "Ctrl+T"});
        QCOMPARE(bound("Ctrl+T"), QStringList("refresh"));
        QCOMPARE(m->keys("newTab"), QStringList());
        QVERIFY(m->isChanged("newTab"));
        m->reset("newTab"); // and it takes it back
        QCOMPARE(bound("Ctrl+T"), QStringList("newTab"));
        QCOMPARE(m->keys("refresh"), QStringList("F5"));
        m->resetAll();
        QCOMPARE(m->keys("refresh"), QStringList({"F5", "Ctrl+R"}));
        again();
        QCOMPARE(m->keys("refresh"), QStringList({"F5", "Ctrl+R"}));
    }
    void owner()
    {
        const QVariantList actions{QVariantMap{{"id", "x1"}, {"name", "Shrink"}, {"shortcut", "Ctrl+J"}},
                                   QVariantMap{{"id", "x2"}, {"name", "Plain"}}};
        QCOMPARE(m->owner("Ctrl+T", actions)["id"].toString(), QStringLiteral("newTab"));
        QCOMPARE(m->owner("Ctrl+J", actions)["id"].toString(), QStringLiteral("action:x1"));
        QCOMPARE(m->owner("Ctrl+J", actions)["label"].toString(), QStringLiteral("Shrink"));
        QVERIFY(m->owner("Ctrl+J", {}).isEmpty());
        QVERIFY(m->owner("", actions).isEmpty());
    }

    void fromPress_data()
    {
        QTest::addColumn<int>("key");
        QTest::addColumn<int>("mods");
        QTest::addColumn<QString>("expected");
        const int C = Qt::ControlModifier, S = Qt::ShiftModifier, A = Qt::AltModifier, K = Qt::KeypadModifier;
        QTest::newRow("letter") << int(Qt::Key_J) << C << "Ctrl+J";
        QTest::newRow("shifted letter") << int(Qt::Key_J) << (C | S) << "Ctrl+Shift+J";
        QTest::newRow("shifted digit") << int(Qt::Key_1) << (C | S) << "Ctrl+Shift+1";
        // Shift is how you type these, not part of the shortcut
        QTest::newRow("question mark") << int(Qt::Key_Question) << (C | S) << "Ctrl+?";
        QTest::newRow("back tab") << int(Qt::Key_Backtab) << (C | S) << "Ctrl+Shift+Tab";
        QTest::newRow("keypad") << int(Qt::Key_Plus) << (C | K) << "Ctrl++";
        QTest::newRow("f key") << int(Qt::Key_F7) << (A | S) << "Alt+Shift+F7";
        QTest::newRow("own letter") << int(Qt::Key_Adiaeresis) << C << QStringLiteral("Ctrl+Ä");
        QTest::newRow("just ctrl") << int(Qt::Key_Control) << C << "";
        QTest::newRow("altgr") << int(Qt::Key_AltGr) << 0 << "";
        QTest::newRow("super") << int(Qt::Key_Super_L) << 0 << "";
        QTest::newRow("unknown") << int(Qt::Key_unknown) << 0 << "";
        QTest::newRow("nothing") << 0 << 0 << "";
    }
    void fromPress()
    {
        QFETCH(int, key);
        QFETCH(int, mods);
        QFETCH(QString, expected);
        QCOMPARE(m->fromPress(key, mods), expected);
    }
    void matches()
    {
        QVERIFY(m->matches("refresh", Qt::Key_R, Qt::ControlModifier));
        QVERIFY(m->matches("refresh", Qt::Key_F5, 0));
        QVERIFY(!m->matches("refresh", Qt::Key_R, 0));
        QVERIFY(!m->matches("terminal", Qt::Key_Control, Qt::ControlModifier));
    }

    void problems()
    {
        for (const char *k : {"Esc", "Tab", "Shift+Tab", "Left", "Shift+Down", "Home", "PgUp", "Shift+End", ""})
            QVERIFY2(!m->problem(QString::fromLatin1(k)).isEmpty(), k);
        for (const char *k : {"Alt+Left", "Ctrl+PgUp", "F4", "Ctrl+Home", "X", "Shift+X", "Space", "Return", "Ctrl+Alt+Del"})
            QCOMPARE(m->problem(QString::fromLatin1(k)), QString());
    }
    // Keys that also type or edit text work only while the files have the keyboard.
    void scope()
    {
        auto binding = [&](const char *key) {
            for (const QVariant &v : m->bindings())
                if (v.toMap()["key"] == QLatin1String(key))
                    return v.toMap();
            return QVariantMap();
        };
        m->set("terminal", {"X", "Shift+Y", "Ctrl+J", "F4"});
        QVERIFY(binding("X")["filesOnly"].toBool() && binding("X")["types"].toBool());
        QVERIFY(binding("Shift+Y")["filesOnly"].toBool() && binding("Shift+Y")["types"].toBool());
        QVERIFY(!binding("Ctrl+J")["filesOnly"].toBool() && !binding("Ctrl+J")["types"].toBool());
        QVERIFY(!binding("F4")["filesOnly"].toBool());
        QVERIFY(binding("Space")["filesOnly"].toBool() && !binding("Space")["types"].toBool());
        QVERIFY(binding("Del")["filesOnly"].toBool());
        QVERIFY(binding("Ctrl+C")["filesOnly"].toBool()); // text fields copy their own
        QVERIFY(!binding("Ctrl+T")["filesOnly"].toBool());
    }
    void pretty()
    {
        QCOMPARE(m->pretty("Alt+Left"), QStringLiteral("Alt+←"));
        QCOMPARE(m->pretty("Return"), QStringLiteral("Enter"));
        QCOMPARE(m->pretty("Shift+Del"), QStringLiteral("Shift+Delete"));
        QCOMPARE(m->pretty("Ctrl++"), QStringLiteral("Ctrl++"));
        QCOMPARE(m->pretty("Meta+E"), QStringLiteral("Super+E"));
    }

    // Written by hand: what can't be understood is left out, the rest works.
    void byHand()
    {
        put(m_file, R"({"refresh": ["ctrl+j", "nonsense key", "Esc"], "gone": ["F4"], "newTab": "F7",
                        "home": ["Ctrl+W"], "terminal": ["Ctrl+J"], "quit": 5})");
        again();
        QCOMPARE(m->keys("refresh"), QStringList("Ctrl+J"));
        QCOMPARE(m->keys("newTab"), QStringList("F7"));
        QCOMPARE(bound("Ctrl+J").size(), 1);
        QCOMPARE(bound("Ctrl+W"), QStringList("home")); // a choice wins over a default
        QCOMPARE(m->keys("quit"), QStringList("Ctrl+Q"));
        m->set("terminal", {"F12"});
        QVERIFY(contents(m_file).contains("gone")); // from a newer version, perhaps
    }
    void brokenFileStays()
    {
        put(m_file, "{ oops");
        again();
        QCOMPARE(m->keys("quit"), QStringList("Ctrl+Q"));
        QSignalSpy said(m.get(), &Shortcuts::message);
        m->set("quit", {"F12"});
        QCOMPARE(said.count(), 1);
        QCOMPARE(contents(m_file), QByteArray("{ oops"));
        QCOMPARE(m->keys("quit"), QStringList("F12")); // until the window closes
    }
    void otherWindow()
    {
        Shortcuts other;
        other.set("quit", {"F12"});
        m->reload();
        QCOMPARE(m->keys("quit"), QStringList("F12"));
    }
};

KANSIO_TEST_MAIN(TestShortcuts)
#include "tst_shortcuts.moc"
