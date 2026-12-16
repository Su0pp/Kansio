#pragma once

#include <QImage>
#include <QQuickAsyncImageProvider>
#include <QQuickImageProvider>
#include <QThreadPool>

// Thumbnails following the freedesktop.org thumbnail spec, so the cache in
// ~/.cache/thumbnails is shared with Nautilus, Thunar, Dolphin, GIMP ...
//
// Images Qt can decode are thumbnailed in-process; everything else goes through
// the system's *.thumbnailer entries (ffmpegthumbnailer for videos, evince/papers
// for PDFs, gnome-font-viewer for fonts, ...) when they're installed.
namespace Thumbnails {
// Returns the cached or newly made thumbnail (unscaled, up to `size` px), or a null image.
QImage get(const QString &path, int size);
// Only what's already in the cache (never generates). Safe to call on the GUI thread.
QImage cached(const QString &path, int size);
}

// image://dragicon/<count>/<glyph codepoint hex>/<rrggbb>/<percent-encoded path>
class DragIconProvider : public QQuickImageProvider
{
public:
    DragIconProvider() : QQuickImageProvider(QQuickImageProvider::Image) {}
    QImage requestImage(const QString &id, QSize *size, const QSize &requestedSize) override;
};

// QML: Image { source: Fs.thumbUrl(path, mtime, radiusPercent) }
class ThumbnailProvider : public QQuickAsyncImageProvider
{
public:
    ThumbnailProvider();
    QQuickImageResponse *requestImageResponse(const QString &id, const QSize &requestedSize) override;

private:
    QThreadPool m_pool;
    QThreadPool m_slowPool; // phones and network shares: one at a time
};
