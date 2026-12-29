// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#include "PdfTools.h"

#include <fpdf_edit.h>
#include <fpdf_ppo.h>
#include <fpdf_save.h>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QImageWriter>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QScopeGuard>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <type_traits>
#include <utility>

using namespace Qt::StringLiterals;

namespace {

constexpr qint64 maxPdf = 256LL << 20;
constexpr qint64 maxPixels = 67108864;
constexpr int maxPages = 10000;

enum Error { Ok = 0, Read = 1, Invalid = 2, Restricted = 3, Write = 5, Limit = 6 };

using Document =
    std::unique_ptr<std::remove_pointer_t<FPDF_DOCUMENT>, decltype(&FPDF_CloseDocument)>;
using Page = std::unique_ptr<std::remove_pointer_t<FPDF_PAGE>, decltype(&FPDF_ClosePage)>;
using Bitmap = std::unique_ptr<std::remove_pointer_t<FPDF_BITMAP>, decltype(&FPDFBitmap_Destroy)>;
using Object =
    std::unique_ptr<std::remove_pointer_t<FPDF_PAGEOBJECT>, decltype(&FPDFPageObj_Destroy)>;

struct Input {
    // Keep the mapped PDF alive until after PDFium closes the document.
    QFile file;
    Document doc{ nullptr, FPDF_CloseDocument };
    int count = 0;

    Error open(const QString &path)
    {
        file.setFileName(path);
        if (!file.open(QIODevice::ReadOnly) || file.size() < 8)
            return Read;
        if (file.size() > maxPdf)
            return Limit;
        const auto data = file.map(0, file.size());
        if (!data)
            return Read;
        doc.reset(FPDF_LoadMemDocument64(data, size_t(file.size()), nullptr));
        if (!doc)
            return FPDF_GetLastError() == FPDF_ERR_PASSWORD ? Restricted : Read;
        count = FPDF_GetPageCount(doc.get());
        if (count < 1)
            return Read;
        if (count > maxPages)
            return Limit;
        if (!(FPDF_GetDocPermissions(doc.get()) & 0x10))
            return Restricted;
        return Ok;
    }
};

// Every result is a newly created file. A failed job only rolls back files
// opened by this invocation, never a pre-existing file at the requested path.
struct Outputs {
    QStringList created;
    qint64 remaining = 2LL << 30;

    bool create(QFile &file)
    {
        if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly))
            return false;
        created.append(file.fileName());
        return true;
    }

    Error finish(QFile &file)
    {
        if (!file.flush() || file.error() != QFile::NoError || file.size() <= 0)
            return Write;
        remaining -= file.size();
        file.close();
        return remaining < 0 ? Limit : Ok;
    }
};

struct PdfWriter final : FPDF_FILEWRITE {
    QFile file;
    Error failure = Ok;

    explicit PdfWriter(const QString &path)
        : file(path)
    {
        version = 1;
        WriteBlock = [](FPDF_FILEWRITE *base, const void *data, unsigned long size) -> int {
            auto &out = *static_cast<PdfWriter *>(base);
            if (out.failure != Ok)
                return 0;
            if (out.file.pos() + size > maxPdf)
                out.failure = Limit;
            else if (out.file.write(static_cast<const char *>(data), size) != size)
                out.failure = Write;
            return out.failure == Ok;
        };
    }
};

Error savePdf(FPDF_DOCUMENT doc, int expected, const QString &path, Outputs &outputs)
{
    PdfWriter writer(path);
    if (!doc || FPDF_GetPageCount(doc) != expected || !outputs.create(writer.file))
        return Write;
    const bool saved = FPDF_SaveAsCopy(doc, &writer, FPDF_NO_INCREMENTAL);
    if (writer.failure != Ok)
        return writer.failure;
    if (!saved)
        return Write;
    if (const auto error = outputs.finish(writer.file))
        return error;
    Input check;
    if (check.open(path) != Ok || check.count != expected)
        return Write;
    for (int i = 0; i < expected; ++i) {
        Page page(FPDF_LoadPage(check.doc.get(), i), FPDF_ClosePage);
        if (!page || !(FPDF_GetPageWidthF(page.get()) > 0 && FPDF_GetPageHeightF(page.get()) > 0))
            return Write;
    }
    return Ok;
}

// Parse one-based inclusive ranges once. Pass only validated zero-based
// indices to PDFium, with no opportunity for duplicate output names.
QList<int> selectedPages(const QString &range, int count)
{
    QList<int> pages;
    if (range.isEmpty()) {
        for (int i = 0; i < count; ++i)
            pages.append(i);
        return pages;
    }
    const QRegularExpression item(uR"(^([0-9]{1,5})(?:\s*-\s*([0-9]{1,5}))?$)"_s);
    int last = 0;
    for (const auto &part : range.split(u',')) {
        const auto match = item.match(part.trimmed());
        if (!match.hasMatch())
            return {};
        const int first = match.captured(1).toInt();
        const int end = match.hasCaptured(2) ? match.captured(2).toInt() : first;
        if (first <= last || end < first || end > count)
            return {};
        for (int n = first; n <= end; ++n)
            pages.append(n - 1);
        last = end;
    }
    return pages;
}

Error renderPage(FPDF_DOCUMENT doc, int i, int dpi, const QString &path, bool jpeg,
                 Outputs &outputs)
{
    Page page(FPDF_LoadPage(doc, i), FPDF_ClosePage);
    if (!page)
        return Read;
    const double x = FPDF_GetPageWidthF(page.get()) * (dpi / 72.0);
    const double y = FPDF_GetPageHeightF(page.get()) * (dpi / 72.0);
    if (!(x > 0 && x <= 65535 && y > 0 && y <= 65535))
        return Limit;
    const int width = qMax(1, qRound(x)), height = qMax(1, qRound(y));
    if (qint64(width) * height > maxPixels)
        return Limit;
    QImage image(width, height, QImage::Format_RGB32);
    if (image.isNull())
        return Limit;
    image.fill(Qt::white);
    const int dpm = qRound(dpi / .0254);
    image.setDotsPerMeterX(dpm);
    image.setDotsPerMeterY(dpm);
    // QImage RGB32 is BGRx on the supported little-endian Windows target.
    Bitmap bitmap(FPDFBitmap_CreateEx(width, height, FPDFBitmap_BGRx, image.bits(),
                                      int(image.bytesPerLine())),
                  FPDFBitmap_Destroy);
    if (!bitmap)
        return Limit;
    FPDF_RenderPageBitmap(bitmap.get(), page.get(), 0, 0, width, height, 0, FPDF_ANNOT);
    bitmap.reset();
    page.reset();
    QFile file(path);
    if (!outputs.create(file))
        return Write;
    const auto format = jpeg ? "jpeg"_ba : "png"_ba;
    QImageWriter writer(&file, format);
    if (jpeg)
        writer.setQuality(90);
    if (!writer.write(image))
        return Write;
    if (const auto error = outputs.finish(file))
        return error;
    const auto expected = image.size();
    image = {};
    const auto check = QImageReader(path, format).read();
    return !check.isNull() && check.size() == expected ? Ok : Write;
}

// Build pages directly from normalized PNGs. PDFium owns the bitmap storage,
// and the original pixel grid is independent of its physical display size.
Error appendImage(FPDF_DOCUMENT doc, int index, const QString &path, int dpi, qint64 &budget)
{
    QImageReader reader(path, "png");
    reader.setAutoDetectImageFormat(false);
    const auto size = reader.size();
    if (size.isEmpty() || QFileInfo(path).size() > (512LL << 20))
        return Read;
    const qint64 pixels = qint64(size.width()) * size.height();
    if (pixels > budget || size.width() > 65535 || size.height() > 65535)
        return Limit;
    budget -= pixels;
    auto image = reader.read();
    if (image.isNull() || image.size() != size)
        return Read;
    const bool alpha = image.hasAlphaChannel();
    image.convertTo(alpha ? QImage::Format_ARGB32 : QImage::Format_RGB32);
    if (image.isNull())
        return Limit;
    const double w = size.width() * 72.0 / dpi;
    const double h = size.height() * 72.0 / dpi;
    Page page(FPDFPage_New(doc, index, w, h), FPDF_ClosePage);
    Object object(FPDFPageObj_NewImageObj(doc), FPDFPageObj_Destroy);
    Bitmap bitmap(FPDFBitmap_Create(size.width(), size.height(), alpha), FPDFBitmap_Destroy);
    if (!page || !object || !bitmap)
        return Write;
    const int stride = FPDFBitmap_GetStride(bitmap.get());
    auto *buffer = static_cast<uchar *>(FPDFBitmap_GetBuffer(bitmap.get()));
    if (!buffer || stride < size.width() * 4)
        return Write;
    for (int y = 0; y < size.height(); ++y)
        std::memcpy(buffer + qint64(y) * stride, image.constScanLine(y), size_t(size.width()) * 4);
    image = {};
    if (!FPDFImageObj_SetBitmap(nullptr, 0, object.get(), bitmap.get())
        || !FPDFImageObj_SetMatrix(object.get(), w, 0, 0, h, 0, 0)
        || !FPDFPage_InsertObject(page.get(), object.release())
        || !FPDFPage_GenerateContent(page.get()))
        return Write;
    return Ok;
}

Error combine(const QStringList &paths, bool images, const QString &output, int dpi,
              Outputs &outputs, int &count)
{
    Document doc(FPDF_CreateNewDocument(), FPDF_CloseDocument);
    if (!doc)
        return Write;
    qint64 budget = maxPixels;
    for (const auto &path : paths) {
        if (images) {
            if (const auto error = appendImage(doc.get(), count, path, dpi, budget))
                return error;
            ++count;
        } else {
            Input pdf;
            if (const auto error = pdf.open(path))
                return error;
            if (pdf.count > maxPages - count)
                return Limit;
            if (!FPDF_ImportPages(doc.get(), pdf.doc.get(), nullptr, count))
                return Read;
            count += pdf.count;
        }
    }
    return savePdf(doc.get(), count, output, outputs);
}

Error convert(const QString &path, const QString &action, const QString &output,
              const QString &range, int dpi, Outputs &outputs, int &count)
{
    Input pdf;
    if (const auto error = pdf.open(path))
        return error;
    const auto pages = selectedPages(range, pdf.count);
    if (pages.isEmpty())
        return Invalid;
    count = int(pages.size());
    if (action == u"extract") {
        Document doc(FPDF_CreateNewDocument(), FPDF_CloseDocument);
        if (!doc
            || !FPDF_ImportPagesByIndex(doc.get(), pdf.doc.get(), pages.constData(),
                                        static_cast<unsigned long>(count), 0))
            return Read;
        return savePdf(doc.get(), count, output, outputs);
    }
    const bool split = action == u"split";
    const bool jpeg = action == u"jpeg";
    const auto suffix = split ? u"pdf"_s : jpeg ? u"jpg"_s : u"png"_s;
    const QDir dir(output);
    for (int i : pages) {
        const auto name = u"page-%1.%2"_s.arg(i + 1, 4, 10, u'0').arg(suffix);
        if (split) {
            Document doc(FPDF_CreateNewDocument(), FPDF_CloseDocument);
            if (!doc || !FPDF_ImportPagesByIndex(doc.get(), pdf.doc.get(), &i, 1, 0))
                return Read;
            if (const auto error = savePdf(doc.get(), 1, dir.filePath(name), outputs))
                return error;
        } else if (const auto error =
                       renderPage(pdf.doc.get(), i, dpi, dir.filePath(name), jpeg, outputs)) {
            return error;
        }
    }
    return Ok;
}

} // namespace

int runPdfJob(const QString &manifest)
{
    QFile file(manifest);
    if (!QFileInfo(manifest).isAbsolute() || !file.open(QIODevice::ReadOnly)
        || file.size() > (8 << 20))
        return Invalid;
    const auto settings = QJsonDocument::fromJson(file.readAll()).object();
    const auto action = settings.value("action"_L1).toString();
    const auto inputs = settings.value("inputs"_L1).toArray();
    const auto output = settings.value("output"_L1).toString();
    const auto selection = settings.value("range"_L1);
    const auto range = selection.toString().trimmed();
    const auto dpiValue = settings.value("dpi"_L1);
    const auto dpi = dpiValue.isUndefined() ? 150 : dpiValue.toInt();
    const bool images = action == u"images";
    const bool multi = action == u"merge" || images;
    const bool folder = action == u"png" || action == u"jpeg" || action == u"split";
    if ((!multi && !folder && action != u"extract") || inputs.isEmpty() || inputs.size() > maxPages
        || (!multi && inputs.size() != 1) || (multi && !range.isEmpty())
        || range.size() > 128 * 1024 || (!selection.isUndefined() && !selection.isString())
        || dpi < 36 || dpi > 600)
        return Invalid;
    const QFileInfo dest(output);
    if (!dest.isAbsolute() || dest.isSymLink() || output.contains(QChar::Null))
        return Invalid;
    if (folder) {
        if (!dest.isDir()
            || !QDir(output).isEmpty(QDir::AllEntries | QDir::Hidden | QDir::System
                                     | QDir::NoDotAndDotDot))
            return Write;
    } else if (dest.exists() || dest.suffix().toLower() != u"pdf") {
        return Write;
    }
    QStringList paths;
    for (const auto &entry : inputs) {
        const auto path = entry.toString();
        const QFileInfo source(path);
        if (!source.isAbsolute() || !source.isFile() || path.contains(QChar::Null)
            || source.suffix().toLower() != (images ? u"png" : u"pdf"))
            return Read;
        paths.append(path);
    }

    QImageReader::setAllocationLimit(512);
    Outputs outputs;
    auto cleanup = qScopeGuard([&] {
        for (const auto &path : std::as_const(outputs.created))
            QFile::remove(path);
    });
    int count = 0;
    const auto error = multi ? combine(paths, images, output, dpi, outputs, count)
                             : convert(paths.first(), action, output, range, dpi, outputs, count);
    if (error != Ok)
        return error;
    cleanup.dismiss();
    std::printf("%d", count);
    return Ok;
}
