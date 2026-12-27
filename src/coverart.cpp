#include "coverart.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <algorithm>

namespace {

constexpr qint64 kMaxTag = 32 * 1024 * 1024; // never read more than this for one tag

quint32 be32(const char *p)
{
    const auto *u = reinterpret_cast<const unsigned char *>(p);
    return (quint32(u[0]) << 24) | (quint32(u[1]) << 16) | (quint32(u[2]) << 8) | quint32(u[3]);
}
quint32 le32(const char *p)
{
    const auto *u = reinterpret_cast<const unsigned char *>(p);
    return quint32(u[0]) | (quint32(u[1]) << 8) | (quint32(u[2]) << 16) | (quint32(u[3]) << 24);
}
quint32 syncsafe(const char *p)
{
    const auto *u = reinterpret_cast<const unsigned char *>(p);
    return (quint32(u[0] & 0x7f) << 21) | (quint32(u[1] & 0x7f) << 14) | (quint32(u[2] & 0x7f) << 7)
         | quint32(u[3] & 0x7f);
}

QByteArray unsync(const QByteArray &in)
{
    QByteArray out;
    out.reserve(in.size());
    for (int i = 0; i < in.size(); ++i) {
        out.append(in.at(i));
        if (uchar(in.at(i)) == 0xFF && i + 1 < in.size() && in.at(i + 1) == 0)
            ++i;
    }
    return out;
}

// ------------------------------------------------------------ ID3v2

// `tag` starts with "ID3". Returns the front cover if present, else the first picture.
QByteArray fromId3(QByteArray tag)
{
    if (tag.size() < 10 || !tag.startsWith("ID3"))
        return {};
    const int ver = uchar(tag.at(3));
    const uchar flags = uchar(tag.at(5));
    const quint32 size = syncsafe(tag.constData() + 6);
    tag = tag.mid(10, int(std::min<qint64>(size, tag.size() - 10)));
    if ((flags & 0x80) && ver < 4)
        tag = unsync(tag);
    int pos = 0;
    if ((flags & 0x40) && ver >= 3 && tag.size() >= 4) // extended header
        pos = ver == 4 ? int(syncsafe(tag.constData())) : int(be32(tag.constData())) + 4;

    QByteArray first;
    const int hdr = ver == 2 ? 6 : 10;
    while (pos + hdr <= tag.size()) {
        const QByteArray id = tag.mid(pos, ver == 2 ? 3 : 4);
        if (id.isEmpty() || id.at(0) == 0)
            break; // padding
        quint32 fsize;
        if (ver == 2) {
            const auto *u = reinterpret_cast<const unsigned char *>(tag.constData() + pos + 3);
            fsize = (quint32(u[0]) << 16) | (quint32(u[1]) << 8) | quint32(u[2]);
        } else {
            fsize = ver == 4 ? syncsafe(tag.constData() + pos + 4) : be32(tag.constData() + pos + 4);
        }
        const int dataStart = pos + hdr;
        if (fsize == 0 || dataStart + qint64(fsize) > tag.size())
            break;
        QByteArray f = tag.mid(dataStart, int(fsize));
        if (ver == 4 && hdr == 10 && (uchar(tag.at(pos + 9)) & 0x02))
            f = unsync(f); // per-frame unsynchronisation (v2.4)
        pos = dataStart + int(fsize);

        if (id != "APIC" && id != "PIC")
            continue;
        // APIC: enc, mime\0, type, desc\0, data      PIC: enc, fmt[3], type, desc\0, data
        if (f.size() < 4)
            continue;
        const char enc = f.at(0);
        int p = 1;
        if (id == "APIC") {
            const int z = f.indexOf('\0', p);
            if (z < 0)
                continue;
            p = z + 1;
        } else {
            p = 4;
        }
        if (p >= f.size())
            continue;
        const uchar picType = uchar(f.at(p++));
        // Description terminator: one 0 byte, or two for UTF-16 (aligned).
        if (enc == 1 || enc == 2) {
            while (p + 1 < f.size() && !(f.at(p) == 0 && f.at(p + 1) == 0))
                p += 2;
            p += 2;
        } else {
            const int z = f.indexOf('\0', p);
            if (z < 0)
                continue;
            p = z + 1;
        }
        if (p >= f.size())
            continue;
        const QByteArray img = f.mid(p);
        if (picType == 3)
            return img; // front cover
        if (first.isEmpty())
            first = img;
    }
    return first;
}

// ------------------------------------------------------------ FLAC picture block

QByteArray fromFlacPicture(const QByteArray &b)
{
    if (b.size() < 32)
        return {};
    int p = 4; // picture type
    const quint32 mimeLen = be32(b.constData() + p);
    p += 4 + int(mimeLen);
    if (p + 4 > b.size())
        return {};
    const quint32 descLen = be32(b.constData() + p);
    p += 4 + int(descLen) + 16; // + width, height, depth, colours
    if (p + 4 > b.size())
        return {};
    const quint32 len = be32(b.constData() + p);
    p += 4;
    if (p + qint64(len) > b.size())
        return {};
    return b.mid(p, int(len));
}

QByteArray fromFlac(QFile &f)
{
    f.seek(0);
    QByteArray head = f.read(4);
    if (head.startsWith("ID3")) { // some FLACs carry an ID3 tag first; skip it
        f.seek(6);
        const QByteArray s = f.read(4);
        if (s.size() < 4)
            return {};
        f.seek(10 + syncsafe(s.constData()));
        head = f.read(4);
    }
    if (head != "fLaC")
        return {};
    QByteArray first;
    for (int guard = 0; guard < 128; ++guard) {
        const QByteArray h = f.read(4);
        if (h.size() < 4)
            break;
        const bool last = uchar(h.at(0)) & 0x80;
        const int type = uchar(h.at(0)) & 0x7f;
        const quint32 len = (quint32(uchar(h.at(1))) << 16) | (quint32(uchar(h.at(2))) << 8) | uchar(h.at(3));
        if (type == 6 && len < kMaxTag) {
            const QByteArray block = f.read(len);
            const QByteArray img = fromFlacPicture(block);
            if (block.size() >= 4 && be32(block.constData()) == 3 && !img.isEmpty())
                return img;
            if (first.isEmpty())
                first = img;
        } else {
            f.seek(f.pos() + len);
        }
        if (last)
            break;
    }
    return first;
}

// ------------------------------------------------------------ Ogg (Vorbis, Opus)

// Reassembles the second logical packet (the comment header) of the first stream.
QByteArray oggCommentPacket(QFile &f)
{
    f.seek(0);
    QByteArray packet;
    int packetIndex = 0;
    quint32 serial = 0;
    bool haveSerial = false;
    qint64 total = 0;
    while (total < kMaxTag) {
        const QByteArray h = f.read(27);
        if (h.size() < 27 || !h.startsWith("OggS"))
            break;
        const quint32 s = le32(h.constData() + 14);
        const int nseg = uchar(h.at(26));
        const QByteArray lacing = f.read(nseg);
        if (lacing.size() < nseg)
            break;
        if (!haveSerial) {
            serial = s;
            haveSerial = true;
        }
        for (int i = 0; i < nseg; ++i) {
            const int len = uchar(lacing.at(i));
            const QByteArray seg = f.read(len);
            total += len;
            if (s != serial)
                continue;
            if (packetIndex == 1)
                packet += seg;
            if (len < 255) { // packet ends here
                if (packetIndex == 1)
                    return packet;
                ++packetIndex;
            }
        }
    }
    return {};
}

QByteArray fromVorbisComments(const QByteArray &pkt)
{
    int p;
    if (pkt.startsWith("OpusTags"))
        p = 8;
    else if (pkt.size() > 7 && pkt.at(0) == 3 && pkt.mid(1, 6) == "vorbis")
        p = 7;
    else
        return {};
    if (p + 4 > pkt.size())
        return {};
    p += 4 + int(le32(pkt.constData() + p)); // vendor
    if (p + 4 > pkt.size())
        return {};
    const quint32 count = le32(pkt.constData() + p);
    p += 4;
    QByteArray first;
    for (quint32 i = 0; i < count && p + 4 <= pkt.size(); ++i) {
        const quint32 len = le32(pkt.constData() + p);
        p += 4;
        if (p + qint64(len) > pkt.size())
            break;
        const QByteArray c = pkt.mid(p, int(len));
        p += int(len);
        const int eq = c.indexOf('=');
        if (eq < 0)
            continue;
        const QByteArray key = c.left(eq).toUpper();
        if (key == "METADATA_BLOCK_PICTURE") {
            const QByteArray block = QByteArray::fromBase64(c.mid(eq + 1));
            const QByteArray img = fromFlacPicture(block);
            if (block.size() >= 4 && be32(block.constData()) == 3 && !img.isEmpty())
                return img;
            if (first.isEmpty())
                first = img;
        } else if (key == "COVERART" && first.isEmpty()) {
            first = QByteArray::fromBase64(c.mid(eq + 1));
        }
    }
    return first;
}

// ------------------------------------------------------------ MP4 / M4A

// Finds child atom `name` inside [start, end). Returns its payload range.
bool findAtom(QFile &f, qint64 start, qint64 end, const char *name, qint64 *pStart, qint64 *pEnd)
{
    qint64 pos = start;
    while (pos + 8 <= end) {
        f.seek(pos);
        const QByteArray h = f.read(8);
        if (h.size() < 8)
            return false;
        qint64 size = be32(h.constData());
        int hdr = 8;
        if (size == 1) {
            const QByteArray ext = f.read(8);
            if (ext.size() < 8)
                return false;
            size = (qint64(be32(ext.constData())) << 32) | be32(ext.constData() + 4);
            hdr = 16;
        } else if (size == 0) {
            size = end - pos;
        }
        if (size < hdr)
            return false;
        if (h.mid(4, 4) == name) {
            *pStart = pos + hdr;
            *pEnd = std::min(end, pos + size);
            return true;
        }
        pos += size;
    }
    return false;
}

QByteArray fromMp4(QFile &f)
{
    qint64 s = 0, e = f.size();
    if (!findAtom(f, s, e, "moov", &s, &e)) return {};
    if (!findAtom(f, s, e, "udta", &s, &e)) return {};
    if (!findAtom(f, s, e, "meta", &s, &e)) return {};
    s += 4; // meta is a full box: version + flags
    if (!findAtom(f, s, e, "ilst", &s, &e)) return {};
    if (!findAtom(f, s, e, "covr", &s, &e)) return {};
    if (!findAtom(f, s, e, "data", &s, &e)) return {};
    s += 8; // type + locale
    if (e - s <= 0 || e - s > kMaxTag)
        return {};
    f.seek(s);
    return f.read(e - s);
}

// ------------------------------------------------------------ RIFF / AIFF (ID3 chunk)

QByteArray fromChunks(QFile &f, bool riff)
{
    f.seek(12);
    for (int guard = 0; guard < 4096; ++guard) {
        const QByteArray h = f.read(8);
        if (h.size() < 8)
            break;
        const quint32 len = riff ? le32(h.constData() + 4) : be32(h.constData() + 4);
        const QByteArray id = h.left(4);
        if ((id == "id3 " || id == "ID3 " || id == "ID32") && len < kMaxTag)
            return fromId3(f.read(len));
        f.seek(f.pos() + len + (len & 1)); // chunks are padded to even sizes
    }
    return {};
}

// ------------------------------------------------------------ folder art

QByteArray fromFolder(const QString &path)
{
    const QDir dir = QFileInfo(path).absoluteDir();
    static const char *names[] = {"cover", "folder", "front", "album", "albumart", "albumartsmall", "art"};
    const QStringList files = dir.entryList({QStringLiteral("*.jpg"), QStringLiteral("*.jpeg"),
                                             QStringLiteral("*.png"), QStringLiteral("*.webp")},
                                            QDir::Files | QDir::Hidden);
    for (const char *n : names) {
        for (const QString &file : files) {
            const QString base = QFileInfo(file).completeBaseName().toLower();
            if (base == QLatin1String(n)) {
                QFile img(dir.absoluteFilePath(file));
                if (img.size() < kMaxTag && img.open(QIODevice::ReadOnly))
                    return img.readAll();
            }
        }
    }
    return {};
}

} // namespace

QByteArray CoverArt::extract(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    const QByteArray magic = f.read(12);
    QByteArray img;

    if (magic.startsWith("ID3")) {
        f.seek(6);
        const QByteArray s = f.read(4);
        const qint64 size = s.size() == 4 ? syncsafe(s.constData()) : 0;
        f.seek(0);
        img = fromId3(f.read(std::min<qint64>(size + 10, kMaxTag)));
        if (img.isEmpty() && f.size() > 0) {
            // ID3 in front of a FLAC stream
            img = fromFlac(f);
        }
    } else if (magic.startsWith("fLaC")) {
        img = fromFlac(f);
    } else if (magic.startsWith("OggS")) {
        img = fromVorbisComments(oggCommentPacket(f));
    } else if (magic.mid(4, 4) == "ftyp") {
        img = fromMp4(f);
    } else if (magic.startsWith("RIFF") && magic.mid(8, 4) == "WAVE") {
        img = fromChunks(f, true);
    } else if (magic.startsWith("FORM") && (magic.mid(8, 4) == "AIFF" || magic.mid(8, 4) == "AIFC")) {
        img = fromChunks(f, false);
    }

    if (img.isEmpty())
        img = fromFolder(path);
    return img;
}
