// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#include "ImageReader.h"

#include "Codecs.h"
#include "platform/FileIdentity.h"

#include <QDataStream>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QtEndian>

namespace engineer {
namespace {

FileFormat signature(const QByteArray &bytes)
{
    if (bytes.startsWith("\xff\xd8\xff"))
        return FileFormat::Jpeg;
    if (bytes.startsWith("\x89PNG\r\n\x1a\n"))
        return FileFormat::Png;
    if (bytes.startsWith("GIF87a") || bytes.startsWith("GIF89a"))
        return FileFormat::Gif;
    if (bytes.startsWith("BM"))
        return FileFormat::Bmp;
    if (bytes.startsWith(QByteArrayView("II\x2a\0", 4))
        || bytes.startsWith(QByteArrayView("MM\0\x2a", 4)))
        return FileFormat::Tiff;
    if (bytes.startsWith(QByteArrayView("\0\0\1\0", 4)))
        return FileFormat::Ico;
    if (bytes.startsWith("RIFF") && bytes.mid(8, 4) == "WEBP")
        return FileFormat::WebP;
    if (bytes.mid(4, 4) == "ftyp")
        return FileFormat::Heif;
    if (bytes.startsWith("\xff\x0a")
        || bytes.startsWith(QByteArrayView("\0\0\0\x0cJXL \r\n\x87\n", 12)))
        return FileFormat::JpegXL;
    return FileFormat::Unknown;
}

// Check the marker stream only up to the first scan. A multi-picture JPEG
// may otherwise look like an ordinary photograph to the Qt JPEG handler.
ImportIssue checkJpeg(QFile &file)
{
    const auto size = file.size();
    if (size < 4 || !file.seek(size - 2))
        return ImportIssue::Corrupt;
    if (file.read(2) != "\xff\xd9") {
        // Allow short trailers appended by cameras and editing software.
        if (!file.seek(qMax<qint64>(0, size - 65536)) || !file.read(65536).contains("\xff\xd9"))
            return ImportIssue::Corrupt;
    }
    qint64 offset = 2;
    for (int markers = 0; markers < 65536; ++markers) {
        if (offset > size - 4 || !file.seek(offset))
            return ImportIssue::Corrupt;
        const auto header = file.read(4);
        if (header.size() != 4 || quint8(header.at(0)) != 0xff)
            return ImportIssue::Corrupt;
        const auto marker = quint8(header.at(1));
        if (marker == 0xff) {
            ++offset;
            continue;
        }
        if (marker == 0x01) {
            offset += 2;
            continue;
        }
        const auto length = qFromBigEndian<quint16>(header.constData() + 2);
        if (length < 2 || offset + length + 2 > size)
            return ImportIssue::Corrupt;
        if (marker == 0xda)
            return ImportIssue::None;
        if (marker == 0xe2 && length >= 6 && file.read(4) == QByteArrayView("MPF\0", 4))
            return ImportIssue::MultipleImages;
        offset += length + 2;
    }
    return ImportIssue::TooLarge;
}

// The Qt PNG handler may report an APNG as a single image. Skip chunk payloads.
ImportIssue checkPng(QFile &file, FileSource &source)
{
    bool hasData = false;
    qint64 offset = 8;
    const auto size = file.size();
    int chunks = 0;
    while (offset <= size - 12) {
        if (++chunks > 131072)
            return ImportIssue::TooLarge;
        if (!file.seek(offset))
            return ImportIssue::Unreadable;
        const auto header = file.read(8);
        if (header.size() != 8)
            return ImportIssue::Corrupt;
        const auto length = qFromBigEndian<quint32>(header.constData());
        if (length > size - offset - 12)
            return ImportIssue::Corrupt;
        const auto type = header.mid(4);
        if (offset == 8 && (type != "IHDR" || length != 13))
            return ImportIssue::Corrupt;
        if (type == "acTL")
            return ImportIssue::MultipleImages;
        if (type == "tRNS")
            source.hasAlphaChannel = true;
        if (type == "IDAT" && length > 0)
            hasData = true;
        if (type == "IEND")
            return hasData && !length ? ImportIssue::None : ImportIssue::Corrupt;
        offset += 12LL + length;
    }
    return ImportIssue::Corrupt;
}

// Inspect the first classic TIFF directory before the plugin can select a preview
// or silently return the first page. Keep camera RAW and nested images out.
ImportIssue checkTiff(QFile &file, const QByteArray &head)
{
    if (head.size() < 8 || !file.seek(4))
        return ImportIssue::Corrupt;
    if (head.mid(8, 4) == QByteArrayView("CR\2\0", 4))
        return ImportIssue::Unsupported;
    QDataStream stream(&file);
    const bool little = head.startsWith('I');
    stream.setByteOrder(little ? QDataStream::LittleEndian : QDataStream::BigEndian);
    quint32 offset = 0;
    quint16 count = 0;
    stream >> offset;
    if (offset < 8 || offset > file.size() - 6 || !file.seek(offset))
        return ImportIssue::Corrupt;
    stream >> count;
    if (!count || offset + 6LL + 12LL * count > file.size())
        return ImportIssue::Corrupt;
    for (int i = 0; i < count; ++i) {
        quint16 tag, type;
        quint32 length, value;
        stream >> tag >> type >> length >> value;
        if (stream.status() != QDataStream::Ok)
            return ImportIssue::Corrupt;
        if (tag == 50706 || tag == 33422 || tag == 330)
            return ImportIssue::Unsupported;
        if (tag == 262) {
            const auto photometric = little ? value & 0xffff : value >> 16;
            if (type != 3 || length != 1 || photometric == 32803 || photometric == 34892)
                return ImportIssue::Unsupported;
        }
    }
    quint32 next = 0;
    stream >> next;
    if (stream.status() != QDataStream::Ok)
        return ImportIssue::Corrupt;
    return next ? ImportIssue::MultipleImages : ImportIssue::None;
}

ImportIssue checkIcon(QFile &file, const QByteArray &head, FileSource &source)
{
    if (head.size() < 6 || !file.seek(6))
        return ImportIssue::Corrupt;
    source.iconCount = qFromLittleEndian<quint16>(head.constData() + 4);
    if (!source.iconCount || 6 + 16 * source.iconCount > file.size())
        return ImportIssue::Corrupt;
    int bestArea = 0, bestDepth = 0;
    for (int i = 0; i < source.iconCount; ++i) {
        const auto entry = file.read(16);
        if (entry.size() != 16)
            return ImportIssue::Corrupt;
        const auto *data = entry.constData();
        const int width = data[0] ? quint8(data[0]) : 256;
        const int height = data[1] ? quint8(data[1]) : 256;
        const int depth = qFromLittleEndian<quint16>(data + 6);
        const qint64 length = qFromLittleEndian<quint32>(data + 8);
        const qint64 offset = qFromLittleEndian<quint32>(data + 12);
        if (length < 8 || offset < 6 + 16 * source.iconCount || offset + length > file.size())
            return ImportIssue::Corrupt;
        const int area = width * height;
        if (area > bestArea || (area == bestArea && depth > bestDepth)) {
            bestArea = area;
            bestDepth = depth;
            source.iconIndex = i;
            source.dimensions = { width, height };
        }
    }
    return ImportIssue::None;
}

ImportIssue checkContainer(QFile &file, const QByteArray &head, FileSource &source)
{
    const auto size = file.size();
    switch (source.format) {
    case FileFormat::Tiff:
        return checkTiff(file, head);
    case FileFormat::Ico:
        return checkIcon(file, head, source);
    case FileFormat::Png:
        if (head.size() >= 24
            && quint64(qFromBigEndian<quint32>(head.constData() + 16))
                       * qFromBigEndian<quint32>(head.constData() + 20)
                   > quint64(kMaxPixels))
            return ImportIssue::TooLarge;
        if (head.size() > 25)
            source.hasAlphaChannel = head.at(25) == 4 || head.at(25) == 6;
        return checkPng(file, source);
    case FileFormat::Gif: {
        if (size < 14 || head.size() < 13)
            return ImportIssue::Corrupt;
        const auto width = qFromLittleEndian<quint16>(head.constData() + 6);
        const auto height = qFromLittleEndian<quint16>(head.constData() + 8);
        const auto issue = checkDimensions({ width, height });
        if (issue != ImportIssue::None)
            return issue;
        // The GIF plugin tolerates a missing trailer even after a partial frame.
        if (!file.seek(qMax<qint64>(0, size - 16)) || !file.read(16).trimmed().endsWith(';'))
            return ImportIssue::Corrupt;
        break;
    }
    case FileFormat::WebP:
        if (head.size() < 20 || qFromLittleEndian<quint32>(head.constData() + 4) + 8LL > size)
            return ImportIssue::Corrupt;
        if (head.mid(12, 4) == "VP8X" && head.size() > 20) {
            if (head.at(20) & 0x02)
                return ImportIssue::MultipleImages;
            source.hasAlphaChannel = (head.at(20) & 0x10) != 0;
        } else if (head.mid(12, 4) == "VP8 ") {
            source.hasAlphaChannel = false;
        }
        break;
    case FileFormat::Bmp:
        if (head.size() < 26 || qFromLittleEndian<quint32>(head.constData() + 2) > size
            || qFromLittleEndian<quint32>(head.constData() + 10) >= size)
            return ImportIssue::Corrupt;
        break;
    case FileFormat::Jpeg:
        source.hasAlphaChannel = false;
        return checkJpeg(file);
    default:
        break;
    }
    return ImportIssue::None;
}

ImportIssue readQt(QFile &file, const QByteArray &head, FileSource &source, QImage *pixels)
{
    const auto issue = checkContainer(file, head, source);
    if (issue != ImportIssue::None)
        return issue;
    if (!file.seek(0))
        return ImportIssue::Unreadable;

    QImageReader reader(&file);
    reader.setDecideFormatFromContent(true);
    reader.setAutoTransform(true);
    if (!reader.canRead()) {
        const auto codec = formatName(source.format).toLatin1().toLower();
        return QImageReader::supportedImageFormats().contains(codec) ? ImportIssue::Corrupt
                                                                     : ImportIssue::MissingDecoder;
    }
    if (formatForSuffix(QString::fromLatin1(reader.format())) != source.format)
        return ImportIssue::Corrupt;

    // TIFF's page count must be queried before any size or orientation query.
    if (source.format == FileFormat::Tiff) {
        const int pages = reader.imageCount();
        if (pages != 1)
            return pages > 1 ? ImportIssue::MultipleImages : ImportIssue::Corrupt;
    }
    if (source.format == FileFormat::Ico
        && (reader.imageCount() != source.iconCount || !reader.jumpToImage(source.iconIndex)
            || reader.size() != source.dimensions))
        return ImportIssue::Corrupt;
    source.storedDimensions = reader.size();
    source.hasTransform = reader.transformation() != QImageIOHandler::TransformationNone;
    source.dimensions = reader.effectiveSize();
    if (const auto error = checkDimensions(source.dimensions); error != ImportIssue::None)
        return error;

    if (source.format == FileFormat::Gif || source.format == FileFormat::WebP) {
        const int frames = reader.imageCount();
        if (frames != 1)
            return frames > 1 ? ImportIssue::MultipleImages : ImportIssue::Corrupt;
    }
    if (pixels && (!reader.read(pixels) || pixels->size() != source.dimensions))
        return ImportIssue::Corrupt;
    return ImportIssue::None;
}

ImportIssue inspectFile(QFile &file, FileSource &source, QImage *pixels)
{
    const auto head = file.peek(64);
    if (head.isEmpty())
        return ImportIssue::Corrupt;
    source.format = signature(head);
    if (source.format == FileFormat::Unknown)
        return ImportIssue::Unsupported;
    if (source.bytes > kMaxEncodedBytes)
        return ImportIssue::TooLarge;
    if (source.format == FileFormat::Heif)
        return readHeif(file, source, pixels);
    if (source.format == FileFormat::JpegXL)
        return readJpegXL(file, source, pixels);
    return readQt(file, head, source, pixels);
}

} // namespace

Inspection inspectImage(const QString &path, QImage *pixels, const FileSource *expected)
{
    if (pixels)
        *pixels = {};
    const QFileInfo info(path);
    Inspection result;
    auto &source = result.source;
    source.path = info.absoluteFilePath();
    source.name = info.fileName();
    QFile file(source.path);
    if (!info.isFile() || !file.open(QIODevice::ReadOnly)) {
        result.issue = info.isDir() ? ImportIssue::Directory : ImportIssue::Unreadable;
        return result;
    }
    source.identity = fileIdentity(file, info);
    source.bytes = file.size();
    source.modified = file.fileTime(QFileDevice::FileModificationTime).toUTC();
    if (expected
        && (source.identity != expected->identity || source.bytes != expected->bytes
            || source.modified != expected->modified)) {
        result.issue = ImportIssue::Changed;
        return result;
    }
    result.issue = inspectFile(file, source, pixels);
    if (result.issue == ImportIssue::None) {
        source.mismatchedSuffix =
            !info.suffix().isEmpty() && formatForSuffix(info.suffix()) != source.format;
        const QFileInfo after(file);
        if (after.size() != source.bytes || after.lastModified().toUTC() != source.modified
            || (expected
                && (source.format != expected->format || source.dimensions != expected->dimensions
                    || source.iconIndex != expected->iconIndex
                    || source.iconCount != expected->iconCount)))
            result.issue = ImportIssue::Changed;
    }
    if (result.issue != ImportIssue::None && pixels)
        *pixels = {};
    return result;
}

} // namespace engineer
