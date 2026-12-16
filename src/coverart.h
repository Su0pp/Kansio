#pragma once

#include <QByteArray>
#include <QString>

// Embedded album art, read straight from the file (no TagLib/ffmpeg needed):
//   ID3v2.2/2.3/2.4 APIC/PIC  - mp3, and ID3 chunks in wav/aiff
//   FLAC PICTURE block         - flac
//   METADATA_BLOCK_PICTURE     - ogg vorbis, opus (and old COVERART)
//   covr atom                  - m4a / mp4 / aac / alac
// Falls back to cover.jpg / folder.jpg / front.png ... in the same folder.
namespace CoverArt {
// Encoded image bytes (jpeg/png/...), or empty.
QByteArray extract(const QString &path);
}
