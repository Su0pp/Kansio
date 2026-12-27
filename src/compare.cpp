#include "compare.h"

#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>

#include <algorithm>
#include <climits>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <functional>
#include <map>
#include <sys/stat.h>
#include <unistd.h>

namespace {

constexpr qint64 kSameTime = 2000000000; // ns

struct Entry {
    qint64 size = 0, mtime = 0;
    mode_t type = 0;
};

qint64 mtimeOf(const struct stat &st)
{
    return qint64(st.st_mtim.tv_sec) * 1000000000 + st.st_mtim.tv_nsec;
}

QByteArray joined(const QByteArray &dir, const QByteArray &name)
{
    return dir.isEmpty() ? name : dir.endsWith('/') ? dir + name : dir + '/' + name;
}

// Housekeeping of drives, not somebody's files
bool isPlumbing(const char *name)
{
    return std::strncmp(name, ".Trash-", 7) == 0 || std::strcmp(name, ".Trash") == 0 || std::strcmp(name, "lost+found") == 0
        || std::strcmp(name, "System Volume Information") == 0 || std::strcmp(name, "$RECYCLE.BIN") == 0;
}

bool readDir(const QByteArray &path, bool hidden, bool top, std::map<QByteArray, Entry> &out)
{
    DIR *d = ::opendir(path.constData());
    if (!d)
        return false;
    while (const dirent *e = ::readdir(d)) {
        const char *n = e->d_name;
        if (n[0] == '.' && (!hidden || !n[1] || (n[1] == '.' && !n[2])))
            continue;
        if (top && isPlumbing(n))
            continue;
        struct stat st;
        if (::fstatat(::dirfd(d), n, &st, AT_SYMLINK_NOFOLLOW) != 0)
            continue;
        const mode_t t = st.st_mode & S_IFMT;
        if (t != S_IFREG && t != S_IFDIR && t != S_IFLNK)
            continue; // sockets and the like can't be copied anyway
        out[n] = {qint64(st.st_size), mtimeOf(st), t};
    }
    ::closedir(d);
    return true;
}

FolderCompare::Side sideOf(const Entry &e)
{
    return {e.type == S_IFDIR ? 0 : e.size, e.mtime, e.type == S_IFDIR};
}

QString parentOf(const QString &rel)
{
    const qsizetype slash = rel.lastIndexOf(QLatin1Char('/'));
    return slash < 0 ? QString() : rel.left(slash);
}

} // namespace

FolderCompare::FolderCompare(QObject *parent)
    : QAbstractListModel(parent)
{
    m_pool.setMaxThreadCount(1);
    m_pool.setStackSize(64 << 20); // deep folder trees
}

FolderCompare::~FolderCompare()
{
    halt();
    m_pool.waitForDone();
}

void FolderCompare::halt()
{
    if (m_stop)
        *m_stop = true;
    m_stop.reset();
    ++m_generation;
}

void FolderCompare::stop()
{
    halt();
    beginResetModel();
    m_rows.clear();
    endResetModel();
    m_index.clear();
    m_inside.clear();
    m_left.clear();
    m_right.clear();
    m_running = false;
    m_same = 0;
    m_unreadable = 0;
    ++m_revision;
    emit progressed();
    emit changed();
    emit ticksChanged();
}

QString FolderCompare::start(const QString &left, const QString &right, bool contents, bool hidden)
{
    // Refused before the current comparison is given up
    const QString l = QFileInfo(left).canonicalFilePath(), r = QFileInfo(right).canonicalFilePath();
    if (l.isEmpty() || r.isEmpty() || !QFileInfo(l).isDir() || !QFileInfo(r).isDir())
        return QStringLiteral("Both sides have to show a folder");
    if (l == r)
        return QStringLiteral("Open a different folder on one side first");
    auto within = [](const QString &a, const QString &b) {
        return a.startsWith(b == QLatin1String("/") ? b : b + QLatin1Char('/'));
    };
    if (within(l, r) || within(r, l))
        return QStringLiteral("One of these folders is inside the other");
    stop();
    // The paths as the panes have them, links and all: marks are looked up by those.
    m_left = left;
    m_right = right;
    m_contents = contents;
    m_hidden = hidden;
    run();
    emit changed();
    return {};
}

void FolderCompare::refresh()
{
    if (active())
        run();
}

void FolderCompare::run()
{
    halt();
    m_running = true;
    m_phase = QStringLiteral("Comparing…");
    emit progressed();
    auto stop = std::make_shared<std::atomic_bool>(false);
    m_stop = stop;
    const int gen = m_generation;
    const QByteArray left = QFile::encodeName(m_left), right = QFile::encodeName(m_right);
    const bool contents = m_contents, hidden = m_hidden;

    m_pool.start([this, stop, gen, left, right, contents, hidden] {
        QElapsedTimer clock;
        clock.start();
        qint64 seen = 0, same = 0;
        int unreadable = 0;
        QList<Row> rows;
        const auto report = [&](const QString &what) {
            if (clock.elapsed() < 100)
                return;
            clock.restart();
            const QString phase = QStringLiteral("Comparing… %1 files  ·  %2").arg(seen).arg(what);
            QMetaObject::invokeMethod(this, [this, gen, phase] {
                if (gen != m_generation)
                    return;
                m_phase = phase;
                emit progressed();
            }, Qt::QueuedConnection);
        };

        // Bytes and files of a folder that's only on one side
        const std::function<void(const QByteArray &, qint64 &, qint64 &)> measure = [&](const QByteArray &dir, qint64 &bytes, qint64 &files) {
            // Hidden files too: they get copied along with their folder.
            std::map<QByteArray, Entry> in;
            if (*stop || !readDir(dir, true, false, in))
                return;
            for (const auto &[name, e] : in) {
                if (e.type == S_IFDIR) {
                    measure(joined(dir, name), bytes, files);
                } else {
                    bytes += e.type == S_IFREG ? e.size : 0;
                    ++files;
                    ++seen;
                }
            }
            report(QFile::decodeName(dir.mid(dir.lastIndexOf('/') + 1)));
        };
        QByteArray a(1 << 20, Qt::Uninitialized), b(1 << 20, Qt::Uninitialized);
        // -1: can't tell
        const auto equal = [&](const QByteArray &x, const QByteArray &y, const QByteArray &name) -> int {
            QFile f(QFile::decodeName(x)), g(QFile::decodeName(y));
            if (!f.open(QIODevice::ReadOnly | QIODevice::Unbuffered) || !g.open(QIODevice::ReadOnly | QIODevice::Unbuffered))
                return -1;
            const auto fill = [](QFile &file, QByteArray &buf) {
                qint64 got = 0;
                while (got < buf.size()) {
                    const qint64 n = file.read(buf.data() + got, buf.size() - got);
                    if (n < 0)
                        return qint64(-1);
                    if (n == 0)
                        break;
                    got += n;
                }
                return got;
            };
            while (!*stop) {
                const qint64 n = fill(f, a), m = fill(g, b);
                if (n < 0 || m < 0)
                    return -1;
                if (n != m || std::memcmp(a.constData(), b.constData(), size_t(n)) != 0)
                    return 0;
                if (n < a.size())
                    return 1;
                report(QFile::decodeName(name));
            }
            return -1;
        };

        const std::function<void(const QByteArray &)> walk = [&](const QByteArray &rel) {
            const QByteArray ldir = rel.isEmpty() ? left : joined(left, rel), rdir = rel.isEmpty() ? right : joined(right, rel);
            std::map<QByteArray, Entry> l, r;
            // Not being able to look into a folder must not make it look empty: everything on
            // the other side would seem to be missing here.
            if (!readDir(ldir, hidden, rel.isEmpty(), l) || !readDir(rdir, hidden, rel.isEmpty(), r)) {
                ++unreadable;
                return;
            }
            const auto only = [&](const QByteArray &name, const Entry &e, bool onLeft) {
                Row row;
                row.rel = QFile::decodeName(joined(rel, name));
                row.state = onLeft ? OnlyLeft : OnlyRight;
                Side s = sideOf(e);
                if (s.isDir) {
                    row.files = 0;
                    measure(joined(onLeft ? ldir : rdir, name), s.size, row.files);
                } else {
                    ++seen;
                }
                (onLeft ? row.left : row.right) = s;
                rows << row;
            };
            auto x = l.cbegin();
            auto y = r.cbegin();
            while ((x != l.cend() || y != r.cend()) && !*stop) {
                if (y == r.cend() || (x != l.cend() && x->first < y->first)) {
                    only(x->first, x->second, true);
                    ++x;
                    continue;
                }
                if (x == l.cend() || y->first < x->first) {
                    only(y->first, y->second, false);
                    ++y;
                    continue;
                }
                const QByteArray name = x->first, path = joined(rel, name);
                const Entry e = x->second, f = y->second;
                ++x;
                ++y;
                if (e.type == S_IFDIR && f.type == S_IFDIR) {
                    walk(path);
                    continue;
                }
                ++seen;
                report(QFile::decodeName(name));
                bool alike = false, unclear = false;
                const bool sameTime = qAbs(e.mtime - f.mtime) <= kSameTime;
                if (e.type != f.type) {
                    unclear = true;
                } else if (e.type == S_IFLNK) {
                    // As written, not where they lead
                    char lt[PATH_MAX], rt[PATH_MAX];
                    const ssize_t ln = ::readlink(joined(ldir, name).constData(), lt, sizeof lt);
                    const ssize_t rn = ::readlink(joined(rdir, name).constData(), rt, sizeof rt);
                    alike = ln >= 0 && ln == rn && std::memcmp(lt, rt, size_t(ln)) == 0;
                } else if (e.size == f.size) {
                    if (contents) {
                        const int c = equal(joined(ldir, name), joined(rdir, name), name);
                        if (c < 0) {
                            if (!*stop) ++unreadable;
                            unclear = true;
                        }
                        alike = c == 1;
                    } else {
                        alike = sameTime;
                    }
                }
                if (alike) {
                    ++same;
                    continue;
                }
                Row row;
                row.rel = QFile::decodeName(path);
                row.left = sideOf(e);
                row.right = sideOf(f);
                row.state = unclear || sameTime ? Different : e.mtime > f.mtime ? NewerLeft : NewerRight;
                rows << row;
            }
        };
        walk({});
        if (*stop)
            return;
        std::sort(rows.begin(), rows.end(), [](const Row &p, const Row &q) { return p.rel < q.rel; });
        QMetaObject::invokeMethod(this, [this, gen, rows, same, unreadable] {
            if (gen != m_generation)
                return;
            beginResetModel();
            m_rows = rows;
            endResetModel();
            m_index.clear();
            m_inside.clear();
            for (int i = 0; i < m_rows.size(); ++i) {
                m_index.insert(m_rows[i].rel, i);
                for (QString p = parentOf(m_rows[i].rel); !p.isEmpty() && !m_inside.contains(p); p = parentOf(p))
                    m_inside.insert(p);
            }
            m_same = same;
            m_unreadable = unreadable;
            m_running = false;
            ++m_revision;
            tick(QStringLiteral("usual"));
            emit progressed();
            emit changed();
        }, Qt::QueuedConnection);
    });
}

// ---------------------------------------------------------------- looking things up

QString FolderCompare::counterpart(const QString &path) const
{
    if (!active())
        return {};
    const auto swap = [&](const QString &from, const QString &to) -> QString {
        if (path == from)
            return to;
        const QString prefix = from == QLatin1String("/") ? from : from + QLatin1Char('/');
        return path.startsWith(prefix) ? (to == QLatin1String("/") ? to : to + QLatin1Char('/')) + path.mid(prefix.size()) : QString();
    };
    const QString other = swap(m_left, m_right);
    return other.isEmpty() ? swap(m_right, m_left) : other;
}

QString FolderCompare::mark(const QString &path) const
{
    if (m_rows.isEmpty())
        return {};
    const auto relTo = [&](const QString &root) {
        const QString prefix = root == QLatin1String("/") ? root : root + QLatin1Char('/');
        return path.startsWith(prefix) ? path.mid(prefix.size()) : QString();
    };
    QString rel = relTo(m_left);
    const bool onLeft = !rel.isEmpty();
    if (!onLeft)
        rel = relTo(m_right);
    if (rel.isEmpty())
        return {};
    if (m_inside.contains(rel))
        return QStringLiteral("inside");
    for (QString p = rel; !p.isEmpty(); p = parentOf(p)) {
        const auto it = m_index.constFind(p);
        if (it == m_index.constEnd())
            continue;
        switch (m_rows[*it].state) {
        case OnlyLeft:
        case OnlyRight:
            return QStringLiteral("only"); // or in a folder that is
        case NewerLeft:
        case NewerRight:
            return p != rel ? QString() : (m_rows[*it].state == NewerLeft) == onLeft ? QStringLiteral("newer") : QStringLiteral("older");
        case Different:
            return p != rel ? QString() : QStringLiteral("differs");
        }
    }
    return {};
}

QVariantMap FolderCompare::totals() const
{
    int n[5] = {};
    for (const Row &r : m_rows)
        ++n[r.state];
    return {{"onlyLeft", n[OnlyLeft]}, {"onlyRight", n[OnlyRight]}, {"newerLeft", n[NewerLeft]},
            {"newerRight", n[NewerRight]}, {"different", n[Different]}};
}

// ---------------------------------------------------------------- what to do about it

FolderCompare::Action FolderCompare::actionFor(const Row &r) const
{
    const bool toRight = m_direction == QLatin1String("right"), both = m_direction == QLatin1String("both");
    // A folder and a file with the same name: somebody has to look at that.
    if (r.state == Different && r.left.isDir != r.right.isDir)
        return {};
    switch (r.state) {
    case OnlyLeft:
        return both || toRight ? Action{Action::CopyRight, false} : Action{Action::RemoveLeft, true};
    case OnlyRight:
        return both || !toRight ? Action{Action::CopyLeft, false} : Action{Action::RemoveRight, true};
    case NewerLeft:
        return both || toRight ? Action{Action::CopyRight, false} : Action{Action::CopyLeft, true};
    case NewerRight:
        return both || !toRight ? Action{Action::CopyLeft, false} : Action{Action::CopyRight, true};
    case Different:
        return both ? Action{} : Action{toRight ? Action::CopyRight : Action::CopyLeft, true};
    }
    return {};
}

void FolderCompare::setDirection(const QString &d)
{
    if (d == m_direction)
        return;
    m_direction = d;
    tick(QStringLiteral("usual"));
}

void FolderCompare::tick(const QString &which)
{
    for (Row &r : m_rows) {
        const Action a = actionFor(r);
        r.checked = a.kind != Action::None && which != QLatin1String("none") && (which == QLatin1String("all") || !a.risky);
    }
    if (!m_rows.isEmpty())
        emit dataChanged(index(0), index(int(m_rows.size()) - 1), {ActionRole, RiskyRole, CheckedRole});
    emit ticksChanged();
}

void FolderCompare::toggle(int row)
{
    if (row < 0 || row >= m_rows.size() || actionFor(m_rows[row]).kind == Action::None)
        return;
    m_rows[row].checked = !m_rows[row].checked;
    emit dataChanged(index(row), index(row), {CheckedRole});
    emit ticksChanged();
}

QVariantMap FolderCompare::ticked() const
{
    int count = 0, replaced = 0, removed = 0;
    qint64 bytes = 0;
    for (const Row &r : m_rows) {
        if (!r.checked)
            continue;
        ++count;
        const Action::Kind a = actionFor(r).kind;
        if (a == Action::RemoveLeft || a == Action::RemoveRight) {
            ++removed;
            continue;
        }
        bytes += (a == Action::CopyRight ? r.left : r.right).size;
        replaced += r.state != OnlyLeft && r.state != OnlyRight;
    }
    return {{"count", count}, {"bytes", double(bytes)}, {"replaced", replaced}, {"removed", removed}};
}

QVariantMap FolderCompare::plan() const
{
    const auto asItWas = [](const QString &path, const Side &s) {
        struct stat st;
        if (::lstat(QFile::encodeName(path).constData(), &st) != 0)
            return s.size < 0;
        if (s.size < 0)
            return false;
        // A folder's date changes with what's in it, which may well be more to copy.
        return S_ISDIR(st.st_mode) ? s.isDir : !s.isDir && st.st_size == s.size && mtimeOf(st) == s.mtime;
    };
    QVariantList pairs;
    QStringList extras;
    int skipped = 0;
    const QString lroot = m_left == QLatin1String("/") ? QString() : m_left, rroot = m_right == QLatin1String("/") ? QString() : m_right;
    for (const Row &r : m_rows) {
        if (!r.checked)
            continue;
        const QString l = lroot + QLatin1Char('/') + r.rel, right = rroot + QLatin1Char('/') + r.rel;
        if (!asItWas(l, r.left) || !asItWas(right, r.right)) {
            ++skipped;
            continue;
        }
        switch (actionFor(r).kind) {
        case Action::CopyRight: pairs << QVariant(QVariantList{l, right}); break;
        case Action::CopyLeft: pairs << QVariant(QVariantList{right, l}); break;
        case Action::RemoveLeft: extras << l; break;
        case Action::RemoveRight: extras << right; break;
        case Action::None: break;
        }
    }
    return {{"pairs", pairs}, {"extras", extras}, {"skipped", skipped}};
}

// ---------------------------------------------------------------- the model

QVariant FolderCompare::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_rows.size())
        return {};
    const Row &r = m_rows[index.row()];
    static const char *const states[] = {"onlyLeft", "onlyRight", "newerLeft", "newerRight", "different"};
    static const char *const actions[] = {"", "copyRight", "copyLeft", "removeLeft", "removeRight"};
    switch (role) {
    case NameRole: return r.rel.mid(r.rel.lastIndexOf(QLatin1Char('/')) + 1);
    case FolderRole: return parentOf(r.rel);
    case RelRole: return r.rel;
    case StateRole: return QString::fromLatin1(states[r.state]);
    case IsDirRole: return r.left.isDir || r.right.isDir;
    case FilesRole: return double(r.files);
    case LeftSizeRole: return double(r.left.size);
    case LeftTimeRole: return double(r.left.mtime / 1000000);
    case RightSizeRole: return double(r.right.size);
    case RightTimeRole: return double(r.right.mtime / 1000000);
    case ActionRole: return QString::fromLatin1(actions[actionFor(r).kind]);
    case RiskyRole: return actionFor(r).risky;
    case CheckedRole: return r.checked;
    }
    return {};
}

QHash<int, QByteArray> FolderCompare::roleNames() const
{
    return {{NameRole, "name"}, {FolderRole, "folder"}, {RelRole, "rel"}, {StateRole, "diff"}, {IsDirRole, "isDir"},
            {FilesRole, "files"}, {LeftSizeRole, "leftSize"}, {LeftTimeRole, "leftTime"}, {RightSizeRole, "rightSize"},
            {RightTimeRole, "rightTime"}, {ActionRole, "action"}, {RiskyRole, "risky"}, {CheckedRole, "checked"}};
}
