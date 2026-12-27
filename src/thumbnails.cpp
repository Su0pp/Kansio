#include "thumbnails.h"
#include "coverart.h"
#include "thumbextra.h"
#include "fshelper.h"
#include <algorithm>
#include <atomic>
#include <memory>

#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QMimeDatabase>
#include <QMutex>
#include <QPainter>
#include <QPainterPath>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QUrl>

#include <sys/stat.h>

namespace {

struct Thumbnailer {
    QString exec;     // command line with %i %o %s %u
    QString tryExec;
};

QString cacheRoot()
{
    QString c = qEnvironmentVariable("XDG_CACHE_HOME");
    if (c.isEmpty())
        c = QDir::homePath() + QStringLiteral("/.cache");
    return c + QStringLiteral("/thumbnails");
}

// mime type -> thumbnailer, from every *.thumbnailer file on the system.
const QHash<QString, Thumbnailer> &thumbnailers()
{
    static QMutex mutex;
    static QHash<QString, Thumbnailer> map;
    static bool loaded = false;
    QMutexLocker lock(&mutex);
    if (loaded)
        return map;
    loaded = true;

    QStringList dirs;
    QString home = qEnvironmentVariable("XDG_DATA_HOME");
    if (home.isEmpty())
        home = QDir::homePath() + QStringLiteral("/.local/share");
    dirs << home;
    QString sys = qEnvironmentVariable("XDG_DATA_DIRS");
    if (sys.isEmpty())
        sys = QStringLiteral("/usr/local/share:/usr/share");
    dirs << sys.split(QLatin1Char(':'), Qt::SkipEmptyParts);

    for (const QString &d : dirs) {
        QDirIterator it(d + QStringLiteral("/thumbnailers"), {QStringLiteral("*.thumbnailer")}, QDir::Files);
        while (it.hasNext()) {
            // Desktop-entry style file; parsed by hand because QSettings mangles
            // ';' lists and '%' codes.
            QFile f(it.next());
            if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
                continue;
            Thumbnailer t;
            QStringList mimes;
            bool inEntry = false;
            while (!f.atEnd()) {
                const QString line = QString::fromUtf8(f.readLine()).trimmed();
                if (line.startsWith(QLatin1Char('['))) {
                    inEntry = line == QLatin1String("[Thumbnailer Entry]");
                    continue;
                }
                if (!inEntry || line.startsWith(QLatin1Char('#')))
                    continue;
                const int eq = line.indexOf(QLatin1Char('='));
                if (eq < 0)
                    continue;
                const QString key = line.left(eq).trimmed();
                const QString val = line.mid(eq + 1).trimmed();
                if (key == QLatin1String("Exec")) t.exec = val;
                else if (key == QLatin1String("TryExec")) t.tryExec = val;
                else if (key == QLatin1String("MimeType")) mimes = val.split(QLatin1Char(';'), Qt::SkipEmptyParts);
            }
            if (t.exec.isEmpty())
                continue;
            const QString prog = !t.tryExec.isEmpty() ? t.tryExec : QProcess::splitCommand(t.exec).value(0);
            if (QStandardPaths::findExecutable(prog).isEmpty() && !QFileInfo(prog).isExecutable())
                continue;
            for (const QString &m : mimes)
                if (!map.contains(m.trimmed())) // earlier dirs (user) win
                    map.insert(m.trimmed(), t);
        }
    }
    return map;
}

QImage runThumbnailer(const Thumbnailer &t, const QString &path, int size)
{
    QTemporaryDir tmp;
    if (!tmp.isValid())
        return {};
    const QString out = tmp.filePath(QStringLiteral("thumb.png"));
    const QString uri = QString::fromUtf8(QUrl::fromLocalFile(path).toEncoded());
    QStringList args = QProcess::splitCommand(t.exec);
    if (args.isEmpty())
        return {};
    for (QString &a : args) {
        QString r;
        for (int i = 0; i < a.size(); ++i) {
            if (a.at(i) == QLatin1Char('%') && i + 1 < a.size()) {
                const QChar c = a.at(++i);
                if (c == QLatin1Char('i')) r += path;
                else if (c == QLatin1Char('u')) r += uri;
                else if (c == QLatin1Char('o')) r += out;
                else if (c == QLatin1Char('s')) r += QString::number(size);
                else if (c == QLatin1Char('%')) r += QLatin1Char('%');
            } else {
                r += a.at(i);
            }
        }
        a = r;
    }
    QProcess p;
    // Thumbnailers complain loudly about broken files; that's what the fail cache is for.
    p.setStandardErrorFile(QProcess::nullDevice());
    p.setStandardOutputFile(QProcess::nullDevice());
    p.start(args.takeFirst(), args);
    if (!p.waitForFinished(15000)) {
        p.kill();
        p.waitForFinished(1000);
        return {};
    }
    QImage img(out);
    return img;
}

QImage makeThumbnail(const QString &path, int size)
{
    static QMimeDatabase db;
    // On a phone or share: go by the name (no extra read to sniff the content), and leave
    // big files (videos) alone, since a thumbnail could mean pulling the whole file over.
    const bool slow = FsHelper::isSlowFs(path);
    if (slow && QFileInfo(path).size() > 64ll * 1024 * 1024)
        return {};
    const QMimeType mime = db.mimeTypeForFile(path, slow ? QMimeDatabase::MatchExtension : QMimeDatabase::MatchDefault);

    if (mime.name().startsWith(QLatin1String("image/"))) {
        QImageReader reader(path);
        reader.setAutoTransform(true); // EXIF rotation
        reader.setDecideFormatFromContent(true);
        if (reader.canRead()) {
            QSize s = reader.size();
            if (s.isValid() && (s.width() > size || s.height() > size)) {
                s.scale(size, size, Qt::KeepAspectRatio);
                reader.setScaledSize(s); // JPEG decodes at reduced size: much faster
            }
            QImage img = reader.read();
            if (!img.isNull()) {
                if (img.width() > size || img.height() > size)
                    img = img.scaled(size, size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
                return img;
            }
        }
    }

    // Songs: embedded album art (or cover.jpg next to them).
    if (mime.name().startsWith(QLatin1String("audio/")) || mime.inherits(QStringLiteral("audio/mpeg"))
        || mime.name() == QLatin1String("application/ogg") || mime.name() == QLatin1String("video/mp4")) {
        const QByteArray data = CoverArt::extract(path);
        if (!data.isEmpty()) {
            QImage img = QImage::fromData(data);
            if (!img.isNull()) {
                if (img.width() > size || img.height() > size)
                    img = img.scaled(size, size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
                return img;
            }
        }
    }

    // Previews Kansio makes itself (documents, programs, launchers, fonts …).
    {
        QImage img = ThumbExtra::make(path, mime, size);
        if (!img.isNull())
            return img;
    }

    const auto &map = thumbnailers();
    QStringList candidates{mime.name()};
    candidates << mime.aliases() << mime.allAncestors();
    for (const QString &m : std::as_const(candidates)) {
        auto it = map.constFind(m);
        if (it != map.constEnd()) {
            QImage img = runThumbnailer(*it, path, size);
            if (!img.isNull()) {
                if (img.width() > size || img.height() > size)
                    img = img.scaled(size, size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
                return img;
            }
            break;
        }
    }
    return ThumbExtra::fallback(path, mime, size);
}

void saveAtomically(QImage img, const QString &file, const QString &uri, const QString &mtime)
{
    QDir().mkpath(QFileInfo(file).absolutePath());
    ::chmod(QFile::encodeName(QFileInfo(file).absolutePath()).constData(), 0700);
    img.setText(QStringLiteral("Thumb::URI"), uri);
    img.setText(QStringLiteral("Thumb::MTime"), mtime);
    img.setText(QStringLiteral("Software"), QStringLiteral("Kansio"));
    const QString tmp = file + QStringLiteral(".kansio-") + QString::number(quintptr(&img), 16);
    if (img.save(tmp, "PNG")) {
        ::chmod(QFile::encodeName(tmp).constData(), 0600);
        QFile::remove(file);
        if (!QFile::rename(tmp, file))
            QFile::remove(tmp);
    }
}

} // namespace

QImage Thumbnails::cached(const QString &path, int size)
{
    const QFileInfo fi(path);
    if (!fi.isFile())
        return {};
    const QString uri = QString::fromUtf8(QUrl::fromLocalFile(fi.absoluteFilePath()).toEncoded());
    const QString hash = QString::fromLatin1(
        QCryptographicHash::hash(uri.toUtf8(), QCryptographicHash::Md5).toHex());
    const QString mtime = QString::number(fi.lastModified().toSecsSinceEpoch());
    for (const char *flavor : {size <= 128 ? "normal" : "large", "large", "normal", "x-large"}) {
        QImage img(cacheRoot() + QLatin1Char('/') + QLatin1String(flavor) + QLatin1Char('/') + hash
                   + QStringLiteral(".png"));
        if (!img.isNull() && img.text(QStringLiteral("Thumb::MTime")) == mtime)
            return img;
    }
    return {};
}

QImage Thumbnails::get(const QString &path, int size)
{
    const QFileInfo fi(path);
    if (!fi.isFile() || !fi.isReadable())
        return {};
    if (fi.size() == 0) // nothing to show, and nothing to remember
        return {};

    const QString root = cacheRoot();
    const QString uri = QString::fromUtf8(QUrl::fromLocalFile(fi.absoluteFilePath()).toEncoded());
    const QString hash = QString::fromLatin1(
        QCryptographicHash::hash(uri.toUtf8(), QCryptographicHash::Md5).toHex());
    const QString mtime = QString::number(fi.lastModified().toSecsSinceEpoch());

    const int flavorPx = size <= 128 ? 128 : size <= 256 ? 256 : size <= 512 ? 512 : 1024;
    const char *flavor = flavorPx == 128 ? "normal" : flavorPx == 256 ? "large"
                       : flavorPx == 512 ? "x-large" : "xx-large";
    const QString file = root + QLatin1Char('/') + QLatin1String(flavor) + QLatin1Char('/') + hash
                         + QStringLiteral(".png");
    // The version goes up whenever Kansio learns new kinds of previews, so files that had
    // none before get another try (the old folder is cleared once).
    const QString failFile = root + QStringLiteral("/fail/kansio-3/") + hash + QStringLiteral(".png");
    static const bool oldCleared = [&] {
        for (const char *old : { "/fail/kansio-1", "/fail/kansio-2" })
            QDir(root + QLatin1String(old)).removeRecursively();
        return true;
    }();
    Q_UNUSED(oldCleared);

    // Never thumbnail the thumbnail cache itself.
    const bool inCache = fi.absoluteFilePath().startsWith(root + QLatin1Char('/'));

    if (!inCache) {
        QImage cached(file);
        if (!cached.isNull() && cached.text(QStringLiteral("Thumb::MTime")) == mtime)
            return cached;
        QImage failed(failFile);
        if (!failed.isNull() && failed.text(QStringLiteral("Thumb::MTime")) == mtime)
            return {};
    }

    QImage img = makeThumbnail(fi.absoluteFilePath(), flavorPx);
    if (inCache)
        return img;
    if (img.isNull()) {
        QImage marker(1, 1, QImage::Format_ARGB32);
        marker.fill(Qt::transparent);
        saveAtomically(marker, failFile, uri, mtime);
        return {};
    }
    saveAtomically(img, file, uri, mtime);
    return img;
}

// ============================================================== provider

namespace {

// Worker: runs on the pool, reports back through a queued signal. If the view
// already dropped the response, the connection is simply gone.
class ThumbJob : public QObject, public QRunnable
{
    Q_OBJECT
public:
    ThumbJob(const QString &path, QSize size, int radiusPct, std::shared_ptr<std::atomic_bool> cancelled)
        : m_path(path), m_size(size), m_radius(radiusPct), m_cancelled(std::move(cancelled)) {}

    void run() override
    {
        // Scrolled past or left the folder before its turn came: don't read the file at all.
        // (Matters most on a phone, where every thumbnail is a whole file over USB.)
        if (m_cancelled->load()) {
            emit done(QImage());
            return;
        }
        const int want = std::max(m_size.width(), m_size.height()) > 0
                             ? std::max(m_size.width(), m_size.height()) : 256;
        QImage img = Thumbnails::get(m_path, want);
        if (!img.isNull()) {
            // Fit inside the requested box, keep the aspect ratio.
            if (m_size.width() > 0 && m_size.height() > 0
                && (img.width() > m_size.width() || img.height() > m_size.height()))
                img = img.scaled(m_size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
            // Bake the rounded corners in: no shader or mask needed in QML.
            if (m_radius > 0) {
                QImage out(img.size(), QImage::Format_ARGB32_Premultiplied);
                out.fill(Qt::transparent);
                QPainter p(&out);
                p.setRenderHint(QPainter::Antialiasing);
                p.setRenderHint(QPainter::SmoothPixmapTransform);
                QPainterPath clip;
                const qreal r = std::min(img.width(), img.height()) * m_radius / 100.0;
                clip.addRoundedRect(QRectF(0, 0, img.width(), img.height()), r, r);
                p.setClipPath(clip);
                p.drawImage(0, 0, img);
                p.end();
                img = out;
            }
        }
        emit done(img);
    }

signals:
    void done(const QImage &image);

private:
    QString m_path;
    QSize m_size;
    int m_radius;
    std::shared_ptr<std::atomic_bool> m_cancelled;
};

class ThumbResponse : public QQuickImageResponse
{
public:
    ThumbResponse(const QString &path, QSize size, int radiusPct, QThreadPool *pool)
    {
        auto *job = new ThumbJob(path, size, radiusPct, m_cancelled);
        job->setAutoDelete(true);
        connect(job, &ThumbJob::done, this, [this](const QImage &img) {
            // No thumbnail: hand back a 1x1 placeholder instead of an error, so the
            // log isn't flooded; the QML only shows images larger than that.
            if (img.isNull()) {
                m_image = QImage(1, 1, QImage::Format_ARGB32_Premultiplied);
                m_image.fill(Qt::transparent);
            } else {
                m_image = img;
            }
            emit finished();
        }, Qt::QueuedConnection);
        pool->start(job);
    }

    void cancel() override { m_cancelled->store(true); }

    QQuickTextureFactory *textureFactory() const override
    {
        return QQuickTextureFactory::textureFactoryForImage(m_image);
    }
    QString errorString() const override { return m_error; }

private:
    std::shared_ptr<std::atomic_bool> m_cancelled = std::make_shared<std::atomic_bool>(false);
    QImage m_image;
    QString m_error;
};

} // namespace

ThumbnailProvider::ThumbnailProvider()
{
    m_pool.setMaxThreadCount(std::max(2, QThread::idealThreadCount() / 2));
    m_slowPool.setMaxThreadCount(1);
}

QQuickImageResponse *ThumbnailProvider::requestImageResponse(const QString &id, const QSize &requestedSize)
{
    // id = "<radius%>/<mtime>/<percent-encoded path>"
    const int a = id.indexOf(QLatin1Char('/'));
    const int b = id.indexOf(QLatin1Char('/'), a + 1);
    const int radius = id.left(a).toInt();
    const QString path = QUrl::fromPercentEncoding(id.mid(b + 1).toUtf8());
    // Remote files queue on their own single thread, so they don't hold up local ones and
    // the device isn't asked for several files at once (MTP handles one request at a time).
    const bool slow = FsHelper::isSlowFs(path);
    return new ThumbResponse(path, requestedSize, radius, slow ? &m_slowPool : &m_pool);
}

QImage DragIconProvider::requestImage(const QString &id, QSize *size, const QSize &)
{
    const QStringList parts = id.split(QLatin1Char('/'));
    const int count = parts.value(0).toInt();
    const uint glyph = parts.value(1).toUInt(nullptr, 16);
    const QColor accent(QLatin1Char('#') + parts.value(2));
    const QString path = QUrl::fromPercentEncoding(id.section(QLatin1Char('/'), 3).toUtf8());

    const int S = 96;      // card size
    const int pad = 14;    // room for the stack and the badge
    QImage out(S + pad * 2, S + pad * 2, QImage::Format_ARGB32_Premultiplied);
    out.fill(Qt::transparent);
    QPainter p(&out);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.setRenderHint(QPainter::TextAntialiasing);

    const QColor card(0x2f, 0x33, 0x49);
    const QRectF r(pad, pad, S, S);

    // Stacked cards behind for multiple items
    if (count > 1) {
        for (int i = std::min(count - 1, 2); i >= 1; --i) {
            p.save();
            p.translate(r.center());
            p.rotate(i * 7.0);
            p.translate(-r.center());
            p.setPen(Qt::NoPen);
            p.setBrush(card.darker(100 + i * 18));
            p.drawRoundedRect(r, 30, 30);
            p.restore();
        }
    }

    p.setPen(Qt::NoPen);
    p.setBrush(card);
    p.drawRoundedRect(r, 30, 30);

    QImage thumb = Thumbnails::cached(path, 128);
    if (!thumb.isNull()) {
        const QSize ts = thumb.size().scaled(S - 16, S - 16, Qt::KeepAspectRatio);
        const QRectF tr(r.center().x() - ts.width() / 2.0, r.center().y() - ts.height() / 2.0,
                        ts.width(), ts.height());
        QPainterPath clip;
        clip.addRoundedRect(tr, 14, 14);
        p.save();
        p.setClipPath(clip);
        p.drawImage(tr, thumb);
        p.restore();
    } else if (glyph) {
        QColor tint = accent;
        tint.setAlphaF(0.16);
        p.setBrush(tint);
        p.drawRoundedRect(r.adjusted(10, 10, -10, -10), 24, 24);
        QFont f(QStringLiteral("JetBrainsMono Nerd Font"));
        f.setPixelSize(44);
        p.setFont(f);
        p.setPen(accent.isValid() ? accent : QColor(0x7a, 0xa2, 0xf7));
        const char32_t cp = glyph;
        p.drawText(r, Qt::AlignCenter, QString::fromUcs4(&cp, 1));
    }

    if (count > 1) {
        const QString t = count > 999 ? QStringLiteral("999+") : QString::number(count);
        QFont f(QStringLiteral("Google Sans"));
        f.setPixelSize(15);
        f.setBold(true);
        p.setFont(f);
        const int w = std::max(28, QFontMetrics(f).horizontalAdvance(t) + 16);
        const QRectF badge(out.width() - w - 2, 2, w, 28);
        p.setPen(QPen(QColor(0x1a, 0x1b, 0x26), 3));
        p.setBrush(QColor(0x7a, 0xa2, 0xf7));
        p.drawRoundedRect(badge, 14, 14);
        p.setPen(QColor(0x16, 0x16, 0x1e));
        p.drawText(badge, Qt::AlignCenter, t);
    }
    p.end();
    if (size)
        *size = out.size();
    return out;
}

#include "thumbnails.moc"
