#include "diskscan.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QPointer>
#include <QSet>

#include <algorithm>
#include <dirent.h>
#include <fcntl.h>
#include <functional>
#include <map>
#include <sys/stat.h>
#include <unistd.h>
#include <unordered_map>

namespace {

struct Mount {
    QByteArray point, source, root, type;
};

// /proc/self/mountinfo writes spaces and the like as \040
QByteArray unescape(const QByteArray &s)
{
    QByteArray out;
    for (int i = 0; i < s.size(); ++i) {
        if (s[i] == '\\' && i + 3 < s.size()) {
            bool ok = false;
            const int c = s.mid(i + 1, 3).toInt(&ok, 8);
            if (ok) {
                out += char(c);
                i += 3;
                continue;
            }
        }
        out += s[i];
    }
    return out;
}

bool under(const QByteArray &path, const QByteArray &dir)
{
    return path == dir || dir == "/" || (path.startsWith(dir) && path.size() > dir.size() && path[dir.size()] == '/');
}

// Folders below `top` where something else is mounted, to be left out. Another part of the
// same btrfs drive (/home next to /) belongs to it, unless it shows files already counted.
QSet<QByteArray> foreignMounts(const QByteArray &top)
{
    QList<Mount> all;
    QFile f(QStringLiteral("/proc/self/mountinfo"));
    if (!f.open(QIODevice::ReadOnly))
        return {};
    for (const QByteArray &line : f.readAll().split('\n')) {
        const QList<QByteArray> p = line.split(' ');
        const int dash = p.indexOf("-");
        if (dash < 0 || dash + 2 >= p.size() || p.size() < 5)
            continue;
        all << Mount{unescape(p[4]), p[dash + 2], unescape(p[3]), p[dash + 1]};
    }
    Mount home;
    for (const Mount &m : std::as_const(all))
        if (under(top, m.point) && m.point.size() >= home.point.size())
            home = m;
    QSet<QByteArray> skip;
    QList<QByteArray> roots{home.root};
    std::sort(all.begin(), all.end(), [](const Mount &a, const Mount &b) { return a.point < b.point; });
    for (const Mount &m : std::as_const(all)) {
        if (m.point == top || !under(m.point, top))
            continue;
        const bool same = m.type == "btrfs" && home.type == "btrfs" && m.source == home.source
            && std::none_of(roots.cbegin(), roots.cend(), [&](const QByteArray &r) { return under(m.root, r) || under(r, m.root); });
        if (same)
            roots << m.root;
        else
            skip << m.point;
    }
    return skip;
}

QByteArray joined(const QByteArray &dir, const QByteArray &name)
{
    return dir.endsWith('/') ? dir + name : dir + '/' + name;
}

struct Id {
    quint64 dev, ino;
    bool operator==(const Id &) const = default;
};
struct IdHash {
    size_t operator()(const Id &i) const { return size_t(i.ino * 11400714819323198485ull ^ i.dev); }
};

// Splits a rectangle among sizes (biggest first) into pieces as square as possible:
// "squarified treemaps" by Bruls, Huizing and van Wijk.
struct Rect { double x, y, w, h; };
QList<Rect> squarify(const QList<double> &sizes, Rect r)
{
    QList<Rect> out;
    double total = 0;
    for (double s : sizes)
        total += s;
    if (total <= 0 || r.w <= 0 || r.h <= 0)
        return out;
    const double scale = r.w * r.h / total;
    int i = 0;
    while (i < sizes.size()) {
        const double side = std::min(r.w, r.h);
        double sum = 0, worst = 0;
        int end = i;
        // Adds to the row along the short side for as long as that makes it squarer.
        while (end < sizes.size()) {
            const double s = sum + sizes[end] * scale;
            if (s <= 0) { ++end; continue; }
            const double big = sizes[i] * scale, small = std::max(1e-9, sizes[end] * scale);
            const double now = std::max(side * side * big / (s * s), s * s / (side * side * small));
            if (end > i && now > worst)
                break;
            worst = now;
            sum = s;
            ++end;
        }
        const double thick = side > 0 ? sum / side : 0;
        double at = 0;
        for (int k = i; k < end; ++k) {
            const double len = thick > 0 ? sizes[k] * scale / thick : 0;
            out << (r.w >= r.h ? Rect{r.x, r.y + at, thick, len} : Rect{r.x + at, r.y, len, thick});
            at += len;
        }
        if (r.w >= r.h) { r.x += thick; r.w = std::max(0.0, r.w - thick); }
        else { r.y += thick; r.h = std::max(0.0, r.h - thick); }
        i = end;
    }
    return out;
}

} // namespace

// ============================================================== DiskUsage

struct DiskUsage::Scan {
    std::shared_ptr<std::atomic_bool> stop;
    QSet<QByteArray> skip;
    std::unordered_map<Id, bool, IdHash> links;
    qint64 files = 0, bytes = 0;
    int unreadable = 0;
    QElapsedTimer tick;
    std::function<void(const QByteArray &)> report;

    void walk(const QByteArray &path, UsageNode *node)
    {
        if (*stop)
            return;
        DIR *d = ::opendir(path.constData());
        if (!d) {
            ++unreadable;
            return;
        }
        const int fd = ::dirfd(d);
        while (const dirent *e = ::readdir(d)) {
            if (*stop)
                break;
            const char *n = e->d_name;
            if (n[0] == '.' && (!n[1] || (n[1] == '.' && !n[2])))
                continue;
            struct stat st;
            if (::fstatat(fd, n, &st, AT_SYMLINK_NOFOLLOW) != 0)
                continue;
            if (S_ISDIR(st.st_mode)) {
                if (!skip.isEmpty() && skip.contains(joined(path, n)))
                    continue;
                auto c = std::make_unique<UsageNode>();
                c->name = n;
                c->parent = node;
                c->bytes = qint64(st.st_blocks) * 512;
                bytes += c->bytes;
                node->dirs.push_back(std::move(c));
                continue;
            }
            if (st.st_nlink > 1 && !links.emplace(Id{st.st_dev, st.st_ino}, true).second)
                continue;
            node->bytes += qint64(st.st_blocks) * 512;
            bytes += qint64(st.st_blocks) * 512;
            ++node->files;
            ++files;
        }
        ::closedir(d); // before going deeper, so depth never runs out of open files
        if (tick.elapsed() > 80) {
            tick.restart();
            report(path);
        }
        node->dirs.shrink_to_fit();
        for (auto &c : node->dirs) {
            walk(joined(path, c->name), c.get());
            node->bytes += c->bytes;
            node->files += c->files;
        }
    }
};

DiskUsage::DiskUsage(QObject *parent)
    : QObject(parent)
{
    m_pool.setMaxThreadCount(1);
    // Deep folder trees
    m_pool.setStackSize(64 << 20);
}

DiskUsage::~DiskUsage()
{
    halt();
    m_pool.waitForDone();
}

void DiskUsage::halt()
{
    if (m_stop)
        *m_stop = true;
    m_stop.reset();
    ++m_generation;
}

void DiskUsage::cancel()
{
    halt();
    if (m_running) {
        m_running = false;
        emit progressed();
    }
}

void DiskUsage::clear()
{
    cancel();
    m_root.reset();
    m_lists.clear();
    m_path.clear();
    m_unreadable = 0;
    ++m_revision;
    emit changed();
}

void DiskUsage::start(const QString &path)
{
    clear();
    const QString real = QFileInfo(path).canonicalFilePath();
    if (real.isEmpty() || !QFileInfo(real).isDir()) {
        emit failed(QStringLiteral("That folder can't be opened"));
        return;
    }
    m_path = real;
    m_running = true;
    m_files = m_bytes = 0;
    m_current = real;
    auto stop = std::make_shared<std::atomic_bool>(false);
    m_stop = stop;
    const int gen = m_generation;
    emit changed();
    emit progressed();

    m_pool.start([this, stop, gen, real] {
        // `this` outlives the job: the destructor waits for the pool.
        auto scan = std::make_shared<Scan>();
        scan->stop = stop;
        const QByteArray top = QFile::encodeName(real);
        scan->skip = foreignMounts(top);
        scan->tick.start();
        scan->report = [&](const QByteArray &at) {
            const qint64 f = scan->files, b = scan->bytes;
            const QString cur = QFile::decodeName(at);
            QMetaObject::invokeMethod(this, [this, gen, f, b, cur] {
                if (gen != m_generation)
                    return;
                m_files = f;
                m_bytes = b;
                m_current = cur;
                emit progressed();
            }, Qt::QueuedConnection);
        };
        auto root = std::make_shared<std::unique_ptr<UsageNode>>(std::make_unique<UsageNode>());
        (*root)->name = top;
        scan->walk(top, root->get());
        if (*stop)
            return;
        const int unreadable = scan->unreadable;
        QMetaObject::invokeMethod(this, [this, gen, root, unreadable] {
            if (gen != m_generation)
                return;
            m_root = std::move(*root);
            m_files = m_root->files;
            m_bytes = m_root->bytes;
            m_unreadable = unreadable;
            m_running = false;
            ++m_revision;
            emit progressed();
            emit changed();
        }, Qt::QueuedConnection);
    });
}

UsageNode *DiskUsage::find(const QString &path) const
{
    if (!m_root)
        return nullptr;
    if (path == m_path)
        return m_root.get();
    const QString prefix = m_path == QLatin1String("/") ? m_path : m_path + QLatin1Char('/');
    if (!path.startsWith(prefix))
        return nullptr;
    UsageNode *n = m_root.get();
    for (const QByteArray &part : QFile::encodeName(path.mid(prefix.size())).split('/')) {
        const auto it = std::find_if(n->dirs.begin(), n->dirs.end(), [&](const auto &c) { return c->name == part; });
        if (it == n->dirs.end())
            return nullptr;
        n = it->get();
    }
    return n;
}

double DiskUsage::sizeOf(const QString &path) const
{
    const UsageNode *n = find(path);
    return n ? double(n->bytes) : 0;
}

const QList<DiskUsage::Item> &DiskUsage::list(const QString &path)
{
    const auto have = m_lists.constFind(path);
    if (have != m_lists.constEnd())
        return *have;
    QList<Item> out;
    if (const UsageNode *n = find(path)) {
        const QByteArray dir = QFile::encodeName(path);
        for (const auto &c : n->dirs)
            out << Item{QFile::decodeName(c->name), QFile::decodeName(joined(dir, c->name)), c->bytes, c->files, true};
        if (DIR *d = ::opendir(dir.constData())) {
            QSet<quint64> links;
            while (const dirent *e = ::readdir(d)) {
                struct stat st;
                if (::fstatat(::dirfd(d), e->d_name, &st, AT_SYMLINK_NOFOLLOW) != 0 || S_ISDIR(st.st_mode))
                    continue;
                if (st.st_nlink > 1) {
                    if (links.contains(st.st_ino))
                        continue;
                    links << st.st_ino;
                }
                out << Item{QFile::decodeName(e->d_name), QFile::decodeName(joined(dir, e->d_name)),
                            qint64(st.st_blocks) * 512, 1, false};
            }
            ::closedir(d);
        }
        std::sort(out.begin(), out.end(), [](const Item &a, const Item &b) {
            return a.size != b.size ? a.size > b.size : a.name < b.name;
        });
        constexpr int most = 300;
        if (out.size() > most + 1) {
            Item rest;
            const qsizetype n = out.size() - most;
            for (qsizetype i = most; i < out.size(); ++i) {
                rest.size += out[i].size;
                rest.files += out[i].files;
            }
            rest.name = QStringLiteral("%1 smaller items").arg(n);
            out.resize(most);
            out << rest;
        }
    }
    return *m_lists.insert(path, out);
}

QVariantList DiskUsage::items(const QString &path)
{
    QVariantList out;
    const QList<Item> &all = list(path);
    double total = 0;
    for (const Item &i : all)
        total += double(i.size);
    for (const Item &i : all)
        out << QVariantMap{{"name", i.name}, {"path", i.path}, {"size", double(i.size)}, {"isDir", i.isDir},
                           {"files", double(i.files)}, {"share", total > 0 ? double(i.size) / total : 0}};
    return out;
}

QVariantList DiskUsage::tiles(const QString &path, double w, double h)
{
    QVariantList out;
    constexpr double least = 90; // px², smaller ones can't be seen or hit
    const std::function<void(const QString &, Rect, int)> fill = [&](const QString &dir, Rect area, int depth) {
        const QList<Item> all = list(dir); // a copy: deeper calls add to the cache
        double total = 0;
        for (const Item &i : all)
            total += double(i.size);
        if (total <= 0)
            return;
        QList<double> sizes;
        for (const Item &i : all)
            sizes << double(i.size);
        const QList<Rect> rects = squarify(sizes, area);
        for (int k = 0; k < rects.size() && k < all.size(); ++k) {
            const Item &i = all[k];
            Rect r = rects[k];
            if (r.w * r.h < least)
                continue;
            const double gap = depth == 0 ? 3 : 2;
            r = {r.x + gap / 2, r.y + gap / 2, r.w - gap, r.h - gap};
            if (r.w < 3 || r.h < 3)
                continue;
            const bool holds = i.isDir && depth < 2 && r.w > 54 && r.h > 54;
            out << QVariantMap{{"x", r.x}, {"y", r.y}, {"w", r.w}, {"h", r.h}, {"name", i.name}, {"path", i.path},
                               {"size", double(i.size)}, {"isDir", i.isDir}, {"depth", depth}, {"holds", holds}};
            if (holds)
                fill(i.path, {r.x + 5, r.y + 25, r.w - 10, r.h - 30}, depth + 1);
        }
    };
    fill(path, {0, 0, w, h}, 0);
    return out;
}

void DiskUsage::forgetMissing(const QStringList &paths)
{
    bool any = false;
    for (const QString &p : paths) {
        struct stat st;
        if (::lstat(QFile::encodeName(p).constData(), &st) == 0)
            continue;
        qint64 bytes = 0, files = 0;
        const QString dir = QFileInfo(p).path();
        UsageNode *up = find(dir);
        if (!up)
            continue;
        if (UsageNode *n = find(p)) {
            bytes = n->bytes;
            files = n->files;
            up->dirs.erase(std::find_if(up->dirs.begin(), up->dirs.end(), [n](const auto &c) { return c.get() == n; }));
        } else {
            // A file: its size is only known if the folder has been looked at, which it has
            // been if the file was picked here.
            const QList<Item> known = m_lists.value(dir);
            const auto it = std::find_if(known.cbegin(), known.cend(), [&](const Item &i) { return i.path == p; });
            if (it == known.cend())
                continue;
            bytes = it->size;
            files = 1;
        }
        for (; up; up = up->parent) {
            up->bytes -= bytes;
            up->files -= files;
        }
        any = true;
    }
    if (!any)
        return;
    m_lists.clear();
    m_bytes = m_root->bytes;
    m_files = m_root->files;
    ++m_revision;
    emit progressed();
    emit changed();
}

// ============================================================== DuplicateFinder

namespace {

qint64 mtimeOf(const struct stat &st)
{
    return qint64(st.st_mtim.tv_sec) * 1000000000 + st.st_mtim.tv_nsec;
}

struct Found {
    QByteArray path;
    qint64 size, mtime;
    quint64 dev, ino;
};

constexpr qint64 kEdge = 64 << 10;

// The first and last 64 KiB; for files no longer than both, that's everything.
QByteArray edgeHash(const Found &f)
{
    QFile in(QFile::decodeName(f.path));
    if (!in.open(QIODevice::ReadOnly | QIODevice::Unbuffered))
        return {};
    QByteArray data = in.read(f.size <= 2 * kEdge ? f.size : kEdge);
    if (f.size > 2 * kEdge) {
        if (!in.seek(f.size - kEdge))
            return {};
        data += in.read(kEdge);
    }
    if (data.size() != std::min(f.size, 2 * kEdge))
        return {}; // changed while looking
    return QCryptographicHash::hash(data, QCryptographicHash::Blake2b_256);
}

} // namespace

DuplicateFinder::DuplicateFinder(QObject *parent)
    : QAbstractListModel(parent)
{
    m_pool.setMaxThreadCount(1);
}

DuplicateFinder::~DuplicateFinder()
{
    halt();
    m_pool.waitForDone();
}

void DuplicateFinder::halt()
{
    if (m_stop)
        *m_stop = true;
    m_stop.reset();
    ++m_generation;
}

void DuplicateFinder::cancel()
{
    halt();
    if (m_running) {
        m_running = false;
        emit progressed();
    }
}

void DuplicateFinder::clear()
{
    cancel();
    m_finished = false;
    m_groups.clear();
    m_path.clear();
    rebuild();
    emit progressed();
}

void DuplicateFinder::rebuild()
{
    beginResetModel();
    m_rows.clear();
    for (int g = 0; g < m_groups.size(); ++g) {
        m_rows << std::pair{g, -1};
        for (int f = 0; f < m_groups[g].files.size(); ++f)
            m_rows << std::pair{g, f};
    }
    endResetModel();
    emit changed();
}

void DuplicateFinder::start(const QString &path, double minSize, bool hidden)
{
    clear();
    const QString real = QFileInfo(path).canonicalFilePath();
    if (real.isEmpty())
        return;
    m_path = real;
    m_running = true;
    m_phase = QStringLiteral("Looking for files…");
    m_progress = -1;
    auto stop = std::make_shared<std::atomic_bool>(false);
    m_stop = stop;
    const int gen = m_generation;
    emit changed();
    emit progressed();

    const qint64 least = std::max<qint64>(1, qint64(minSize));
    m_pool.start([this, stop, gen, real, least, hidden] {
        auto report = [this, gen](const QString &phase, double p) {
            QMetaObject::invokeMethod(this, [this, gen, phase, p] {
                if (gen != m_generation)
                    return;
                m_phase = phase;
                m_progress = p;
                emit progressed();
            }, Qt::QueuedConnection);
        };
        QElapsedTimer tick;
        tick.start();

        // 1. Every file, by size
        const QByteArray top = QFile::encodeName(real);
        const QSet<QByteArray> skip = foreignMounts(top);
        std::unordered_map<qint64, std::vector<Found>> bySize;
        std::unordered_map<Id, bool, IdHash> seen;
        std::vector<QByteArray> todo{top};
        qint64 count = 0;
        while (!todo.empty() && !*stop) {
            const QByteArray dir = todo.back();
            todo.pop_back();
            DIR *d = ::opendir(dir.constData());
            if (!d)
                continue;
            while (const dirent *e = ::readdir(d)) {
                const char *n = e->d_name;
                if (n[0] == '.' && (!hidden || !n[1] || (n[1] == '.' && !n[2])))
                    continue;
                struct stat st;
                if (::fstatat(::dirfd(d), n, &st, AT_SYMLINK_NOFOLLOW) != 0)
                    continue;
                const QByteArray p = joined(dir, n);
                if (S_ISDIR(st.st_mode)) {
                    if (!skip.contains(p))
                        todo.push_back(p);
                } else if (S_ISREG(st.st_mode)) {
                    ++count;
                    if (st.st_size < least || (st.st_nlink > 1 && !seen.emplace(Id{st.st_dev, st.st_ino}, true).second))
                        continue;
                    bySize[st.st_size].push_back({p, st.st_size, mtimeOf(st), st.st_dev, st.st_ino});
                }
            }
            ::closedir(d);
            if (tick.elapsed() > 100) {
                tick.restart();
                report(QStringLiteral("Looking for files… %1 so far").arg(count), -1);
            }
        }

        // 2. Same size: compare the beginnings and ends
        qint64 total = 0, done = 0;
        for (const auto &[size, v] : bySize)
            if (v.size() > 1)
                total += qint64(v.size());
        std::vector<std::vector<Found>> alike;
        qint64 left = 0; // bytes still to read in full
        for (auto &[size, v] : bySize) {
            if (v.size() < 2)
                continue;
            std::map<QByteArray, std::vector<Found>> parts;
            for (Found &f : v) {
                if (*stop)
                    return;
                const QByteArray h = edgeHash(f);
                if (!h.isEmpty())
                    parts[h].push_back(std::move(f));
                ++done;
                if (tick.elapsed() > 100) {
                    tick.restart();
                    report(QStringLiteral("Comparing %1 files of the same size…").arg(total), 0.3 * double(done) / double(total));
                }
            }
            for (auto &[h, p] : parts) {
                if (p.size() < 2)
                    continue;
                if (size > 2 * kEdge)
                    left += size * qint64(p.size());
                alike.push_back(std::move(p));
            }
        }
        bySize.clear();

        // 3. Still alike: read all of it
        auto groups = std::make_shared<QList<Group>>();
        const qint64 all = std::max<qint64>(1, left);
        qint64 read = 0;
        QByteArray buf(1 << 20, Qt::Uninitialized);
        for (const std::vector<Found> &v : alike) {
            std::map<QByteArray, std::vector<const Found *>> same;
            for (const Found &f : v) {
                QByteArray h("whole");
                if (f.size > 2 * kEdge) {
                    QCryptographicHash hash(QCryptographicHash::Blake2b_256);
                    QFile in(QFile::decodeName(f.path));
                    qint64 got = 0;
                    if (in.open(QIODevice::ReadOnly | QIODevice::Unbuffered)) {
                        qint64 n;
                        while ((n = in.read(buf.data(), buf.size())) > 0) {
                            if (*stop)
                                return;
                            hash.addData(QByteArrayView(buf.constData(), n));
                            got += n;
                            if (tick.elapsed() > 100) {
                                tick.restart();
                                report(QStringLiteral("Checking %1").arg(QFileInfo(in.fileName()).fileName()),
                                       0.3 + 0.7 * double(read + got) / double(all));
                            }
                        }
                    }
                    read += f.size;
                    if (got != f.size)
                        continue; // changed, or can't be read
                    h = hash.result();
                }
                same[h].push_back(&f);
            }
            for (const auto &[h, p] : same) {
                if (p.size() < 2)
                    continue;
                Group g;
                g.size = p.front()->size;
                for (const Found *f : p)
                    g.files << File{QFile::decodeName(f->path), f->mtime, f->dev, f->ino, false};
                std::sort(g.files.begin(), g.files.end(), [](const File &a, const File &b) { return a.path < b.path; });
                *groups << g;
            }
        }
        // Those that waste the most first
        std::sort(groups->begin(), groups->end(), [](const Group &a, const Group &b) {
            const qint64 x = a.size * (a.files.size() - 1), y = b.size * (b.files.size() - 1);
            return x != y ? x > y : a.files.first().path < b.files.first().path;
        });
        if (*stop)
            return;
        QMetaObject::invokeMethod(this, [this, gen, groups] {
            if (gen != m_generation)
                return;
            m_groups = *groups;
            m_running = false;
            m_finished = true;
            m_progress = 1;
            rebuild();
            emit progressed();
        }, Qt::QueuedConnection);
    });
}

QVariant DuplicateFinder::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_rows.size())
        return {};
    const auto [g, f] = m_rows[index.row()];
    const Group &group = m_groups[g];
    const bool header = f < 0;
    const File &file = group.files[header ? 0 : f];
    switch (role) {
    case HeaderRole: return header;
    case NameRole: return QFileInfo(file.path).fileName();
    case PathRole: return file.path;
    case FolderRole: return QFileInfo(file.path).path();
    case SizeRole: return double(group.size);
    case CopiesRole: return int(group.files.size());
    case ModifiedRole: return double(file.mtime / 1000000);
    case CheckedRole: return !header && file.checked;
    case LastRole: return f == group.files.size() - 1;
    }
    return {};
}

QHash<int, QByteArray> DuplicateFinder::roleNames() const
{
    return {{HeaderRole, "header"}, {NameRole, "name"}, {PathRole, "filePath"}, {FolderRole, "folder"},
            {SizeRole, "size"}, {CopiesRole, "copies"}, {ModifiedRole, "modified"}, {CheckedRole, "checked"},
            {LastRole, "last"}};
}

double DuplicateFinder::wasted() const
{
    double w = 0;
    for (const Group &g : m_groups)
        w += double(g.size) * double(g.files.size() - 1);
    return w;
}

int DuplicateFinder::checkedCount() const
{
    int n = 0;
    for (const Group &g : m_groups)
        for (const File &f : g.files)
            n += f.checked;
    return n;
}

double DuplicateFinder::checkedBytes() const
{
    double b = 0;
    for (const Group &g : m_groups)
        for (const File &f : g.files)
            if (f.checked)
                b += double(g.size);
    return b;
}

bool DuplicateFinder::toggle(int row)
{
    if (row < 0 || row >= m_rows.size() || m_rows[row].second < 0)
        return false;
    Group &g = m_groups[m_rows[row].first];
    File &f = g.files[m_rows[row].second];
    if (!f.checked && std::count_if(g.files.cbegin(), g.files.cend(), [](const File &x) { return !x.checked; }) < 2)
        return false;
    f.checked = !f.checked;
    emit dataChanged(index(row), index(row), {CheckedRole});
    emit changed();
    return true;
}

void DuplicateFinder::keep(const QString &which)
{
    for (Group &g : m_groups) {
        qsizetype stays = 0;
        for (qsizetype i = 1; i < g.files.size(); ++i) {
            const File &a = g.files[i], &b = g.files[stays];
            if (which == QLatin1String("oldest") ? a.mtime < b.mtime
                : which == QLatin1String("newest") ? a.mtime > b.mtime
                                                   : a.path.size() < b.path.size())
                stays = i;
        }
        for (qsizetype i = 0; i < g.files.size(); ++i)
            g.files[i].checked = !which.isEmpty() && i != stays;
    }
    if (!m_rows.isEmpty())
        emit dataChanged(index(0), index(int(m_rows.size()) - 1), {CheckedRole});
    emit changed();
}

QStringList DuplicateFinder::takeChecked()
{
    auto asItWas = [](const File &f, qint64 size) {
        struct stat st;
        return ::lstat(QFile::encodeName(f.path).constData(), &st) == 0 && S_ISREG(st.st_mode) && st.st_size == size
            && mtimeOf(st) == f.mtime && quint64(st.st_dev) == f.dev && quint64(st.st_ino) == f.ino;
    };
    QStringList out;
    for (const Group &g : std::as_const(m_groups)) {
        const bool oneStays = std::any_of(g.files.cbegin(), g.files.cend(), [&](const File &f) {
            return !f.checked && asItWas(f, g.size);
        });
        if (!oneStays)
            continue;
        for (const File &f : g.files)
            if (f.checked && asItWas(f, g.size))
                out << f.path;
    }
    return out;
}

void DuplicateFinder::forgetMissing()
{
    bool any = false;
    for (Group &g : m_groups) {
        any |= g.files.removeIf([](const File &f) {
            struct stat st;
            return ::lstat(QFile::encodeName(f.path).constData(), &st) != 0;
        }) > 0;
    }
    if (!any)
        return;
    m_groups.removeIf([](const Group &g) { return g.files.size() < 2; });
    rebuild();
}
