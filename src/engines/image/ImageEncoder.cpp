// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#include "ImageEncoder.h"

#include <QBuffer>
#include <QColorSpace>
#include <QDataStream>
#include <QImageReader>
#include <QImageWriter>
#include <QPainter>

#include <array>

using namespace Qt::StringLiterals;

namespace engineer {
namespace {

constexpr std::array iconSizes{ 256, 48, 32, 16 };

// Estimate local detail without converting or copying the image. Smooth gradients
// and large flat areas have small residuals after a two-dimensional prediction.
// Keep Qt's normal compression on those images, especially text and diagrams.
bool texturedPng(const QImage &image)
{
    constexpr int grid = 32;
    if (image.depth() < 24 || image.width() < grid || image.height() < grid
        || qint64(image.width()) * image.height() < 512 * 512)
        return false;
    const auto sample = [](int i, int extent) {
        return 1 + int(qint64(2 * i + 1) * (extent - 1) / (2 * grid));
    };
    int textured = 0;
    for (int row = 0; row < grid; ++row) {
        const int y = sample(row, image.height());
        for (int column = 0; column < grid; ++column) {
            const int x = sample(column, image.width());
            const int predicted = qGray(image.pixel(x - 1, y)) + qGray(image.pixel(x, y - 1))
                                  - qGray(image.pixel(x - 1, y - 1));
            if (qAbs(qGray(image.pixel(x, y)) - predicted) >= 3)
                ++textured;
        }
    }
    return textured >= grid * grid / 4;
}

// The PNG writer streams chunks. A failed write interrupts the encoder before
// it finishes the image. The output manager discards the incomplete staging file.
class PngSink final : public QIODevice {
public:
    PngSink(QIODevice &device, const std::atomic_bool &stop)
        : m_device(device)
        , m_stop(stop)
    {
        open(QIODevice::WriteOnly | QIODevice::Unbuffered);
    }

    bool isSequential() const override
    {
        return true;
    }

private:
    qint64 readData(char *, qint64) override
    {
        return -1;
    }

    qint64 writeData(const char *data, qint64 size) override
    {
        return m_stop ? -1 : m_device.write(data, size);
    }

    QIODevice &m_device;
    const std::atomic_bool &m_stop;
};

// PNG payloads keep the alpha channel and allow multiple sizes in one Windows icon.
bool writeIcon(QIODevice &device, const QImage &pixels)
{
    QDataStream entries(&device);
    entries.setByteOrder(QDataStream::LittleEndian);
    entries << quint16(0) << quint16(1) << quint16(iconSizes.size());
    quint32 offset = 6 + 16 * quint32(iconSizes.size());
    QByteArray payloads;
    for (const int side : iconSizes) {
        QImage canvas(side, side, QImage::Format_ARGB32_Premultiplied);
        canvas.fill(Qt::transparent);
        auto size = pixels.size().scaled(side, side, Qt::KeepAspectRatio);
        size = size.expandedTo({ 1, 1 });
        const auto scaled = pixels.scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        if (scaled.isNull() || canvas.isNull())
            return false;
        QPainter painter(&canvas);
        painter.drawImage((side - size.width()) / 2, (side - size.height()) / 2, scaled);
        painter.end();
        canvas.setColorSpace(pixels.colorSpace());
        QBuffer buffer;
        if (!buffer.open(QIODevice::WriteOnly) || !QImageWriter(&buffer, "png").write(canvas))
            return false;
        const quint8 dimension = side == 256 ? 0 : quint8(side);
        const auto length = quint32(buffer.size());
        entries << dimension << dimension << quint8(0) << quint8(0) << quint16(1) << quint16(32)
                << length << offset;
        payloads.append(buffer.data());
        offset += length;
    }
    return entries.status() == QDataStream::Ok && device.write(payloads) == payloads.size();
}

QByteArray codec(FileFormat target)
{
    return formatName(target).toLatin1().toLower();
}

} // namespace

QList<FileFormat> imageTargets()
{
    const auto writers = QImageWriter::supportedImageFormats();
    const auto readers = QImageReader::supportedImageFormats();
    QList<FileFormat> targets;
    for (const auto format : { FileFormat::Jpeg, FileFormat::Png, FileFormat::WebP, FileFormat::Bmp,
                               FileFormat::Tiff, FileFormat::Ico }) {
        const auto name = codec(format);
        const auto writer = format == FileFormat::Ico ? QByteArray("png") : name;
        if (writers.contains(writer) && readers.contains(name))
            targets.append(format);
    }
    return targets;
}

bool encodeImage(QIODevice &device, const QImage &pixels, FileFormat target)
{
    if (pixels.isNull())
        return false;
    if (target == FileFormat::Ico)
        return writeIcon(device, pixels);

    QImage image = pixels;
    if ((target == FileFormat::Jpeg || target == FileFormat::Bmp) && pixels.hasAlphaChannel()) {
        image = QImage(pixels.size(), QImage::Format_RGB32);
        if (image.isNull())
            return false;
        image.setColorSpace(pixels.colorSpace());
        image.fill(Qt::white);
        QPainter painter(&image);
        painter.drawImage(0, 0, pixels);
    }
    QImageWriter writer(&device, codec(target));
    if (target == FileFormat::Jpeg)
        writer.setQuality(90);
    else if (target == FileFormat::Png && texturedPng(image))
        writer.setCompression(12); // Fast lossless compression on Qt's 0–100 scale.
    return writer.write(image);
}

bool encodeImageCancelable(QIODevice &device, const QImage &pixels, FileFormat target,
                           const std::atomic_bool &stop, decltype(&encodeImage) encoder)
{
    if (stop)
        return false;
    if (target != FileFormat::Png)
        return encoder(device, pixels, target);
    PngSink sink(device, stop);
    return encoder(sink, pixels, target) && !stop;
}

bool validateImage(const QString &path, FileFormat target, QSize expected)
{
    QImageReader reader(path);
    reader.setDecideFormatFromContent(true);
    reader.setAutoTransform(true);
    if (!reader.canRead() || formatForSuffix(QString::fromLatin1(reader.format())) != target)
        return false;
    if (target == FileFormat::Ico) {
        if (reader.imageCount() != int(iconSizes.size()))
            return false;
        int i = 0;
        for (const int side : iconSizes) {
            if (!reader.jumpToImage(i++) || reader.read().size() != QSize(side, side))
                return false;
        }
        return true;
    }
    if (target == FileFormat::Tiff && reader.imageCount() != 1)
        return false;
    if (reader.transformation() != QImageIOHandler::TransformationNone
        || reader.effectiveSize() != expected)
        return false;
    const auto decoded = reader.read();
    return !decoded.isNull() && decoded.size() == expected;
}

} // namespace engineer
