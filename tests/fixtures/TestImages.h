#pragma once

#include <QBuffer>
#include <QDataStream>
#include <QFile>
#include <QImage>
#include <QString>
#include <QtEndian>

namespace fixtures {

inline bool transparentPng(const QString &path)
{
    QImage image(64, 32, QImage::Format_RGBA8888);
    image.fill(Qt::transparent);
    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < 32; ++x)
            image.setPixelColor(x, y, Qt::red);
    return image.save(path, "png");
}

inline QByteArray grayTiff(int pages, quint16 orientation = 1)
{
    QByteArray bytes;
    QDataStream stream(&bytes, QIODevice::WriteOnly);
    stream.setByteOrder(QDataStream::LittleEndian);
    stream << quint16(0x4949) << quint16(42) << quint32(8);
    for (int i = 0; i < pages; ++i) {
        const quint32 width = 8 + i * 4, height = width / 2;
        const quint32 pos = quint32(bytes.size()) + 2 + 12 * 10 + 4;
        stream << quint16(10);
        auto tag = [&](quint16 id, quint16 type, quint32 value) {
            stream << id << type << quint32(1) << value;
        };
        tag(256, 4, width);
        tag(257, 4, height);
        tag(258, 3, 8);
        tag(259, 3, 1);
        tag(262, 3, 1);
        tag(273, 4, pos);
        tag(274, 3, orientation);
        tag(277, 3, 1);
        tag(278, 4, height);
        tag(279, 4, width * height);
        stream << quint32(i + 1 < pages ? pos + width * height : 0);
        for (quint32 n = 0; n < width * height; ++n)
            stream << quint8(n == 0 ? 255 : 37);
    }
    return bytes;
}

inline bool write(const QString &path, const QByteArray &bytes)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.flush();
}

inline QByteArray encoded(const char *format, QSize size = { 48, 24 })
{
    QImage input(size, QImage::Format_RGB32);
    input.fill(Qt::red);
    QBuffer buffer;
    buffer.open(QIODevice::WriteOnly);
    if (!input.save(&buffer, format))
        return {};
    return buffer.data();
}

// Two red pixels. Repeating the single frame creates a two-frame GIF.
inline QByteArray gif(bool animated = false)
{
    const auto colorTable = QByteArray::fromHex("47494638396102000100800000ff0000000000");
    const auto frame = QByteArray::fromHex("2c0000000002000100000202040a00");
    return colorTable + frame + (animated ? frame : QByteArray()) + ';';
}

// A single pixel that changes from red to blue, with valid APNG chunk checksums.
inline QByteArray animatedPng()
{
    return QByteArray::fromHex(
        "89504e470d0a1a0a0000000d4948445200000001000000010802000000907753de00000008616354"
        "4c0000000200000000f38d93700000001a6663544c00000000000000010000000100000000000000"
        "00000100020000546c61680000000c49444154789c63f8cfc0000003010100c9fe92ef0000001a66"
        "63544c0000000100000001000000010000000000000000000100020000cf1f8bbc00000010666441"
        "5400000002789c636060f80f000103010068bfedf40000000049454e44ae426082");
}

inline QByteArray animatedWebP()
{
    const auto chunk = [](const QByteArray &name, const QByteArray &payload) {
        QByteArray result = name + QByteArray(4, '\0') + payload;
        qToLittleEndian<quint32>(quint32(payload.size()), result.data() + 4);
        if (payload.size() & 1)
            result.append('\0');
        return result;
    };
    const auto header = chunk("VP8X", QByteArray::fromHex("02000000010000000000"));
    const auto frame = chunk("ANMF", QByteArray::fromHex("00000000000001000000000064000000")
                                         + encoded("webp", { 2, 1 }).mid(12));
    return chunk("RIFF", "WEBP" + header + chunk("ANIM", QByteArray(6, '\0')) + frame + frame);
}

inline QString heif(const QString &name)
{
    return QStringLiteral(HEIF_TEST_DATA "/") + name;
}

inline QString jxl(const QString &name)
{
    return QStringLiteral(LOCAL_TEST_DATA "/") + name;
}

} // namespace fixtures
