#include "fileinfo.h"
#include "fshelper.h"

#include <QDateTime>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QMatrix4x4>
#include <QMimeDatabase>
#include <QStorageInfo>
#include <QJsonArray>
#include <QLocale>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QStandardPaths>
#include <QStringDecoder>
#include <QtConcurrent/QtConcurrentRun>
#include <QSet>
#include <QRegularExpression>
#include <vector>
#include <algorithm>
#include <functional>
#include <map>
#include <memory>

#include <archive.h>
#include <archive_entry.h>

#include <dirent.h>
#include <unistd.h>
#include <sys/stat.h>

#include <grp.h>
#include <pwd.h>
#include <sys/stat.h>

namespace {

QString permString(mode_t m)
{
    QString s;
    const char *c = "rwxrwxrwx";
    for (int i = 0; i < 9; ++i)
        s += (m & (1 << (8 - i))) ? QLatin1Char(c[i]) : QLatin1Char('-');
    if (m & S_ISUID) s[2] = s[2] == QLatin1Char('x') ? QLatin1Char('s') : QLatin1Char('S');
    if (m & S_ISGID) s[5] = s[5] == QLatin1Char('x') ? QLatin1Char('s') : QLatin1Char('S');
    if (m & S_ISVTX) s[8] = s[8] == QLatin1Char('x') ? QLatin1Char('t') : QLatin1Char('T');
    return s;
}

// Plain-language summary of a permission triplet, for owner / group / everyone.
QString permWords(mode_t m, int shift)
{
    const bool r = m & (4 << shift), w = m & (2 << shift);
    if (r && w) return QStringLiteral("Read & write");
    if (r) return QStringLiteral("Read only");
    if (w) return QStringLiteral("Write only");
    return QStringLiteral("None");
}

QString userName(uid_t u)
{
    if (struct passwd *p = ::getpwuid(u))
        return QString::fromLocal8Bit(p->pw_name);
    return QString::number(u);
}
QString groupName(gid_t g)
{
    if (struct group *p = ::getgrgid(g))
        return QString::fromLocal8Bit(p->gr_name);
    return QString::number(g);
}

// The start of a file, if it's text. Known text types always qualify; anything
// else that isn't obviously media/binary is sniffed (UTF-8, no NUL bytes), so
// config files, logs, scripts and source files with odd extensions all show.
// ---------------------------------------------------------------- archive contents

bool isArchiveName(const QString &name)
{
    static const QRegularExpression rx(QStringLiteral(
        "\\.(zip|7z|rar|tar|tgz|tbz2?|txz|tzst|tlz|tar\\.(gz|bz2|xz|zst|lz4|lzma|lz)|iso|jar|war|cab|deb|rpm|cpio|"
        "apk|xapk|cbz|cbr|cb7|cbt|lha|lzh|ar|a|xar|pkg\\.tar\\.(zst|xz|gz))$"),
        QRegularExpression::CaseInsensitiveOption);
    return rx.match(name).hasMatch();
}

// What's inside an archive, as a tree flattened into rows (folders first, then files,
// each level sorted naturally). Folders the archive doesn't list on their own are filled
// in from the paths. Big compressed tars have to be read through to list them, so this
// stops after a moment and says so.
QVariantMap archiveContents(const QString &path)
{
    struct Node {
        std::map<QString, std::unique_ptr<Node>> kids;
        bool dir = false;
        qint64 size = 0;
        int files = 0;
    };
    QVariantMap out;
    Node root;
    root.dir = true;
    int files = 0, folders = 0;
    qint64 total = 0;
    bool truncated = false, encrypted = false;

    archive *a = archive_read_new();
    archive_read_support_filter_all(a);
    archive_read_support_format_all(a);
    if (archive_read_open_filename(a, QFile::encodeName(path).constData(), 1 << 16) != ARCHIVE_OK) {
        const QString err = QString::fromLocal8Bit(archive_error_string(a));
        archive_read_free(a);
        out["error"] = err.contains(QLatin1String("ncrypt")) ? QString() : err;
        out["encrypted"] = err.contains(QLatin1String("ncrypt"));
        return out;
    }
    QElapsedTimer timer;
    timer.start();
    archive_entry *e;
    int rc;
    int seen = 0;
    while ((rc = archive_read_next_header(a, &e)) == ARCHIVE_OK || rc == ARCHIVE_WARN) {
        if (++seen > 20000 || timer.elapsed() > 1500) {
            truncated = true;
            break;
        }
        QString p = QString::fromUtf8(archive_entry_pathname_utf8(e) ? archive_entry_pathname_utf8(e)
                                                                     : archive_entry_pathname(e));
        while (p.startsWith(QLatin1String("./")))
            p = p.mid(2);
        while (p.startsWith(QLatin1Char('/')))
            p = p.mid(1);
        if (p.endsWith(QLatin1Char('/')))
            p.chop(1);
        if (archive_entry_is_encrypted(e))
            encrypted = true;
        const bool isDir = archive_entry_filetype(e) == AE_IFDIR;
        const qint64 sz = isDir ? 0 : std::max<qint64>(0, archive_entry_size(e));
        archive_read_data_skip(a);
        if (p.isEmpty())
            continue;
        const QStringList parts = p.split(QLatin1Char('/'), Qt::SkipEmptyParts);
        Node *n = &root;
        for (int i = 0; i < parts.size(); ++i) {
            auto &slot = n->kids[parts.at(i)];
            const bool last = i == parts.size() - 1;
            if (!slot) {
                slot = std::make_unique<Node>();
                slot->dir = !last || isDir;
                if (slot->dir) ++folders;
            }
            n = slot.get();
            if (!last) {
                if (!n->dir) { n->dir = true; ++folders; }
            }
        }
        if (!isDir && !n->dir) {
            n->size = sz;
            ++files;
            total += sz;
        }
    }
    if (rc == ARCHIVE_FATAL) {
        const QString err = QString::fromLocal8Bit(archive_error_string(a));
        if (err.contains(QLatin1String("ncrypt")))
            encrypted = true;
        else if (files == 0 && folders == 0)
            out["error"] = err;
        else
            truncated = true;
    }
    archive_read_free(a);

    // Folder sizes and file counts, then rows
    std::function<void(Node *)> sum = [&](Node *n) {
        for (auto &[name, k] : n->kids) {
            if (k->dir) {
                sum(k.get());
                n->size += k->size;
                n->files += k->files;
            } else {
                n->size += k->size;
                ++n->files;
            }
        }
    };
    sum(&root);
    QVariantList rows;
    constexpr int maxRows = 2000;
    std::function<void(Node *, int)> walk = [&](Node *n, int depth) {
        std::vector<std::pair<QString, Node *>> kids;
        for (auto &[name, k] : n->kids)
            kids.emplace_back(name, k.get());
        std::sort(kids.begin(), kids.end(), [&](const auto &x, const auto &y) {
            if (x.second->dir != y.second->dir)
                return x.second->dir;
            return FsHelper::naturalCompare(x.first, y.first) < 0;
        });
        for (const auto &[name, k] : kids) {
            if (rows.size() >= maxRows)
                return;
            rows << QVariantMap{ {"name", name}, {"depth", depth}, {"dir", k->dir},
                                 {"size", k->size}, {"files", k->files} };
            if (k->dir)
                walk(k, depth + 1);
        }
    };
    walk(&root, 0);
    out["rows"] = rows;
    out["rowsCut"] = rows.size() >= maxRows;
    out["files"] = files;
    out["folders"] = folders;
    out["total"] = total;
    out["truncated"] = truncated;
    out["encrypted"] = encrypted;
    return out;
}

QString textPreview(const QString &path, const QMimeType &mime, qint64 size, bool *truncated)
{
    const QString n = mime.name();
    const bool knownText = mime.inherits(QStringLiteral("text/plain")) || n.contains(QLatin1String("json"))
        || n.contains(QLatin1String("xml")) || n.contains(QLatin1String("script"))
        || n.contains(QLatin1String("yaml")) || n.contains(QLatin1String("toml"))
        || n == QLatin1String("application/x-desktop") || n == QLatin1String("application/x-shellscript");
    const bool obviousBinary = n.startsWith(QLatin1String("image/")) || n.startsWith(QLatin1String("audio/"))
        || n.startsWith(QLatin1String("video/")) || n.startsWith(QLatin1String("font/"))
        || n == QLatin1String("application/pdf") || n.contains(QLatin1String("zip"))
        || n.contains(QLatin1String("compressed")) || n.contains(QLatin1String("archive"))
        || n.contains(QLatin1String("executable")) || n.contains(QLatin1String("sharedlib"))
        || n.contains(QLatin1String("x-iso9660")) || n.contains(QLatin1String("sqlite"))
        || n.startsWith(QLatin1String("application/vnd."));
    if (!knownText && obviousBinary)
        return {};
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    // Enough to scroll through a real file, small enough to stay snappy.
    const qint64 cap = 256 * 1024;
    QByteArray data = f.read(cap);
    if (data.isEmpty() || data.left(8192).contains('\0'))
        return {};
    *truncated = size > cap;
    // Cut at the last newline so we don't show half a line (or half a UTF-8 sequence).
    if (*truncated) {
        const int nl = data.lastIndexOf('\n');
        if (nl > 0)
            data.truncate(nl);
    }
    auto dec = QStringDecoder(QStringDecoder::Utf8);
    const QString text = dec.decode(data);
    if (dec.hasError())
        return {};
    QStringList lines = text.split(QLatin1Char('\n'));
    if (lines.size() > 5000) {
        lines = lines.mid(0, 5000);
        *truncated = true;
    }
    return lines.join(QLatin1Char('\n'));
}

// ---------------------------------------------------------------- media (ffprobe)

QString fmtRate(const QString &r)
{
    // "60000/1001" -> 59.94
    const QStringList p = r.split(QLatin1Char('/'));
    const double num = p.value(0).toDouble(), den = p.size() > 1 ? p.value(1).toDouble() : 1.0;
    if (num <= 0 || den <= 0)
        return {};
    const double v = num / den;
    QString t = QString::number(v, 'f', 3);
    while (t.contains(QLatin1Char('.')) && (t.endsWith(QLatin1Char('0')) || t.endsWith(QLatin1Char('.'))))
        t.chop(1);
    return t + QStringLiteral(" fps");
}

QString fmtDuration(double secs)
{
    if (secs <= 0)
        return {};
    const qint64 t = qint64(secs + 0.5);
    const int h = int(t / 3600), m = int((t % 3600) / 60), s2 = int(t % 60);
    if (h > 0)
        return QStringLiteral("%1:%2:%3").arg(h).arg(m, 2, 10, QLatin1Char('0')).arg(s2, 2, 10, QLatin1Char('0'));
    return QStringLiteral("%1:%2").arg(m).arg(s2, 2, 10, QLatin1Char('0'));
}

QString fmtBitrate(qint64 bps)
{
    if (bps <= 0)
        return {};
    if (bps >= 1000000)
        return QStringLiteral("%1 Mbps").arg(QString::number(bps / 1e6, 'f', bps >= 10000000 ? 0 : 1));
    return QStringLiteral("%1 kbps").arg(qRound64(bps / 1000.0));
}

QString fmtSampleRate(int hz)
{
    if (hz <= 0)
        return {};
    QString t = QString::number(hz / 1000.0, 'f', 1);
    if (t.endsWith(QLatin1String(".0")))
        t.chop(2);
    return t + QStringLiteral(" kHz");
}

QString fmtChannels(int n, const QString &layout)
{
    if (layout == QLatin1String("mono") || n == 1) return QStringLiteral("Mono");
    if (layout == QLatin1String("stereo") || n == 2) return QStringLiteral("Stereo");
    if (layout.startsWith(QLatin1String("5.1"))) return QStringLiteral("5.1 surround");
    if (layout.startsWith(QLatin1String("7.1"))) return QStringLiteral("7.1 surround");
    return n > 0 ? QStringLiteral("%1 channels").arg(n) : QString();
}

// Short codec names people recognise, with the profile when it matters.
QString codecName(const QJsonObject &st)
{
    static const QHash<QString, QString> names{
        {"h264", "H.264"}, {"hevc", "H.265 / HEVC"}, {"av1", "AV1"}, {"vp9", "VP9"}, {"vp8", "VP8"},
        {"mpeg4", "MPEG-4 Part 2"}, {"mpeg2video", "MPEG-2"}, {"prores", "ProRes"}, {"mjpeg", "Motion JPEG"},
        {"theora", "Theora"}, {"aac", "AAC"}, {"mp3", "MP3"}, {"flac", "FLAC"}, {"opus", "Opus"},
        {"vorbis", "Vorbis"}, {"alac", "ALAC (Apple Lossless)"}, {"ac3", "Dolby Digital (AC-3)"},
        {"eac3", "Dolby Digital Plus (E-AC-3)"}, {"truehd", "Dolby TrueHD"}, {"dts", "DTS"},
        {"wavpack", "WavPack"}, {"ape", "Monkey's Audio"}, {"wmav2", "WMA"}, {"amr_nb", "AMR"},
        {"pcm_s16le", "PCM (uncompressed)"}, {"pcm_s24le", "PCM (uncompressed)"},
        {"pcm_s32le", "PCM (uncompressed)"}, {"pcm_f32le", "PCM float (uncompressed)"},
        {"pcm_u8", "PCM (uncompressed)"}, {"pcm_s16be", "PCM (uncompressed)"}, {"pcm_s24be", "PCM (uncompressed)"},
    };
    const QString c = st.value(QStringLiteral("codec_name")).toString();
    QString name = names.value(c);
    if (name.isEmpty())
        name = st.value(QStringLiteral("codec_long_name")).toString();
    if (name.isEmpty())
        name = c.toUpper();
    const QString profile = st.value(QStringLiteral("profile")).toString();
    if (!profile.isEmpty() && profile != QLatin1String("unknown") && !c.startsWith(QLatin1String("pcm"))
        && c != QLatin1String("flac") && c != QLatin1String("mp3"))
        name += QStringLiteral(" · ") + profile;
    return name;
}

QString bitDepth(const QJsonObject &st)
{
    int bits = st.value(QStringLiteral("bits_per_raw_sample")).toString().toInt();
    if (bits <= 0)
        bits = st.value(QStringLiteral("bits_per_sample")).toInt();
    if (bits <= 0) {
        const QString f = st.value(QStringLiteral("sample_fmt")).toString();
        // Only lossless/PCM formats have a meaningful depth.
        const QString c = st.value(QStringLiteral("codec_name")).toString();
        if (c.startsWith(QLatin1String("pcm")) || c == QLatin1String("flac") || c == QLatin1String("alac")) {
            if (f.startsWith(QLatin1String("s16"))) bits = 16;
            else if (f.startsWith(QLatin1String("s32"))) bits = 24; // usually 24-bit in a 32-bit container
            else if (f.startsWith(QLatin1String("flt"))) bits = 32;
        }
    }
    return bits > 0 ? QStringLiteral("%1-bit").arg(bits) : QString();
}

// Some screen recorders label their video's colours as RGB although it is stored as YUV.
// Qt Multimedia believes the label and converts with the wrong matrix, without stretching
// 16-235 to 0-255, which looks washed out. mpv ignores the label. This gives the matrix that
// turns Qt's result into the right one, or an invalid variant when nothing is wrong.
QVariant mislabelledColour(const QJsonObject &st)
{
    if (st.value(QStringLiteral("color_space")).toString() != QLatin1String("gbr"))
        return {};
    // Only formats Qt draws as they are: it drops the label from those it converts first.
    static const QStringList direct{"yuv420p", "nv12", "yuv422p", "yuv420p10le", "p010le"};
    if (!direct.contains(st.value(QStringLiteral("pix_fmt")).toString()))
        return {};
    const bool full = st.value(QStringLiteral("color_range")).toString() == QLatin1String("pc");
    const bool hd = st.value(QStringLiteral("width")).toInt() >= 1280 || st.value(QStringLiteral("height")).toInt() > 576;
    // right matrix x inverse of Qt's, for BT.709 (HD) and BT.601 (SD)
    if (hd)
        return full ? QMatrix4x4(1.08640f, -0.07236f, -0.01405f, 0, 0.09651f, 0.84514f, 0.05835f, 0,
                                 -0.01411f, -0.02770f, 1.04180f, 0, 0, 0, 0, 1)
                    : QMatrix4x4(1.24452f, -0.06711f, -0.01303f, -0.07306f, 0.11763f, 0.97736f, 0.06939f, -0.07306f,
                                 -0.00829f, -0.01627f, 1.18894f, -0.07306f, 0, 0, 0, 1);
    if (full)
        return {}; // the same matrix
    return QMatrix4x4(1.14616f, 0.01526f, 0.00296f, -0.07306f, 0.00772f, 1.15377f, 0.00290f, -0.07306f,
                      0.00777f, 0.01526f, 1.14135f, -0.07306f, 0, 0, 0, 1);
}

// Runs ffprobe (if installed) and turns its JSON into display sections.
QVariantMap probeMedia(const QString &path)
{
    QVariantMap out;
    const QString ffprobe = QStandardPaths::findExecutable(QStringLiteral("ffprobe"));
    if (ffprobe.isEmpty()) {
        out["missing"] = true;
        return out;
    }
    QProcess p;
    p.start(ffprobe, {QStringLiteral("-v"), QStringLiteral("error"), QStringLiteral("-print_format"),
                      QStringLiteral("json"), QStringLiteral("-show_format"), QStringLiteral("-show_streams"),
                      QStringLiteral("--"), path});
    if (!p.waitForFinished(8000)) {
        p.kill();
        p.waitForFinished(500);
        return out;
    }
    const QJsonObject root = QJsonDocument::fromJson(p.readAllStandardOutput()).object();
    if (root.isEmpty())
        return out;
    const QJsonObject fmt = root.value(QStringLiteral("format")).toObject();
    const QJsonArray streams = root.value(QStringLiteral("streams")).toArray();

    auto tag = [](const QJsonObject &o, const char *key) {
        const QJsonObject tags = o.value(QStringLiteral("tags")).toObject();
        for (auto it = tags.begin(); it != tags.end(); ++it)
            if (it.key().compare(QLatin1String(key), Qt::CaseInsensitive) == 0)
                return it.value().toString();
        return QString();
    };

    QVariantList videoRows, audioRows, tagRows, generalRows;
    int videoCount = 0, audioCount = 0, subCount = 0;
    double duration = fmt.value(QStringLiteral("duration")).toString().toDouble();

    for (const QJsonValue &v : streams) {
        const QJsonObject st = v.toObject();
        const QString type = st.value(QStringLiteral("codec_type")).toString();
        // Album art is stored as a one-frame "video" stream; it isn't video.
        if (st.value(QStringLiteral("disposition")).toObject().value(QStringLiteral("attached_pic")).toInt() == 1)
            continue;
        if (duration <= 0)
            duration = st.value(QStringLiteral("duration")).toString().toDouble();
        if (type == QLatin1String("video")) {
            if (++videoCount > 1)
                continue; // describe the main video track only
            if (const QVariant fix = mislabelledColour(st); fix.isValid())
                out["colorFix"] = fix;
            videoRows.append(QVariant(QVariantList{"Codec", codecName(st)}));
            const int w = st.value(QStringLiteral("width")).toInt(), h = st.value(QStringLiteral("height")).toInt();
            if (w > 0 && h > 0)
                videoRows.append(QVariant(QVariantList{"Frame size", QStringLiteral("%1 × %2").arg(w).arg(h)}));
            QString rate = fmtRate(st.value(QStringLiteral("avg_frame_rate")).toString());
            if (rate.isEmpty())
                rate = fmtRate(st.value(QStringLiteral("r_frame_rate")).toString());
            if (!rate.isEmpty())
                videoRows.append(QVariant(QVariantList{"Frame rate", rate}));
            const QString br = fmtBitrate(st.value(QStringLiteral("bit_rate")).toString().toLongLong());
            if (!br.isEmpty())
                videoRows.append(QVariant(QVariantList{"Bitrate", br}));
            const QString pix = st.value(QStringLiteral("pix_fmt")).toString();
            const QString transfer = st.value(QStringLiteral("color_transfer")).toString();
            QString colour;
            if (pix.contains(QLatin1String("10"))) colour = QStringLiteral("10-bit");
            else if (pix.contains(QLatin1String("12"))) colour = QStringLiteral("12-bit");
            else if (!pix.isEmpty()) colour = QStringLiteral("8-bit");
            if (transfer == QLatin1String("smpte2084")) colour += QStringLiteral(" · HDR10 (PQ)");
            else if (transfer == QLatin1String("arib-std-b67")) colour += QStringLiteral(" · HLG HDR");
            if (!colour.isEmpty())
                videoRows.append(QVariant(QVariantList{"Colour", colour + QStringLiteral(" (") + pix + QLatin1Char(')')}));
        } else if (type == QLatin1String("audio")) {
            if (++audioCount > 1)
                continue; // describe the first audio track; count the rest
            audioRows.append(QVariant(QVariantList{"Codec", codecName(st)}));
            const QString sr = fmtSampleRate(st.value(QStringLiteral("sample_rate")).toString().toInt());
            if (!sr.isEmpty())
                audioRows.append(QVariant(QVariantList{"Sample rate", sr}));
            const QString ch = fmtChannels(st.value(QStringLiteral("channels")).toInt(),
                                           st.value(QStringLiteral("channel_layout")).toString());
            if (!ch.isEmpty())
                audioRows.append(QVariant(QVariantList{"Channels", ch}));
            const QString depth = bitDepth(st);
            if (!depth.isEmpty())
                audioRows.append(QVariant(QVariantList{"Bit depth", depth}));
            qint64 abr = st.value(QStringLiteral("bit_rate")).toString().toLongLong();
            // Single-stream audio files often only report the overall bitrate.
            if (abr <= 0 && videoCount == 0)
                abr = fmt.value(QStringLiteral("bit_rate")).toString().toLongLong();
            const QString br = fmtBitrate(abr);
            if (!br.isEmpty())
                audioRows.append(QVariant(QVariantList{"Bitrate", br}));
            const QString lang = tag(st, "language");
            if (!lang.isEmpty() && lang != QLatin1String("und")) {
                // "fin" -> "Finnish"
                const QLocale::Language l = QLocale::codeToLanguage(lang, QLocale::AnyLanguageCode);
                audioRows.append(QVariant(QVariantList{"Language",
                    l != QLocale::AnyLanguage && l != QLocale::C ? QLocale::languageToString(l) : lang}));
            }
        } else if (type == QLatin1String("subtitle")) {
            ++subCount;
        }
    }

    // Song / video tags
    for (const auto &[key, label] : {std::pair{"title", "Title"}, {"artist", "Artist"},
                                     {"album_artist", "Album artist"}, {"album", "Album"},
                                     {"track", "Track"}, {"disc", "Disc"}, {"date", "Year"},
                                     {"genre", "Genre"}, {"composer", "Composer"}}) {
        QString val = tag(fmt, key);
        if (val.isEmpty() && !streams.isEmpty())
            val = tag(streams.first().toObject(), key); // Ogg/Opus keep tags on the stream
        if (key == std::string_view("date") && val.size() > 4)
            val = val.left(4);
        if (!val.isEmpty())
            tagRows.append(QVariant(QVariantList{label, val}));
    }

    const QString dur = fmtDuration(duration);
    if (!dur.isEmpty())
        generalRows.append(QVariant(QVariantList{"Duration", dur}));
    // ffprobe names demuxers ("QuickTime / MOV" for every mp4); name the file's actual format.
    QString container = fmt.value(QStringLiteral("format_long_name")).toString();
    const QString ext = QFileInfo(path).suffix().toLower();
    const QString fname = fmt.value(QStringLiteral("format_name")).toString();
    if (fname.contains(QLatin1String("mp4"))) {
        if (ext == QLatin1String("mov")) container = QStringLiteral("QuickTime");
        else if (ext == QLatin1String("m4a") || ext == QLatin1String("m4b")) container = QStringLiteral("MPEG-4 audio");
        else if (ext == QLatin1String("3gp")) container = QStringLiteral("3GPP");
        else container = QStringLiteral("MPEG-4");
    } else if (fname.contains(QLatin1String("matroska"))) {
        container = ext == QLatin1String("webm") ? QStringLiteral("WebM") : QStringLiteral("Matroska");
    } else {
        static const QHash<QString, QString> simple{
            {"flac", "FLAC"}, {"wav", "WAV"}, {"mp3", "MP3"}, {"ogg", "Ogg"}, {"aiff", "AIFF"},
            {"avi", "AVI"}, {"asf", "Windows Media"}, {"mpegts", "MPEG transport stream"},
            {"mpeg", "MPEG program stream"}, {"wv", "WavPack"}, {"ape", "Monkey's Audio"},
            {"aac", "ADTS AAC"}, {"flv", "Flash video"}};
        const QString nice = simple.value(fname.section(QLatin1Char(','), 0, 0));
        if (!nice.isEmpty())
            container = nice;
    }
    if (!container.isEmpty())
        generalRows.append(QVariant(QVariantList{"Container", container}));
    if (videoCount > 0) {
        const QString total = fmtBitrate(fmt.value(QStringLiteral("bit_rate")).toString().toLongLong());
        if (!total.isEmpty())
            generalRows.append(QVariant(QVariantList{"Overall bitrate", total}));
    }
    if (audioCount > 1)
        audioRows.append(QVariant(QVariantList{"Other tracks", QStringLiteral("%1 more audio track%2").arg(audioCount - 1).arg(audioCount > 2 ? "s" : "")}));
    if (subCount > 0)
        generalRows.append(QVariant(QVariantList{"Subtitles", QStringLiteral("%1 track%2").arg(subCount).arg(subCount > 1 ? "s" : "")}));

    QVariantList sections;
    if (!tagRows.isEmpty()) sections << QVariantMap{{"title", videoCount ? "Tags" : "Track"}, {"rows", tagRows}};
    if (!generalRows.isEmpty()) sections << QVariantMap{{"title", videoCount ? "Media" : "File"}, {"rows", generalRows}};
    if (!videoRows.isEmpty()) sections << QVariantMap{{"title", "Video"}, {"rows", videoRows}};
    if (!audioRows.isEmpty()) sections << QVariantMap{{"title", "Audio"}, {"rows", audioRows}};
    out["sections"] = sections;
    out["isVideo"] = videoCount > 0;
    out["durationMs"] = duration * 1000;
    return out;
}

struct Count {
    qint64 bytes = 0;
    int files = 0, folders = 0;
};

} // namespace

FileInfoLoader::FileInfoLoader(QObject *parent)
    : QObject(parent)
{
}

FileInfoLoader::~FileInfoLoader()
{
    m_current->store(-1);
    m_future.waitForFinished();
}

void FileInfoLoader::apply(int generation, const QVariantMap &info, bool counting)
{
    if (generation != m_generation)
        return; // selection moved on
    m_info = info;
    m_counting = counting;
    emit infoChanged();
}

void FileInfoLoader::setPaths(const QStringList &paths)
{
    if (paths == m_paths)
        return;
    m_paths = paths;
    emit pathsChanged();
    load();
}

void FileInfoLoader::reload()
{
    load();
}

void FileInfoLoader::load()
{
    const QStringList paths = m_paths;
    const int gen = ++m_generation;
    m_current->store(gen);
    auto current = m_current;

    m_future = QtConcurrent::run([this, paths, gen, current] {
        auto stale = [&] { return current->load() != gen; };
        auto post = [this, gen](const QVariantMap &info, bool counting) {
            QMetaObject::invokeMethod(this, [this, gen, info, counting] { apply(gen, info, counting); },
                                      Qt::QueuedConnection);
        };
        if (paths.isEmpty()) {
            post({}, false);
            return;
        }

        static QMimeDatabase db;
        QVariantMap info;
        info["count"] = int(paths.size());
        QStringList dirsToCount;
        qint64 directBytes = 0;
        int directFiles = 0, directDirs = 0;

        if (paths.size() == 1 && !FsHelper::isTrashPath(paths.first())) {
            const QString p = paths.first();
            struct stat st;
            const QByteArray enc = QFile::encodeName(p);
            const bool haveLstat = ::lstat(enc.constData(), &st) == 0;
            QFileInfo fi(p);
            const QMimeType mime = db.mimeTypeForFile(fi);
            info["name"] = fi.fileName().isEmpty() ? p : fi.fileName();
            info["path"] = p;
            info["location"] = fi.absolutePath();
            info["isDir"] = fi.isDir();
            info["isLink"] = fi.isSymLink();
            if (fi.isSymLink())
                info["linkTarget"] = fi.symLinkTarget();
            info["mime"] = mime.name();
            info["typeName"] = fi.isDir() ? QStringLiteral("Folder") : mime.comment();
            info["modified"] = fi.lastModified().toMSecsSinceEpoch();
            if (fi.birthTime().isValid())
                info["created"] = fi.birthTime().toMSecsSinceEpoch();
            info["accessed"] = fi.lastRead().toMSecsSinceEpoch();
            if (haveLstat) {
                struct stat t = st;
                if (S_ISLNK(st.st_mode))
                    ::stat(enc.constData(), &t);
                info["permissions"] = permString(t.st_mode & 07777);
                info["ownerAccess"] = permWords(t.st_mode, 6);
                info["groupAccess"] = permWords(t.st_mode, 3);
                info["otherAccess"] = permWords(t.st_mode, 0);
                info["owner"] = userName(t.st_uid);
                info["group"] = groupName(t.st_gid);
                info["executable"] = bool(t.st_mode & S_IXUSR) && !fi.isDir();
                info["mode"] = int(t.st_mode & 07777);
                info["isRegular"] = bool(S_ISREG(t.st_mode));
                info["mine"] = t.st_uid == ::getuid();
            }
            if (fi.isDir()) {
                dirsToCount << p;
            } else {
                info["size"] = fi.size();
                if (mime.name().startsWith(QLatin1String("image/"))) {
                    QImageReader r(p);
                    r.setAutoTransform(true);
                    QSize s = r.size();
                    if (s.isValid()) {
                        // EXIF-rotated photos report their stored size; swap for display.
                        if (r.transformation() & QImageIOHandler::TransformationRotate90)
                            s.transpose();
                        info["width"] = s.width();
                        info["height"] = s.height();
                    }
                }
                const QString mn = mime.name();
                if (mn.startsWith(QLatin1String("audio/")) || mn.startsWith(QLatin1String("video/"))
                    || mn == QLatin1String("application/ogg") || mn == QLatin1String("application/x-matroska")
                    || mime.inherits(QStringLiteral("application/ogg"))) {
                    // Basic info first, codec details a moment later (ffprobe takes ~50 ms).
                    if (!stale())
                        post(info, false);
                    info["media"] = probeMedia(p);
                }
                if (isArchiveName(fi.fileName()) && !FsHelper::isSlowFs(p)) {
                    if (!stale())
                        post(info, false);
                    const QVariantMap contents = archiveContents(p);
                    // Not really an archive (a raw disk image, say): no card at all.
                    if (!contents.contains(QStringLiteral("error")) || !contents.value(QStringLiteral("rows")).toList().isEmpty())
                        info["archive"] = contents;
                }
                bool truncated = false;
                const QString text = textPreview(p, mime, fi.size(), &truncated);
                if (!text.isEmpty()) {
                    info["text"] = text;
                    info["textTruncated"] = truncated;
                }
            }
            const QStorageInfo vol(fi.isDir() ? p : fi.absolutePath());
            if (vol.isValid() && vol.isReady()) {
                info["volumeName"] = vol.rootPath() == QLatin1String("/") ? QStringLiteral("System")
                                   : vol.displayName();
                info["volumeTotal"] = vol.bytesTotal();
                info["volumeFree"] = vol.bytesAvailable();
            }
        } else {
            for (const QString &p : paths) {
                const QFileInfo fi(p);
                if (fi.isDir() && !fi.isSymLink()) {
                    dirsToCount << p;
                    ++directDirs;
                } else {
                    directBytes += fi.size();
                    ++directFiles;
                }
            }
            info["size"] = directBytes;
            info["files"] = directFiles;
            info["folders"] = directDirs;
        }

        if (dirsToCount.isEmpty() || stale()) {
            post(info, false);
            return;
        }

        // Phones and network shares: a full count means listing every folder underneath
        // over the wire. Count only the top level there, and leave the size out.
        bool allSlow = true;
        for (const QString &d : std::as_const(dirsToCount))
            allSlow = allSlow && FsHelper::isSlowFs(d);
        if (allSlow) {
            qint64 files = paths.size() == 1 ? 0 : directFiles, dirs = paths.size() == 1 ? 0 : directDirs;
            for (const QString &d : std::as_const(dirsToCount)) {
                const QFileInfoList list = QDir(d).entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
                for (const QFileInfo &fi : list)
                    (fi.isDir() ? dirs : files) += 1;
            }
            info["files"] = files;
            info["folders"] = dirs;
            info["shallow"] = true;
            post(info, false);
            return;
        }

        // Recursive count, with progress every 200 ms so big folders feel alive.
        post(info, true);
        Count c;
        c.bytes = directBytes;
        c.files = directFiles;
        c.folders = paths.size() == 1 ? 0 : directDirs;
        QElapsedTimer tick;
        tick.start();
        // Walked by hand, like `du -x`: stays on the folder's own filesystem (so "/" doesn't
        // wander into /proc, /sys or other drives, where /proc/kcore alone "is" 128 TB),
        // never follows symlinks, and counts a hard-linked file once.
        QSet<QPair<quint64, quint64>> seenInodes;
        bool aborted = false;
        for (const QString &d : std::as_const(dirsToCount)) {
            struct stat rootSt;
            if (::lstat(QFile::encodeName(d).constData(), &rootSt) != 0)
                continue;
            const dev_t dev = rootSt.st_dev;
            QList<QByteArray> stack{ QFile::encodeName(d) };
            while (!stack.isEmpty() && !aborted) {
                const QByteArray dir = stack.takeLast();
                DIR *dp = ::opendir(dir.constData());
                if (!dp)
                    continue;
                while (dirent *de = ::readdir(dp)) {
                    const char *n = de->d_name;
                    if (n[0] == '.' && (n[1] == 0 || (n[1] == '.' && n[2] == 0)))
                        continue;
                    QByteArray child = dir;
                    if (!child.endsWith('/'))
                        child += '/';
                    child += n;
                    struct stat st;
                    if (::lstat(child.constData(), &st) != 0)
                        continue;
                    if (S_ISDIR(st.st_mode)) {
                        ++c.folders;
                        if (st.st_dev == dev)
                            stack.append(child); // another drive mounted here: counted, not entered
                    } else {
                        ++c.files;
                        if (S_ISREG(st.st_mode) && st.st_dev == dev) {
                            if (st.st_nlink > 1) {
                                const auto key = qMakePair(quint64(st.st_dev), quint64(st.st_ino));
                                if (seenInodes.contains(key))
                                    continue;
                                seenInodes.insert(key);
                            }
                            c.bytes += st.st_size;
                        }
                    }
                    if ((c.files & 255) == 0 && stale()) {
                        aborted = true;
                        break;
                    }
                    if (tick.elapsed() > 200) {
                        tick.restart();
                        QVariantMap partial = info;
                        partial["size"] = c.bytes;
                        partial["files"] = c.files;
                        partial["folders"] = c.folders;
                        post(partial, true);
                    }
                }
                ::closedir(dp);
            }
        }
        if (aborted)
            return;
        info["size"] = c.bytes;
        info["files"] = c.files;
        info["folders"] = c.folders;
        post(info, false);
    });
}
