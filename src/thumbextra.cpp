// Thumbnails Kansio makes itself, for files the usual system thumbnailers don't cover
// (or that most setups have no thumbnailer for):
//   - documents and projects that carry their own preview inside a zip: OpenDocument
//     (odt/ods/odp/odg…), MS Office (docx/xlsx/pptx when saved with one), Krita, OpenRaster,
//     3MF print files, EPUB covers, comic books (cbz/cbr/cb7: first page)
//   - Windows programs and libraries (exe/dll): the program's own icon
//   - .desktop launchers: the app's icon from the icon theme
//   - fonts: a sample card
//   - Blender files: the preview Blender saves in them (plain, gzip or zstd; 5.0's format too)
//   - AppImages: the app's icon (through unsquashfs, without running anything)
//   - Android apps (apk): the launcher icon
//   - e-books: FictionBook (fb2) and Kindle (mobi/azw/azw3) covers
//   - fallbacks when no thumbnailer is installed: video frames through ffmpeg, PDF pages
//     through pdftoppm
#include "thumbextra.h"
#include "fshelper.h"

#include <QBuffer>
#include <QCollator>
#include <QUrl>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QIcon>
#include <QImageReader>
#include <QMutex>
#include <QPainter>
#include <QPainterPath>
#include <QProcess>
#include <QRawFont>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QtEndian>

#include <archive.h>
#include <archive_entry.h>

#include <algorithm>

namespace {

QImage fit(QImage img, int size)
{
    if (!img.isNull() && (img.width() > size || img.height() > size))
        img = img.scaled(size, size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    return img;
}

QImage decode(const QByteArray &data, int size)
{
    QBuffer buf;
    buf.setData(data);
    buf.open(QIODevice::ReadOnly);
    QImageReader r(&buf);
    r.setAutoTransform(true);
    QSize s = r.size();
    if (s.isValid() && (s.width() > size || s.height() > size)) {
        s.scale(size, size, Qt::KeepAspectRatio);
        r.setScaledSize(s);
    }
    return fit(r.read(), size);
}

// ---------------------------------------------------------------- inside archives

constexpr qint64 entryLimit = 64 * 1024 * 1024;

// Reads entries until `want` returns true for one, then returns its bytes.
template <typename Want>
QByteArray readEntry(const QString &path, Want want)
{
    archive *a = archive_read_new();
    archive_read_support_filter_all(a);
    archive_read_support_format_zip(a);
    archive_read_support_format_rar(a);
    archive_read_support_format_rar5(a);
    archive_read_support_format_7zip(a);
    archive_read_support_format_tar(a);
    QByteArray out;
    if (archive_read_open_filename(a, QFile::encodeName(path).constData(), 64 * 1024) == ARCHIVE_OK) {
        archive_entry *e;
        while (archive_read_next_header(a, &e) == ARCHIVE_OK) {
            const QString name = QString::fromUtf8(archive_entry_pathname(e));
            if (archive_entry_filetype(e) != AE_IFREG || !want(name)) {
                archive_read_data_skip(a);
                continue;
            }
            const la_int64_t sz = archive_entry_size(e);
            if (sz <= 0 || sz > entryLimit)
                break;
            out.resize(qsizetype(sz));
            const la_ssize_t got = archive_read_data(a, out.data(), size_t(sz));
            if (got != sz)
                out.clear();
            break;
        }
    }
    archive_read_free(a);
    return out;
}

QStringList listEntries(const QString &path, int limit = 5000)
{
    archive *a = archive_read_new();
    archive_read_support_filter_all(a);
    archive_read_support_format_zip(a);
    archive_read_support_format_rar(a);
    archive_read_support_format_rar5(a);
    archive_read_support_format_7zip(a);
    archive_read_support_format_tar(a);
    QStringList names;
    if (archive_read_open_filename(a, QFile::encodeName(path).constData(), 64 * 1024) == ARCHIVE_OK) {
        archive_entry *e;
        while (archive_read_next_header(a, &e) == ARCHIVE_OK && names.size() < limit) {
            if (archive_entry_filetype(e) == AE_IFREG)
                names << QString::fromUtf8(archive_entry_pathname(e));
            archive_read_data_skip(a);
        }
    }
    archive_read_free(a);
    return names;
}

QByteArray named(const QString &path, const QStringList &names)
{
    // Try each name in order of preference.
    for (const QString &n : names) {
        const QByteArray d = readEntry(path, [&](const QString &x) { return x.compare(n, Qt::CaseInsensitive) == 0; });
        if (!d.isEmpty())
            return d;
    }
    return {};
}

bool isImageName(const QString &n)
{
    static const QRegularExpression rx(QStringLiteral("\\.(jpe?g|png|webp|gif|bmp|avif)$"),
                                       QRegularExpression::CaseInsensitiveOption);
    return rx.match(n).hasMatch();
}

QImage comicCover(const QString &path, int size)
{
    QStringList pages;
    for (const QString &n : listEntries(path))
        if (isImageName(n) && !n.startsWith(QLatin1String("__MACOSX")))
            pages << n;
    if (pages.isEmpty())
        return {};
    std::sort(pages.begin(), pages.end(), [](const QString &a, const QString &b) { return FsHelper::naturalCompare(a, b) < 0; });
    return decode(named(path, { pages.first() }), size);
}

QImage epubCover(const QString &path, int size)
{
    // container.xml -> the .opf -> the cover image's href.
    const QByteArray container = named(path, { QStringLiteral("META-INF/container.xml") });
    const QRegularExpression full(QStringLiteral("full-path=\"([^\"]+)\""));
    const QString opfPath = full.match(QString::fromUtf8(container)).captured(1);
    if (!opfPath.isEmpty()) {
        const QString opf = QString::fromUtf8(named(path, { opfPath }));
        const QString base = opfPath.contains(QLatin1Char('/')) ? opfPath.section(QLatin1Char('/'), 0, -2) + QLatin1Char('/') : QString();
        QString href;
        // EPUB 3: <item properties="cover-image" href="…">
        QRegularExpression item(QStringLiteral("<item\\b[^>]*>"));
        auto attr = [](const QString &tag, const char *name) {
            const QRegularExpression r(QStringLiteral("\\b%1\\s*=\\s*\"([^\"]*)\"").arg(QLatin1String(name)));
            return r.match(tag).captured(1);
        };
        QString coverId;
        const QRegularExpression meta(QStringLiteral("<meta\\b[^>]*name=\"cover\"[^>]*>"));
        if (auto m = meta.match(opf); m.hasMatch())
            coverId = attr(m.captured(0), "content");
        for (auto it = item.globalMatch(opf); it.hasNext();) {
            const QString tag = it.next().captured(0);
            if (attr(tag, "properties").contains(QLatin1String("cover-image"))
                || (!coverId.isEmpty() && attr(tag, "id") == coverId)) {
                href = attr(tag, "href");
                if (isImageName(href))
                    break;
            }
        }
        if (!href.isEmpty()) {
            const QString p = QDir::cleanPath(base + QUrl::fromPercentEncoding(href.toUtf8()));
            const QImage img = decode(named(path, { p }), size);
            if (!img.isNull())
                return img;
        }
    }
    // Older books: any image called cover.
    for (const QString &n : listEntries(path))
        if (isImageName(n) && QFileInfo(n).baseName().contains(QLatin1String("cover"), Qt::CaseInsensitive))
            return decode(named(path, { n }), size);
    return {};
}

// ---------------------------------------------------------------- Windows icons

struct Reader {
    const uchar *d;
    qint64 n;
    bool ok(qint64 off, qint64 len) const { return off >= 0 && len >= 0 && off + len <= n; }
    quint16 u16(qint64 off) const { return ok(off, 2) ? qFromLittleEndian<quint16>(d + off) : 0; }
    quint32 u32(qint64 off) const { return ok(off, 4) ? qFromLittleEndian<quint32>(d + off) : 0; }
};

QImage peIcon(const QString &path, int size)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly) || f.size() < 1024 || f.size() > qint64(2) * 1024 * 1024 * 1024)
        return {};
    const uchar *map = f.map(0, f.size());
    if (!map)
        return {};
    const Reader r{ map, f.size() };
    if (r.u16(0) != 0x5A4D) // "MZ"
        return {};
    const qint64 pe = r.u32(0x3C);
    if (r.u32(pe) != 0x00004550) // "PE\0\0"
        return {};
    const int sections = r.u16(pe + 6);
    const int optSize = r.u16(pe + 20);
    const qint64 opt = pe + 24;
    const quint16 magic = r.u16(opt);
    const qint64 dirs = opt + (magic == 0x20b ? 112 : 96);
    const quint32 resRva = r.u32(dirs + 2 * 8);
    if (!resRva)
        return {};
    const qint64 secTable = opt + optSize;
    auto toOffset = [&](quint32 rva) -> qint64 {
        for (int i = 0; i < sections && i < 96; ++i) {
            const qint64 s = secTable + i * 40;
            const quint32 va = r.u32(s + 12), vsize = std::max(r.u32(s + 8), r.u32(s + 16)), raw = r.u32(s + 20);
            if (rva >= va && rva < va + vsize)
                return qint64(raw) + (rva - va);
        }
        return -1;
    };
    const qint64 root = toOffset(resRva);
    if (root < 0)
        return {};
    // Resource tree: type -> name -> language -> data. Returns the entries of a directory.
    struct Ent { quint32 id; bool named; bool dir; quint32 off; };
    auto entries = [&](qint64 dir) {
        QList<Ent> out;
        const int count = r.u16(dir + 12) + r.u16(dir + 14);
        for (int i = 0; i < count && i < 4096; ++i) {
            const qint64 e = dir + 16 + i * 8;
            if (!r.ok(e, 8))
                break;
            const quint32 name = r.u32(e), off = r.u32(e + 4);
            out.append({ name & 0x7fffffff, bool(name & 0x80000000), bool(off & 0x80000000), off & 0x7fffffff });
        }
        return out;
    };
    // First data blob under a node (descending into the first child each level).
    auto firstData = [&](Ent e) -> QByteArray {
        for (int depth = 0; e.dir && depth < 4; ++depth) {
            const auto kids = entries(root + e.off);
            if (kids.isEmpty())
                return {};
            e = kids.first();
        }
        if (e.dir)
            return {};
        const qint64 de = root + e.off;
        const quint32 rva = r.u32(de), sz = r.u32(de + 4);
        const qint64 off = toOffset(rva);
        if (off < 0 || !r.ok(off, sz) || sz == 0)
            return {};
        return QByteArray(reinterpret_cast<const char *>(map + off), qsizetype(sz));
    };
    QList<Ent> groups, icons;
    for (const Ent &t : entries(root)) {
        if (!t.named && t.id == 14 && t.dir) groups = entries(root + t.off);  // RT_GROUP_ICON
        if (!t.named && t.id == 3 && t.dir) icons = entries(root + t.off);    // RT_ICON
    }
    if (groups.isEmpty() || icons.isEmpty())
        return {};
    const QByteArray grp = firstData(groups.first()); // the app's main icon comes first
    const Reader g{ reinterpret_cast<const uchar *>(grp.constData()), grp.size() };
    const int count = g.u16(4);
    int best = -1, bestScore = -1;
    for (int i = 0; i < count && i < 256; ++i) {
        const qint64 e = 6 + i * 14;
        if (!g.ok(e, 14))
            break;
        const int w = grp.at(e) ? uchar(grp.at(e)) : 256;
        const int bits = g.u16(e + 6);
        const int score = w * 64 + bits;
        if (score > bestScore) { bestScore = score; best = i; }
    }
    if (best < 0)
        return {};
    const qint64 be = 6 + best * 14;
    const quint16 iconId = g.u16(be + 12);
    QByteArray data;
    for (const Ent &e : icons)
        if (!e.named && e.id == iconId) { data = firstData(e); break; }
    if (data.isEmpty())
        return {};
    if (data.startsWith("\x89PNG"))
        return decode(data, size);
    // A bare DIB: wrap it as a one-icon .ico so Qt's ICO reader can decode it.
    QByteArray ico;
    ico.reserve(22 + data.size());
    auto put16 = [&](quint16 v) { char b[2]; qToLittleEndian(v, b); ico.append(b, 2); };
    auto put32 = [&](quint32 v) { char b[4]; qToLittleEndian(v, b); ico.append(b, 4); };
    put16(0); put16(1); put16(1);
    ico.append(grp.mid(be, 8));          // width, height, colours, reserved, planes, bits
    put32(quint32(data.size()));
    put32(22);
    ico.append(data);
    QImage img = QImage::fromData(ico, "ICO");
    return fit(img, size);
}

// ---------------------------------------------------------------- .desktop launchers

QStringList dataDirs()
{
    QStringList dirs{ QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) };
    QString env = qEnvironmentVariable("XDG_DATA_DIRS");
    if (env.isEmpty()) env = QStringLiteral("/usr/local/share:/usr/share");
    dirs << env.split(QLatin1Char(':'), Qt::SkipEmptyParts);
    return dirs;
}

// name -> best file, for the current icon theme, what it inherits, and hicolor.
QString findIcon(const QString &name)
{
    static QMutex mutex;
    static QHash<QString, QString> index;
    static QString indexedTheme;
    QMutexLocker lock(&mutex);
    const QString theme = QIcon::themeName();
    if (indexedTheme != theme || index.isEmpty()) {
        index.clear();
        indexedTheme = theme;
        QStringList themes;
        auto addTheme = [&](const QString &t, auto &self) -> void {
            if (t.isEmpty() || themes.contains(t) || themes.size() > 8) return;
            themes << t;
            for (const QString &d : dataDirs()) {
                QFile f(d + QStringLiteral("/icons/") + t + QStringLiteral("/index.theme"));
                if (!f.open(QIODevice::ReadOnly)) continue;
                for (const QByteArray &line : f.readAll().split('\n'))
                    if (line.startsWith("Inherits="))
                        for (const QByteArray &p : line.mid(9).split(','))
                            self(QString::fromUtf8(p.trimmed()), self);
                break;
            }
        };
        addTheme(theme, addTheme);
        if (!themes.contains(QStringLiteral("hicolor"))) themes << QStringLiteral("hicolor");
        // Rank: earlier theme wins; within one, scalable, then bigger.
        QHash<QString, int> rank;
        for (int ti = 0; ti < themes.size(); ++ti) {
            for (const QString &d : dataDirs()) {
                const QString base = d + QStringLiteral("/icons/") + themes.at(ti);
                if (!QFileInfo(base).isDir()) continue;
                QDirIterator it(base, { QStringLiteral("*.svg"), QStringLiteral("*.png") }, QDir::Files,
                                QDirIterator::Subdirectories | QDirIterator::FollowSymlinks);
                while (it.hasNext()) {
                    const QString file = it.next();
                    const QString rel = file.mid(base.size());
                    if (!rel.contains(QLatin1String("/apps/")) && !rel.contains(QLatin1String("/applications/")))
                        continue;
                    int px = 0;
                    static const QRegularExpression sz(QStringLiteral("/(\\d+)x\\d+"));
                    if (rel.contains(QLatin1String("scalable"))) px = 512;
                    else if (auto m = sz.match(rel); m.hasMatch()) px = m.captured(1).toInt();
                    const int score = (themes.size() - ti) * 10000 + px;
                    const QString key = it.fileInfo().completeBaseName();
                    if (score > rank.value(key, -1)) {
                        rank[key] = score;
                        index[key] = file;
                    }
                }
            }
        }
        for (const QString &d : dataDirs()) {
            QDirIterator it(d + QStringLiteral("/pixmaps"), { QStringLiteral("*.svg"), QStringLiteral("*.png"), QStringLiteral("*.xpm") }, QDir::Files);
            while (it.hasNext()) {
                const QString file = it.next();
                const QString key = it.fileInfo().completeBaseName();
                if (!index.contains(key)) index[key] = file;
            }
        }
    }
    return index.value(name);
}

QImage desktopIcon(const QString &path, int size)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text) || f.size() > 512 * 1024)
        return {};
    QString icon;
    bool inEntry = false;
    for (const QByteArray &raw : f.readAll().split('\n')) {
        const QByteArray line = raw.trimmed();
        if (line.startsWith('[')) inEntry = line == "[Desktop Entry]";
        else if (inEntry && line.startsWith("Icon=")) { icon = QString::fromUtf8(line.mid(5)).trimmed(); break; }
    }
    if (icon.isEmpty())
        return {};
    QString file = icon.startsWith(QLatin1Char('/')) ? icon : findIcon(icon);
    if (file.isEmpty() && icon.contains(QLatin1Char('.')))
        file = findIcon(QFileInfo(icon).completeBaseName());
    if (file.isEmpty())
        return {};
    QImageReader r(file);
    // Vector icons: render at the size wanted, not the file's nominal 16/48 px.
    QSize s = r.size();
    if (!s.isValid()) s = QSize(size, size);
    r.setScaledSize(s.scaled(size, size, Qt::KeepAspectRatio));
    return r.read();
}

// ---------------------------------------------------------------- fonts

QImage fontCard(const QString &path, int size)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly) || f.size() > 64 * 1024 * 1024)
        return {};
    const QRawFont font(f.readAll(), size * 0.42);
    if (!font.isValid())
        return {};
    QImage img(size, size, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF card(size * 0.06, size * 0.06, size * 0.88, size * 0.88);
    QPainterPath bg;
    bg.addRoundedRect(card, size * 0.12, size * 0.12);
    p.fillPath(bg, QColor(0xf4, 0xf4, 0xf8));
    // "Aa" laid out from the font's own glyphs.
    const QList<quint32> glyphs = font.glyphIndexesForString(QStringLiteral("Aa"));
    const QList<QPointF> adv = font.advancesForGlyphIndexes(glyphs);
    QPainterPath text;
    qreal x = 0;
    for (int i = 0; i < glyphs.size(); ++i) {
        text.addPath(font.pathForGlyph(glyphs[i]).translated(x, 0));
        x += adv.value(i).x();
    }
    const QRectF tb = text.boundingRect();
    if (tb.isEmpty())
        return {};
    p.translate(card.center() - tb.center());
    p.fillPath(text, QColor(0x1a, 0x1b, 0x26));
    p.end();
    return img;
}

// ---------------------------------------------------------------- Blender

// Reads a .blend whether it's plain or compressed (gzip, or zstd since Blender 3.0):
// plain files seek past blocks, compressed ones are unpacked as a stream through
// libarchive's "raw" format, stopping as soon as the preview turns up (it comes early).
class BlendStream
{
public:
    explicit BlendStream(const QString &path) : m_file(path)
    {
        if (!m_file.open(QIODevice::ReadOnly))
            return;
        const QByteArray magic = m_file.peek(4);
        const bool zstd = magic == QByteArray::fromHex("28b52ffd");
        const bool gzip = magic.startsWith(QByteArray::fromHex("1f8b"));
        if (!zstd && !gzip) {
            m_ok = true;
            return;
        }
        m_file.close();
        m_a = archive_read_new();
        archive_read_support_filter_all(m_a);
        archive_read_support_format_raw(m_a);
        archive_entry *e;
        m_ok = archive_read_open_filename(m_a, QFile::encodeName(path).constData(), 1 << 16) == ARCHIVE_OK
            && archive_read_next_header(m_a, &e) == ARCHIVE_OK;
    }
    ~BlendStream() { if (m_a) archive_read_free(m_a); }
    bool ok() const { return m_ok; }

    QByteArray read(qint64 n)
    {
        if (!m_a)
            return m_file.read(n);
        QByteArray out(qsizetype(n), Qt::Uninitialized);
        qint64 got = 0;
        while (got < n) {
            const la_ssize_t r = archive_read_data(m_a, out.data() + got, size_t(n - got));
            if (r <= 0)
                break;
            got += r;
        }
        out.truncate(qsizetype(got));
        return out;
    }
    bool skip(qint64 n)
    {
        if (!m_a)
            return m_file.seek(m_file.pos() + n);
        // Compressed: no seeking, so read through (in pieces, never all of it at once).
        static constexpr qint64 piece = 1 << 20;
        while (n > 0) {
            const qint64 want = std::min(n, piece);
            if (read(want).size() != want)
                return false;
            n -= want;
        }
        return true;
    }

private:
    QFile m_file;
    archive *m_a = nullptr;
    bool m_ok = false;
};

QImage blendPreview(const QString &path, int size)
{
    BlendStream f(path);
    if (!f.ok())
        return {};
    // Header: "BLENDER" then either the classic 12-byte form ("BLENDER-v405": pointer size
    // '_' 4 / '-' 8, endianness 'v' little / 'V' big, version) or, since Blender 5.0, the
    // longer one that starts with its own length ("BLENDER17-01v0500"), with larger block
    // headers.
    QByteArray head = f.read(12);
    if (head.size() < 12 || !head.startsWith("BLENDER"))
        return {};
    bool ptr64, little, large = false;
    if (head.at(7) >= '0' && head.at(7) <= '9') {
        const int len = head.mid(7, 2).toInt();
        if (len < 17 || len > 64)
            return {};
        head += f.read(len - 12);
        if (head.size() < len || head.at(9) != '-')
            return {};
        // "-01": 8-byte pointers and 64-bit lengths
        large = head.mid(10, 2) == "01";
        if (!large)
            return {};
        ptr64 = true;
        little = head.at(12) == 'v';
    } else {
        ptr64 = head.at(7) == '-';
        little = head.at(8) == 'v';
    }
    if (!little)
        return {};
    // Block header: code (4), then the data length at 4 (classic) or, in the large form,
    // code (4), SDNA index (4), old pointer (8), length (8, signed), count (8).
    const int bhead = large ? 32 : (ptr64 ? 24 : 20);
    for (int n = 0; n < 4096; ++n) {
        const QByteArray bh = f.read(bhead);
        if (bh.size() < bhead)
            break;
        const qint64 len = large ? qFromLittleEndian<qint64>(bh.constData() + 16)
                                 : qint64(qFromLittleEndian<quint32>(bh.constData() + 4));
        if (len < 0)
            break;
        if (bh.startsWith("TEST")) {
            if (len < 8 || len > 64 * 1024 * 1024)
                return {};
            const QByteArray d = f.read(len);
            if (d.size() < 8) return {};
            const int w = qFromLittleEndian<qint32>(d.constData()), h = qFromLittleEndian<qint32>(d.constData() + 4);
            if (w <= 0 || h <= 0 || w > 4096 || h > 4096 || d.size() < 8 + qsizetype(w) * h * 4) return {};
            QImage img(reinterpret_cast<const uchar *>(d.constData() + 8), w, h, w * 4, QImage::Format_RGBA8888);
            // Stored bottom-up. (Qt 6.9 renamed mirrored() to flipped().)
#if QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
            return fit(img.flipped(Qt::Vertical), size);
#else
            return fit(img.mirrored(), size);
#endif
        }
        // The preview comes before the scene data; past these it isn't there.
        if (bh.startsWith("DATA") || bh.startsWith("DNA1") || bh.startsWith("ENDB"))
            break;
        if (!f.skip(len))
            break;
    }
    return {};
}

// ---------------------------------------------------------------- AppImage

// Where the squashfs image starts: right after the ELF runtime, whose end is the end of
// its section header table.
qint64 appImageOffset(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return -1;
    const QByteArray h = f.read(64);
    if (h.size() < 64 || !h.startsWith("\x7f" "ELF"))
        return -1;
    const bool is64 = h.at(4) == 2;
    if (h.at(5) != 1) // little-endian only
        return -1;
    qint64 off;
    if (is64)
        off = qint64(qFromLittleEndian<quint64>(h.constData() + 0x28))
            + qint64(qFromLittleEndian<quint16>(h.constData() + 0x3A)) * qFromLittleEndian<quint16>(h.constData() + 0x3C);
    else
        off = qint64(qFromLittleEndian<quint32>(h.constData() + 0x20))
            + qint64(qFromLittleEndian<quint16>(h.constData() + 0x2E)) * qFromLittleEndian<quint16>(h.constData() + 0x30);
    if (off <= 0 || off >= f.size() || !f.seek(off) || f.read(4) != "hsqs")
        return -1;
    return off;
}

QByteArray runForBytes(const QString &program, const QStringList &args, int timeoutMs = 15000)
{
    QProcess p;
    p.setStandardErrorFile(QProcess::nullDevice());
    p.start(program, args);
    if (!p.waitForFinished(timeoutMs)) {
        p.kill();
        p.waitForFinished(1000);
        return {};
    }
    return p.exitCode() == 0 ? p.readAllStandardOutput() : QByteArray();
}

// The app's icon, read with unsquashfs (squashfs-tools) without running the AppImage:
// its .DirIcon, or failing that an image at the top of it.
QImage appImageIcon(const QString &path, int size)
{
    static const QString tool = QStandardPaths::findExecutable(QStringLiteral("unsquashfs"));
    if (tool.isEmpty())
        return {};
    const qint64 off = appImageOffset(path);
    if (off < 0)
        return {};
    const QStringList base{ QStringLiteral("-o"), QString::number(off) };
    auto cat = [&](const QString &name) {
        return runForBytes(tool, base + QStringList{ QStringLiteral("-cat"), path, name });
    };
    QImage img = decode(cat(QStringLiteral(".DirIcon")), size);
    if (!img.isNull())
        return img;
    // List the top level and take the first image there.
    const QString listing = QString::fromUtf8(runForBytes(tool, base + QStringList{ QStringLiteral("-l"), QStringLiteral("-max-depth"), QStringLiteral("1"), path }));
    for (QString line : listing.split(QLatin1Char('\n'))) {
        line = line.trimmed();
        if (line.startsWith(QLatin1String("squashfs-root/")))
            line = line.mid(14);
        if (line.contains(QLatin1Char('/')))
            continue;
        if (line.endsWith(QLatin1String(".png"), Qt::CaseInsensitive) || line.endsWith(QLatin1String(".svg"), Qt::CaseInsensitive)) {
            img = decode(cat(line), size);
            if (!img.isNull())
                return img;
        }
    }
    return {};
}

// ---------------------------------------------------------------- Android apps

// The launcher icon at the highest density there is. (Apps with only an adaptive XML
// icon, or with their resource names shortened, have no PNG to show.)
QImage apkIcon(const QString &path, int size)
{
    static const QRegularExpression rx(QStringLiteral("^res/(mipmap|drawable)-([a-z]+dpi)[^/]*/(ic_launcher|ic_launcher_round|icon|app_icon)\\.(png|webp)$"));
    static const QStringList density{ QStringLiteral("xxxhdpi"), QStringLiteral("xxhdpi"), QStringLiteral("xhdpi"),
                                      QStringLiteral("hdpi"), QStringLiteral("mdpi"), QStringLiteral("ldpi") };
    QString best;
    int bestScore = -1;
    for (const QString &n : listEntries(path, 20000)) {
        const auto m = rx.match(n);
        if (!m.hasMatch())
            continue;
        const int d = density.indexOf(m.captured(2));
        const int score = (d < 0 ? 0 : (density.size() - d) * 10) + (m.captured(3) == QLatin1String("ic_launcher") ? 2 : 1);
        if (score > bestScore) {
            bestScore = score;
            best = n;
        }
    }
    if (best.isEmpty())
        return {};
    return decode(readEntry(path, [&](const QString &x) { return x == best; }), size);
}

// ---------------------------------------------------------------- e-books

// FictionBook: the cover is a base64 <binary> the <coverpage> points at.
QImage fb2Cover(const QString &path, int size)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly) || f.size() > 64 * 1024 * 1024)
        return {};
    const QByteArray d = f.readAll();
    const int cp = d.indexOf("<coverpage");
    if (cp < 0)
        return {};
    static const QRegularExpression href(QStringLiteral("href\\s*=\\s*\"#([^\"]+)\""));
    const auto m = href.match(QString::fromUtf8(d.mid(cp, 1024)));
    if (!m.hasMatch())
        return {};
    const QByteArray id = m.captured(1).toUtf8();
    for (int at = d.indexOf("<binary"); at >= 0; at = d.indexOf("<binary", at + 7)) {
        const int close = d.indexOf('>', at);
        if (close < 0)
            break;
        const QByteArray tag = d.mid(at, close - at);
        if (!tag.contains("id=\"" + id + "\"") && !tag.contains("id='" + id + "'"))
            continue;
        const int end = d.indexOf("</binary>", close);
        if (end < 0)
            break;
        return decode(QByteArray::fromBase64(d.mid(close + 1, end - close - 1).simplified().replace(' ', "")), size);
    }
    return {};
}

// Kindle (mobi / azw / azw3): a Palm database whose first record holds the MOBI header;
// its EXTH metadata says which image record is the cover.
QImage mobiCover(const QString &path, int size)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    const QByteArray pdb = f.read(78);
    if (pdb.size() < 78 || (pdb.mid(60, 8) != "BOOKMOBI" && pdb.mid(60, 8) != "TEXtREAd"))
        return {};
    const int count = qFromBigEndian<quint16>(pdb.constData() + 76);
    if (count < 2 || count > 65000)
        return {};
    const QByteArray table = f.read(qint64(count) * 8);
    if (table.size() < count * 8)
        return {};
    auto recStart = [&](int i) { return qint64(qFromBigEndian<quint32>(table.constData() + i * 8)); };
    auto record = [&](int i) -> QByteArray {
        if (i < 0 || i >= count)
            return {};
        const qint64 a = recStart(i), b = i + 1 < count ? recStart(i + 1) : f.size();
        if (b <= a || b - a > 32 * 1024 * 1024 || !f.seek(a))
            return {};
        return f.read(b - a);
    };
    const QByteArray r0 = record(0);
    if (r0.size() < 0x84 || r0.mid(16, 4) != "MOBI")
        return {};
    const quint32 mobiLen = qFromBigEndian<quint32>(r0.constData() + 20);
    const quint32 firstImage = qFromBigEndian<quint32>(r0.constData() + 16 + 0x5C);
    const bool hasExth = qFromBigEndian<quint32>(r0.constData() + 16 + 0x70) & 0x40;
    const qint64 exth = 16 + qint64(mobiLen);
    if (!hasExth || exth + 12 > r0.size() || r0.mid(exth, 4) != "EXTH")
        return {};
    const quint32 n = qFromBigEndian<quint32>(r0.constData() + exth + 8);
    qint64 at = exth + 12;
    qint64 cover = -1, thumb = -1;
    for (quint32 i = 0; i < n && at + 8 <= r0.size(); ++i) {
        const quint32 type = qFromBigEndian<quint32>(r0.constData() + at);
        const quint32 len = qFromBigEndian<quint32>(r0.constData() + at + 4);
        if (len < 8 || at + len > r0.size())
            break;
        if ((type == 201 || type == 202) && len >= 12) {
            const quint32 v = qFromBigEndian<quint32>(r0.constData() + at + 8);
            if (v != 0xFFFFFFFF)
                (type == 201 ? cover : thumb) = v;
        }
        at += len;
    }
    for (qint64 off : { cover, thumb }) {
        if (off < 0)
            continue;
        const QImage img = decode(record(int(firstImage + off)), size);
        if (!img.isNull())
            return img;
    }
    return {};
}

// ---------------------------------------------------------------- external tools

QImage runForImage(const QString &program, const QStringList &args)
{
    if (QStandardPaths::findExecutable(program).isEmpty())
        return {};
    QProcess p;
    p.setStandardErrorFile(QProcess::nullDevice());
    p.start(program, args);
    if (!p.waitForFinished(15000)) {
        p.kill();
        p.waitForFinished(1000);
        return {};
    }
    return QImage::fromData(p.readAllStandardOutput());
}

} // namespace

namespace ThumbExtra {

QImage make(const QString &path, const QMimeType &mime, int size)
{
    const QString suffix = QFileInfo(path).suffix().toLower();
    const QString m = mime.name();
    auto is = [&](std::initializer_list<const char *> list) {
        for (const char *s : list) if (suffix == QLatin1String(s)) return true;
        return false;
    };

    // OpenDocument and OpenRaster keep a PNG preview at a fixed place.
    if (m.startsWith(QLatin1String("application/vnd.oasis.opendocument")) || is({ "odt", "ods", "odp", "odg", "odf", "odc", "odi",
            "odm", "ott", "ots", "otp", "otg", "fodt", "ora" }))
        return decode(named(path, { QStringLiteral("Thumbnails/thumbnail.png") }), size);
    if (is({ "docx", "xlsx", "pptx", "docm", "xlsm", "pptm", "dotx", "xltx", "potx", "vsdx" }))
        return decode(named(path, { QStringLiteral("docProps/thumbnail.jpeg"), QStringLiteral("docProps/thumbnail.png") }), size);
    if (is({ "kra", "krz" }))
        return decode(named(path, { QStringLiteral("mergedimage.png"), QStringLiteral("preview.png") }), size);
    if (is({ "3mf" }))
        return decode(named(path, { QStringLiteral("Metadata/thumbnail.png"), QStringLiteral("Metadata/plate_1.png"),
                                    QStringLiteral("Metadata/thumbnail.jpg") }), size);
    if (is({ "epub" }))
        return epubCover(path, size);
    if (is({ "cbz", "cbr", "cb7", "cbt" }))
        return comicCover(path, size);
    if (is({ "exe", "dll", "scr", "cpl", "ocx", "sys", "efi" }) || m == QLatin1String("application/x-ms-dos-executable")
        || m == QLatin1String("application/x-msdownload") || m == QLatin1String("application/vnd.microsoft.portable-executable"))
        return peIcon(path, size);
    if (is({ "desktop" }) || m == QLatin1String("application/x-desktop"))
        return desktopIcon(path, size);
    if (is({ "ttf", "otf", "ttc", "otc", "woff" }) || m.startsWith(QLatin1String("font/"))
        || m == QLatin1String("application/x-font-ttf") || m == QLatin1String("application/x-font-otf"))
        return fontCard(path, size);
    if (is({ "blend" }))
        return blendPreview(path, size);
    if (is({ "appimage" }) || m == QLatin1String("application/vnd.appimage") || m == QLatin1String("application/x-iso9660-appimage"))
        return appImageIcon(path, size);
    if (is({ "apk", "xapk" }) || m == QLatin1String("application/vnd.android.package-archive"))
        return apkIcon(path, size);
    if (is({ "fb2" }) || m == QLatin1String("application/x-fictionbook+xml"))
        return fb2Cover(path, size);
    if (is({ "mobi", "azw", "azw3", "prc" }) || m == QLatin1String("application/x-mobipocket-ebook"))
        return mobiCover(path, size);
    return {};
}

QImage fallback(const QString &path, const QMimeType &mime, int size)
{
    const QString m = mime.name();
    if (m.startsWith(QLatin1String("video/"))) {
        // A frame a little way in (the first is often black).
        for (const char *at : { "00:00:05", "00:00:00" }) {
            QImage img = runForImage(QStringLiteral("ffmpeg"), {
                QStringLiteral("-v"), QStringLiteral("quiet"), QStringLiteral("-ss"), QLatin1String(at),
                QStringLiteral("-i"), path, QStringLiteral("-frames:v"), QStringLiteral("1"),
                QStringLiteral("-vf"), QStringLiteral("scale=%1:%1:force_original_aspect_ratio=decrease").arg(size),
                QStringLiteral("-f"), QStringLiteral("image2pipe"), QStringLiteral("-vcodec"), QStringLiteral("png"), QStringLiteral("-") });
            if (!img.isNull())
                return img;
        }
    }
    if (m == QLatin1String("application/pdf") || mime.inherits(QStringLiteral("application/pdf")))
        return runForImage(QStringLiteral("pdftoppm"), { QStringLiteral("-png"), QStringLiteral("-singlefile"),
                                                         QStringLiteral("-f"), QStringLiteral("1"),
                                                         QStringLiteral("-scale-to"), QString::number(size), path });
    return {};
}

} // namespace ThumbExtra
