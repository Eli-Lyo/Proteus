// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#include "Drawing.h"
#include "../StudioRead.h"
#include "engines/image/ImageEncoder.h"

#include <QColorSpace>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImageReader>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPdfWriter>
#include <QScopeGuard>
#include <QSvgGenerator>
#include <cstdio>

using namespace Qt::StringLiterals;
namespace vectorTool {
namespace {
using F = engineer::FileFormat;

Error load(const QString &path, const QString &suffix, Drawing &drawing)
{
    const QFileInfo info(path);
    QFile input(path);
    if (!info.isAbsolute() || !info.isFile() || !input.open(QIODevice::ReadOnly))
        return Error::Read;
    QByteArray bytes;
    const auto status = engineer::studio::readFile(input, MaxBytes, bytes);
    if (status == engineer::studio::ReadStatus::TooLarge)
        return Error::TooLarge;
    if (status != engineer::studio::ReadStatus::Ok)
        return Error::Read;
    if (bytes.isEmpty())
        return Error::Invalid;
    if (suffix == u"svg")
        return svg(bytes, drawing);
    if (suffix == u"eps")
        return eps(bytes, drawing);
    if (suffix == u"emf" || suffix == u"wmf")
        return meta(bytes, suffix == u"emf", drawing);
    return Error::Unsupported;
}

bool exportSvg(QFile &out, const Drawing &drawing)
{
    QSvgGenerator generator;
    generator.setOutputDevice(&out);
    generator.setResolution(96);
    generator.setSize(drawing.size);
    generator.setViewBox(QRect(QPoint(), drawing.size));
    QPainter p(&generator);
    if (!p.isActive())
        return false;
    drawing.paint(p, drawing.size);
    return p.end();
}

bool exportPdf(QFile &out, const Drawing &drawing)
{
    QPdfWriter writer(&out);
    writer.setCreator(u"Engineer Vector Graphics"_s);
    writer.setResolution(96);
    const QPageSize page(QSizeF(drawing.size) * 0.75, QPageSize::Point, {}, QPageSize::ExactMatch);
    if (!writer.setPageLayout(
            QPageLayout(page, QPageLayout::Portrait, QMarginsF(), QPageLayout::Point)))
        return false;
    QPainter p(&writer);
    if (!p.isActive())
        return false;
    drawing.paint(p, { writer.width(), writer.height() });
    return p.end();
}

Error save(const QString &path, F format, const Drawing &drawing, int dpi)
{
    QFile out(path);
    if (!out.open(QIODevice::ReadWrite | QIODevice::NewOnly))
        return Error::Write;
    auto discard = qScopeGuard([&] { out.remove(); });
    QSize size;
    if (format == F::Pdf || format == F::Svg) {
        if (!(format == F::Pdf ? exportPdf(out, drawing) : exportSvg(out, drawing)))
            return Error::Write;
    } else {
        size = (drawing.size * (dpi / 96.0)).expandedTo(QSize(1, 1));
        if (!validSize(size))
            return Error::TooLarge;
        QImage image(size, QImage::Format_ARGB32_Premultiplied);
        if (image.isNull())
            return Error::TooLarge;
        image.setColorSpace(QColorSpace::SRgb);
        image.setDotsPerMeterX(qRound(dpi / 0.0254));
        image.setDotsPerMeterY(qRound(dpi / 0.0254));
        image.fill(Qt::transparent);
        QPainter painter(&image);
        if (!painter.isActive())
            return Error::Write;
        drawing.paint(painter, size);
        if (!painter.end() || !engineer::encodeImage(out, image, format))
            return Error::Write;
    }
    if (!out.flush() || out.size() <= 0 || out.error() != QFile::NoError)
        return Error::Write;
    if (out.size() > (format == F::Svg ? MaxBytes : format == F::Pdf ? 256LL << 20 : 512LL << 20))
        return Error::TooLarge;
    out.close();
    if (format == F::Svg) {
        Drawing verify;
        if (load(path, u"svg"_s, verify) != Error::None || verify.size != drawing.size)
            return Error::Verify;
    } else if (format == F::Pdf) {
        // The host additionally runs the bundled PDFium worker on the result.
        QFile reader(path);
        if (!reader.open(QIODevice::ReadOnly) || reader.read(5) != "%PDF-"
            || !reader.seek(qMax(0LL, reader.size() - 64)) || !reader.readAll().contains("%%EOF"))
            return Error::Verify;
    } else if (!engineer::validateImage(path, format, size))
        return Error::Verify;
    discard.dismiss();
    return Error::None;
}

Error run(const QStringList &args)
{
    const bool probe = args.size() == 3 && args.at(1) == u"--probe";
    if (!probe && !(args.size() == 8 && args.at(1) == u"--convert"))
        return Error::Invalid;
    const auto &path = args.at(2);
    const auto suffix = QFileInfo(path).suffix().toLower();
    Drawing drawing;
    if (const auto result = load(path, suffix, drawing); result != Error::None)
        return result;
    if (!validSize(drawing.size))
        return Error::TooLarge;
    if (probe) {
        const QJsonObject info{ { u"suffix"_s, suffix },
                                { u"width"_s, drawing.size.width() },
                                { u"height"_s, drawing.size.height() } };
        const auto bytes = QJsonDocument(info).toJson(QJsonDocument::Compact);
        std::fwrite(bytes.constData(), 1, size_t(bytes.size()), stdout);
        return Error::None;
    }
    const QFileInfo dest(args.at(4));
    const auto &extension = args.at(3);
    const int dpi = args.at(5).toInt();
    if (!dest.isAbsolute() || dest.exists() || dest.isSymLink() || dest.suffix() != extension)
        return Error::Write;
    if (dpi < 36 || dpi > 600 || drawing.size != QSize(args.at(6).toInt(), args.at(7).toInt()))
        return Error::Invalid;
    const auto target = engineer::formatForSuffix(extension);
    if (extension == suffix
        || (target != F::Svg && target != F::Pdf && !engineer::imageTargets().contains(target)))
        return Error::Unsupported;
    if (const auto err = save(args.at(4), target, drawing, dpi); err != Error::None)
        return err;
    std::puts("verified");
    return Error::None;
}
} // namespace
} // namespace vectorTool

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    QImageReader::setAllocationLimit(512);
    try {
        return int(vectorTool::run(app.arguments()));
    } catch (const std::bad_alloc &) {
        return int(vectorTool::Error::TooLarge);
    } catch (...) {
        return int(vectorTool::Error::Invalid);
    }
}
