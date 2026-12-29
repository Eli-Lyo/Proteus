#pragma once

#include <QBuffer>
#include <QColorSpace>
#include <QDataStream>
#include <QImage>
#include <QScopeGuard>

#include <miniz.h>

namespace proFixtures {

// Full-canvas composite. The first row is red, half-transparent green and
// transparent. The second row includes low-order 16-bit sample information.
inline QByteArray psd(int depth = 8, bool alpha = true, bool grayscale = false, int compression = 1,
                      bool merged = true, bool large = false)
{
    QByteArray result, resources;
    QDataStream file(&result, QIODevice::WriteOnly);
    QDataStream blocks(&resources, QIODevice::WriteOnly);
    const auto resource = [&](quint16 id, const QByteArray &data) {
        blocks.writeRawData("8BIM", 4);
        blocks << id << quint16(0) << quint32(data.size());
        blocks.writeRawData(data.data(), data.size());
        if (data.size() % 2)
            blocks << quint8(0);
    };
    const QColorSpace srgb(QColorSpace::SRgb);
    const auto profile = grayscale ? QColorSpace(srgb.whitePoint(), srgb.transferFunction()) : srgb;
    resource(1039, profile.iccProfile());
    QByteArray version;
    QDataStream info(&version, QIODevice::WriteOnly);
    info << quint32(1) << quint8(merged) << quint32(0) << quint32(0) << quint32(1);
    resource(1057, version);

    const int colors = grayscale ? 1 : 3;
    const int planes = colors + int(alpha);
    file.writeRawData("8BPS", 4);
    file << quint16(large ? 2 : 1) << quint32(0) << quint16(0) << quint16(planes) << quint32(2)
         << quint32(3) << quint16(depth) << quint16(grayscale ? 1 : 3) << quint32(0)
         << quint32(resources.size());
    file.writeRawData(resources.data(), resources.size());
    if (large)
        file << quint32(0);
    file << quint32(0) << quint16(compression);

    constexpr quint16 values[4][6] = { { 65535, 0, 0, 513, 257, 51200 },
                                       { 0, 65535, 0, 415, 1234, 43210 },
                                       { 0, 0, 65535, 16, 61445, 40810 },
                                       { 65535, 32768, 0, 65535, 65535, 65535 } };
    QByteArray pixels;
    QDataStream rows(&pixels, QIODevice::WriteOnly);
    for (int plane = 0; plane < planes; ++plane) {
        for (int y = 0; y < 2; ++y) {
            if (compression == 1) {
                if (large)
                    file << quint16(0);
                file << quint16(1 + 3 * depth / 8);
                rows << quint8(3 * depth / 8 - 1);
            }
            int previous = 0;
            for (int x = 0; x < 3; ++x) {
                const int i = y * 3 + x;
                const auto v = values[plane == colors ? 3 : plane][i];
                const int a = plane != colors && alpha ? values[3][i] : 65535;
                int value = int((quint64(v) * a + 32767) / 65535) + 65535 - a;
                if (depth == 8)
                    value = (value + 128) / 257;
                const int sample = compression == 3 ? value - previous : value;
                previous = value;
                if (depth == 8)
                    rows << quint8(sample);
                else
                    rows << quint16(sample);
            }
        }
    }
    if (compression >= 2)
        pixels = qCompress(pixels).mid(4);
    file.writeRawData(pixels.data(), pixels.size());
    return result;
}

inline QByteArray drawing(bool kra, bool merged = true, bool wrongSize = false)
{
    QImage image(3, 2, QImage::Format_RGBA8888);
    image.fill(Qt::transparent);
    image.setPixelColor(0, 0, Qt::red);
    image.setPixelColor(1, 0, QColor(0, 255, 0, 128));
    image.setColorSpace(QColorSpace::SRgb);
    QByteArray png;
    QBuffer buffer(&png);
    if (!buffer.open(QIODevice::WriteOnly) || !image.save(&buffer, "png"))
        return {};
    mz_zip_archive zip{};
    if (!mz_zip_writer_init_heap(&zip, 0, 4096))
        return {};
    const auto close = qScopeGuard([&] { mz_zip_writer_end(&zip); });
    const auto add = [&](const char *name, const QByteArray &data) {
        return mz_zip_writer_add_mem(&zip, name, data.constData(), size_t(data.size()), 0);
    };
    QByteArray xml =
        kra ? "<!DOCTYPE DOC PUBLIC '-//KDE//DTD krita 2.0//EN' 'krita-2.0.dtd'>"
              "<DOC><IMAGE width='3' height='2' name='Test'><layers/></IMAGE></DOC>"
            : "<image w='3' h='2'><stack><layer src='data/layer.png'/></stack></image>";
    if (wrongSize)
        xml.replace("'3'", "'4'");
    if (!add("mimetype", kra ? "application/x-krita" : "image/openraster")
        || !add(kra ? "maindoc.xml" : "stack.xml", xml) || (!kra && !add("data/layer.png", png))
        || !add(kra ? "preview.png" : "Thumbnails/thumbnail.png", png)
        || (merged && !add("mergedimage.png", png)))
        return {};
    void *bytes = nullptr;
    size_t size = 0;
    if (!mz_zip_writer_finalize_heap_archive(&zip, &bytes, &size))
        return {};
    const auto free = qScopeGuard([&] { mz_free(bytes); });
    return QByteArray(static_cast<const char *>(bytes), qsizetype(size));
}

} // namespace proFixtures
