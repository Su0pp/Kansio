#pragma once

#include <QImage>
#include <QMimeType>
#include <QString>

namespace ThumbExtra {
// Kansio's own previews (embedded document thumbnails, program icons, fonts, …);
// null when it has nothing for this kind of file.
QImage make(const QString &path, const QMimeType &mime, int size);
// Last resorts when no system thumbnailer handled the file (ffmpeg, pdftoppm).
QImage fallback(const QString &path, const QMimeType &mime, int size);
}
