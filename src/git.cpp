#include "git.h"
#include "filemodel.h"
#include "fshelper.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <algorithm>
#include <functional>

namespace {

// The .git folder that covers `dir` (which must be canonical), and the folder it's in.
bool findRepo(const QString &dir, QString *root, QString *gitDir)
{
    QString d = dir;
    while (true) {
        const QString dot = (d == QLatin1String("/") ? QString() : d) + QStringLiteral("/.git");
        const QFileInfo fi(dot);
        if (fi.isDir() && QFile::exists(dot + QStringLiteral("/HEAD"))) {
            *root = d;
            *gitDir = dot;
            return true;
        }
        if (fi.isFile()) {
            // Worktrees and submodules: a file that says where the real one is.
            QFile f(dot);
            if (f.open(QIODevice::ReadOnly)) {
                const QByteArray line = f.read(8192).trimmed();
                if (line.startsWith("gitdir:")) {
                    *root = d;
                    *gitDir = QDir(d).absoluteFilePath(QFile::decodeName(line.mid(7).trimmed()));
                    return true;
                }
            }
        }
        if (d == QLatin1String("/"))
            return false;
        d = QFileInfo(d).path();
    }
}

int weight(const QString &state)
{
    if (state == QLatin1String("conflict")) return 3;
    if (state == QLatin1String("untracked") || state == QLatin1String("new")) return 1;
    return state.isEmpty() ? 0 : 2;
}

} // namespace

GitStatus::GitStatus(QObject *parent)
    : QObject(parent)
{
    m_delay.setSingleShot(true);
    m_delay.setInterval(250);
    connect(&m_delay, &QTimer::timeout, this, &GitStatus::start);
    // git replaces the files in here (index, HEAD) on every commit, add and checkout.
    connect(&m_watch, &QFileSystemWatcher::directoryChanged, this, &GitStatus::refresh);
}

GitStatus::~GitStatus()
{
    stop();
}

bool GitStatus::available()
{
    static const bool there = !QStandardPaths::findExecutable(QStringLiteral("git")).isEmpty();
    return there;
}

void GitStatus::setPath(const QString &p)
{
    if (p == m_path)
        return;
    m_path = p;
    emit pathChanged();
    stop();
    m_again = false;
    set({});
    if (m_active)
        m_delay.start(0);
}

void GitStatus::setActive(bool on)
{
    if (on == m_active)
        return;
    m_active = on;
    emit activeChanged();
    if (on) {
        m_delay.start(0);
    } else {
        // Keeps what it knows: another tab is in front, and this one comes back as it was.
        stop();
        m_delay.stop();
        if (!m_watch.directories().isEmpty())
            m_watch.removePaths(m_watch.directories());
    }
}

void GitStatus::setModel(QAbstractItemModel *m)
{
    if (m == m_model)
        return;
    if (m_model)
        disconnect(m_model, nullptr, this, nullptr);
    m_model = m;
    if (m) {
        connect(m, &QAbstractItemModel::rowsInserted, this, &GitStatus::refresh);
        connect(m, &QAbstractItemModel::rowsRemoved, this, &GitStatus::refresh);
        connect(m, &QAbstractItemModel::modelReset, this, &GitStatus::refresh);
        connect(m, &QAbstractItemModel::dataChanged, this,
                [this](const QModelIndex &, const QModelIndex &, const QList<int> &roles) {
            // Selecting and cutting aren't changes to the files.
            const bool cosmetic = !roles.isEmpty() && std::all_of(roles.begin(), roles.end(), [](int r) {
                return r == FileModel::SelectedRole || r == FileModel::IsCutRole;
            });
            if (!cosmetic)
                refresh();
        });
    }
    emit modelChanged();
}

void GitStatus::refresh()
{
    if (m_active && !m_delay.isActive())
        m_delay.start(250);
}

void GitStatus::stop()
{
    if (!m_proc)
        return;
    QProcess *p = m_proc;
    m_proc.clear();
    p->disconnect(this);
    connect(p, &QProcess::finished, p, &QObject::deleteLater);
    p->setParent(nullptr);
    p->kill();
    if (p->state() == QProcess::NotRunning)
        p->deleteLater();
}

void GitStatus::set(const Info &info)
{
    m_infoPath = m_path;
    if (info == m_info)
        return;
    m_info = info;
    ++m_revision;
    emit changed();
}

void GitStatus::run(const QStringList &args, const std::function<void(int, const QByteArray &)> &done)
{
    auto *p = new QProcess(this);
    m_proc = p;
    m_timedOut = false;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    for (const char *k : {"GIT_DIR", "GIT_WORK_TREE", "GIT_INDEX_FILE", "GIT_PREFIX", "GIT_CONFIG_PARAMETERS"})
        env.remove(QLatin1String(k));
    env.insert(QStringLiteral("GIT_OPTIONAL_LOCKS"), QStringLiteral("0")); // never writes to the repository
    env.insert(QStringLiteral("GIT_TERMINAL_PROMPT"), QStringLiteral("0"));
    env.insert(QStringLiteral("GIT_NO_LAZY_FETCH"), QStringLiteral("1"));
    env.insert(QStringLiteral("GIT_ALLOW_PROTOCOL"), QStringLiteral("none"));
    env.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
    // Settings given this way win over the repository's own.
    QList<std::pair<QString, QString>> conf{{QStringLiteral("core.fsmonitor"), QStringLiteral("false")}};
    for (const QString &f : std::as_const(m_overrides)) {
        conf << std::pair{f + QStringLiteral(".clean"), QString()} << std::pair{f + QStringLiteral(".process"), QString()}
             << std::pair{f + QStringLiteral(".required"), QStringLiteral("false")};
    }
    env.insert(QStringLiteral("GIT_CONFIG_COUNT"), QString::number(conf.size()));
    for (int i = 0; i < conf.size(); ++i) {
        env.insert(QStringLiteral("GIT_CONFIG_KEY_%1").arg(i), conf[i].first);
        env.insert(QStringLiteral("GIT_CONFIG_VALUE_%1").arg(i), conf[i].second);
    }
    p->setProcessEnvironment(env);
    p->setWorkingDirectory(m_path);
    p->setStandardInputFile(QProcess::nullDevice());
    p->setStandardErrorFile(QProcess::nullDevice());

    auto *limit = new QTimer(p);
    limit->setSingleShot(true);
    connect(limit, &QTimer::timeout, p, [this, p] { m_timedOut = true; p->kill(); });
    limit->start(10000);

    auto end = [this, p, done](int code) {
        if (m_proc != p)
            return;
        m_proc.clear();
        const QByteArray out = p->readAllStandardOutput();
        p->deleteLater();
        done(code, out);
    };
    connect(p, &QProcess::finished, this, [end](int code, QProcess::ExitStatus st) {
        end(st == QProcess::NormalExit ? code : -1);
    });
    connect(p, &QProcess::errorOccurred, this, [end](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) end(-1);
    });
    p->start(QStringLiteral("git"), args);
}

void GitStatus::start()
{
    if (!m_active)
        return;
    if (m_proc) {
        m_again = true;
        return;
    }
    if (m_path.isEmpty() || FsHelper::isVirtualPath(m_path) || !available() || FsHelper::isSlowFs(m_path)) {
        set({});
        return;
    }
    const QString dir = QFileInfo(m_path).canonicalFilePath();
    QString root, gitDir;
    const bool found = !dir.isEmpty() && findRepo(dir, &root, &gitDir);
    const QStringList watched = m_watch.directories();
    if (!found || watched != QStringList{gitDir}) {
        if (!watched.isEmpty())
            m_watch.removePaths(watched);
        if (found)
            m_watch.addPath(gitDir);
    }
    if (!found) {
        set({});
        return;
    }
    m_prefix = dir == root ? QString() : dir.mid(root == QLatin1String("/") ? 1 : root.size() + 1) + QLatin1Char('/');

    // Which filters does the repository itself set up? Those programs won't be run.
    m_overrides.clear();
    run({QStringLiteral("config"), QStringLiteral("--show-scope"), QStringLiteral("--name-only"), QStringLiteral("-z"),
         QStringLiteral("--get-regexp"), QStringLiteral("^filter\\.")},
        [this](int code, const QByteArray &out) {
        // 1: there are none. Anything else means git can't say, so better not go on.
        if (code != 0 && code != 1) {
            m_again = false;
            set({});
            return;
        }
        const QList<QByteArray> parts = out.split('\0');
        for (int i = 0; i + 1 < parts.size(); i += 2) {
            if (parts[i] != "local" && parts[i] != "worktree")
                continue;
            const QString key = QString::fromUtf8(parts[i + 1]);
            const int dot = key.lastIndexOf(QLatin1Char('.'));
            const QString name = key.left(dot);
            if (dot > 6 && !m_overrides.contains(name))
                m_overrides << name;
        }
        readStatus(true);
    });
}

void GitStatus::readStatus(bool untracked)
{
    run({QStringLiteral("status"), QStringLiteral("--porcelain=v2"), QStringLiteral("--branch"), QStringLiteral("-z"),
         untracked ? QStringLiteral("--untracked-files=normal") : QStringLiteral("--untracked-files=no"),
         QStringLiteral("--ignore-submodules=dirty"), QStringLiteral("--"), QStringLiteral(".")},
        [this, untracked](int code, const QByteArray &out) {
        // Looking for untracked files is the slow part (a home folder kept in git, say).
        if (m_timedOut && untracked) {
            readStatus(false);
            return;
        }
        set(code == 0 ? parse(out, m_prefix) : Info{});
        if (m_again) {
            m_again = false;
            refresh();
        }
    });
}

GitStatus::Info GitStatus::parse(const QByteArray &out, const QString &prefix)
{
    Info info;
    QString oid;
    const QList<QByteArray> recs = out.split('\0');
    auto note = [&](const QByteArray &rawPath, const QString &state) {
        ++info.changes;
        const QString p = QFile::decodeName(rawPath);
        if (!p.startsWith(prefix) || p == prefix) {
            // An untracked folder further up (or this one): nothing here is tracked.
            if (state == QLatin1String("untracked") && prefix.startsWith(p))
                info.allUntracked = true;
            return;
        }
        const QString rel = p.mid(prefix.size());
        const int slash = rel.indexOf(QLatin1Char('/'));
        const QString name = slash < 0 ? rel : rel.left(slash);
        // Inside a folder only "something changed" matters, not what exactly.
        const bool inside = slash >= 0 && slash != rel.size() - 1;
        if (!inside && state == QLatin1String("deleted"))
            return; // counted, but there's nothing left to mark
        const QString s = !inside || state == QLatin1String("conflict") ? state
                        : state == QLatin1String("untracked") ? QStringLiteral("new") : QStringLiteral("modified");
        QString &have = info.states[name];
        if (weight(s) > weight(have))
            have = s;
    };
    // The path starts after `fields` space-separated fields (and may have spaces itself).
    auto after = [](const QByteArray &r, int fields) {
        int at = 0;
        while (fields-- > 0) {
            at = r.indexOf(' ', at);
            if (at < 0) return QByteArray();
            ++at;
        }
        return r.mid(at);
    };
    for (int i = 0; i < recs.size(); ++i) {
        const QByteArray &r = recs[i];
        if (r.startsWith("# branch.oid ")) {
            oid = QString::fromLatin1(r.mid(13));
        } else if (r.startsWith("# branch.head ")) {
            info.branch = QString::fromUtf8(r.mid(14));
        } else if (r.startsWith("# branch.ab ")) {
            const QList<QByteArray> ab = r.mid(12).split(' ');
            if (ab.size() == 2) {
                info.ahead = ab[0].mid(1).toInt();
                info.behind = ab[1].mid(1).toInt();
            }
        } else if (r.startsWith("1 ") || r.startsWith("2 ")) {
            const char x = r.size() > 3 ? r[2] : '.', y = r.size() > 3 ? r[3] : '.';
            const QString state = y == 'D' || x == 'D' ? QStringLiteral("deleted")
                                : x == 'A' ? QStringLiteral("added")
                                : r[0] == '2' ? QStringLiteral("renamed")
                                : y == '.' ? QStringLiteral("staged") : QStringLiteral("modified");
            note(after(r, r[0] == '2' ? 9 : 8), state);
            if (r[0] == '2')
                ++i; // the old name follows as a record of its own
        } else if (r.startsWith("u ")) {
            note(after(r, 10), QStringLiteral("conflict"));
        } else if (r.startsWith("? ")) {
            note(r.mid(2), QStringLiteral("untracked"));
        }
    }
    if (info.branch == QLatin1String("(detached)")) {
        info.detached = true;
        info.branch = oid.left(8);
    }
    return info;
}

QString GitStatus::stateOf(const QString &filePath) const
{
    if (m_info.branch.isEmpty())
        return {};
    const int slash = filePath.lastIndexOf(QLatin1Char('/'));
    const QString name = filePath.mid(slash + 1);
    if (name == QLatin1String(".git") || filePath.left(slash) != (m_path == QLatin1String("/") ? QString() : m_path))
        return {};
    if (m_info.allUntracked)
        return QStringLiteral("untracked");
    return m_info.states.value(name);
}
