// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#include "FileSource.h"

#include <QFileInfo>
#include <QHash>

using namespace Qt::StringLiterals;

namespace engineer {
namespace {

struct FormatInfo {
    FileFormat id;
    Category category;
    const char *name;
    const char *suffix;
    const char *alias = "";
    DocumentKind kind = DocumentKind::Unknown;
};

// All entry points (picker, drop, queue and output manager) use this closed list.
constexpr FormatInfo formats[] = {
    { FileFormat::Jpeg, Category::Image, "JPEG", "jpg", "jpeg" },
    { FileFormat::Png, Category::Image, "PNG", "png" },
    { FileFormat::Gif, Category::Image, "GIF", "gif" },
    { FileFormat::Bmp, Category::Image, "BMP", "bmp" },
    { FileFormat::WebP, Category::Image, "WebP", "webp" },
    { FileFormat::Avif, Category::Image, "AVIF", "avif" },
    { FileFormat::Heif, Category::Image, "HEIF", "heif" },
    { FileFormat::JpegXL, Category::Image, "JPEG XL", "jxl" },
    { FileFormat::Tiff, Category::Image, "TIFF", "tif", "tiff" },
    { FileFormat::Ico, Category::Image, "ICO", "ico" },
    { FileFormat::Dng, Category::Image, "DNG", "dng" },
    { FileFormat::Cr2, Category::Image, "CR2", "cr2" },
    { FileFormat::Cr3, Category::Image, "CR3", "cr3" },
    { FileFormat::Nef, Category::Image, "NEF", "nef" },
    { FileFormat::Arw, Category::Image, "ARW", "arw" },
    { FileFormat::Raf, Category::Image, "RAF", "raf" },
    { FileFormat::Orf, Category::Image, "ORF", "orf" },
    { FileFormat::Rw2, Category::Image, "RW2", "rw2" },
    { FileFormat::Pef, Category::Image, "PEF", "pef" },
    { FileFormat::Srw, Category::Image, "SRW", "srw" },
    { FileFormat::Psd, Category::Image, "PSD", "psd" },
    { FileFormat::Kra, Category::Image, "KRA", "kra" },
    { FileFormat::Ora, Category::Image, "ORA", "ora" },
    { FileFormat::Psb, Category::Image, "PSB", "psb" },
    { FileFormat::Exr, Category::Image, "OpenEXR", "exr" },
    { FileFormat::Hdr, Category::Image, "Radiance HDR", "hdr", "rgbe" },
    { FileFormat::Jp2, Category::Image, "JPEG 2000", "jp2" },
    { FileFormat::J2k, Category::Image, "J2K", "j2k", "j2c" },
    { FileFormat::Tga, Category::Image, "TGA", "tga" },
    { FileFormat::Icns, Category::Image, "ICNS", "icns" },
    { FileFormat::BigTiff, Category::Image, "BigTIFF", "btf", "tf8" },
    { FileFormat::Mp3, Category::Audio, "MP3", "mp3" },
    { FileFormat::Wav, Category::Audio, "WAV", "wav" },
    { FileFormat::Flac, Category::Audio, "FLAC", "flac" },
    { FileFormat::M4a, Category::Audio, "M4A", "m4a" },
    { FileFormat::Ogg, Category::Audio, "OGG", "ogg" },
    { FileFormat::Opus, Category::Audio, "Opus", "opus" },
    { FileFormat::Mp4, Category::Video, "MP4", "mp4", "m4v" },
    { FileFormat::Mov, Category::Video, "MOV", "mov" },
    { FileFormat::Mkv, Category::Video, "MKV", "mkv" },
    { FileFormat::WebM, Category::Video, "WebM", "webm" },
    { FileFormat::Avi, Category::Video, "AVI", "avi" },
    { FileFormat::Flv, Category::Video, "FLV", "flv" },
    { FileFormat::Docx, Category::Document, "DOCX", "docx", "", DocumentKind::Text },
    { FileFormat::Doc, Category::Document, "DOC", "doc", "", DocumentKind::Text },
    { FileFormat::Odt, Category::Document, "ODT", "odt", "", DocumentKind::Text },
    { FileFormat::Rtf, Category::Document, "RTF", "rtf", "", DocumentKind::Text },
    { FileFormat::Txt, Category::Document, "TXT", "txt", "", DocumentKind::Text },
    { FileFormat::Xlsx, Category::Document, "XLSX", "xlsx", "", DocumentKind::Spreadsheet },
    { FileFormat::Xls, Category::Document, "XLS", "xls", "", DocumentKind::Spreadsheet },
    { FileFormat::Ods, Category::Document, "ODS", "ods", "", DocumentKind::Spreadsheet },
    { FileFormat::Csv, Category::Document, "CSV", "csv", "", DocumentKind::Spreadsheet },
    { FileFormat::Pptx, Category::Document, "PPTX", "pptx", "", DocumentKind::Presentation },
    { FileFormat::Ppt, Category::Document, "PPT", "ppt", "", DocumentKind::Presentation },
    { FileFormat::Odp, Category::Document, "ODP", "odp", "", DocumentKind::Presentation },
    { FileFormat::Pdf, Category::Document, "PDF", "pdf", "", DocumentKind::Pdf },
    { FileFormat::Zip, Category::Archive, "ZIP", "zip" },
    { FileFormat::SevenZip, Category::Archive, "7Z", "7z" },
    { FileFormat::Tar, Category::Archive, "TAR", "tar" },
    { FileFormat::TarGz, Category::Archive, "TAR.GZ", "tar.gz", "tgz" },
    { FileFormat::TarXz, Category::Archive, "TAR.XZ", "tar.xz", "txz" },
    { FileFormat::Rar, Category::Archive, "RAR", "rar" },
    { FileFormat::Gzip, Category::Archive, "GZIP", "gz" },
    { FileFormat::Xz, Category::Archive, "XZ", "xz" },
    { FileFormat::Alac, Category::Audio, "ALAC", "alac" },
    { FileFormat::Aiff, Category::Audio, "AIFF", "aiff", "aif" },
    { FileFormat::Aiff, Category::Audio, "AIFF", "aifc" },
    { FileFormat::WavPack, Category::Audio, "WavPack", "wv" },
    { FileFormat::Av1, Category::Video, "AV1", "ivf", "av1" },
    { FileFormat::Apng, Category::Video, "APNG", "apng" },
    { FileFormat::Srt, Category::Subtitle, "SRT", "srt" },
    { FileFormat::Vtt, Category::Subtitle, "WebVTT", "vtt" },
    { FileFormat::Ass, Category::Subtitle, "ASS", "ass" },
    { FileFormat::Ssa, Category::Subtitle, "SSA", "ssa" },
    { FileFormat::Lrc, Category::Subtitle, "LRC", "lrc" },
    { FileFormat::Svg, Category::Vector, "SVG", "svg" },
    { FileFormat::Emf, Category::Vector, "EMF", "emf" },
    { FileFormat::Wmf, Category::Vector, "WMF", "wmf" },
    { FileFormat::Eps, Category::Vector, "EPS", "eps" },
    { FileFormat::Pfm, Category::Image, "PFM", "pfm" },
    { FileFormat::Ttf, Category::Font, "TrueType", "ttf" },
    { FileFormat::Otf, Category::Font, "OpenType", "otf" },
    { FileFormat::Woff, Category::Font, "WOFF", "woff" },
    { FileFormat::Woff2, Category::Font, "WOFF2", "woff2" },
    { FileFormat::Cube, Category::Color, "CUBE", "cube" },
    { FileFormat::Lut3dl, Category::Color, "3DL", "3dl" },
    { FileFormat::Spi3d, Category::Color, "SPI3D", "spi3d" },
    { FileFormat::Spi1d, Category::Color, "SPI1D", "spi1d" },
    { FileFormat::Tsv, Category::Data, "TSV", "tsv" },
    { FileFormat::Json, Category::Data, "JSON", "json" },
    { FileFormat::Jsonl, Category::Data, "JSONL", "jsonl", "ndjson" },
    { FileFormat::Yaml, Category::Data, "YAML", "yaml", "yml" },
    { FileFormat::Toml, Category::Data, "TOML", "toml" },
    { FileFormat::Xml, Category::Data, "XML", "xml" }
};

const FormatInfo &info(FileFormat id)
{
    static constexpr FormatInfo unknown{ FileFormat::Unknown, Category::Unknown, "", "" };
    for (const auto &format : formats)
        if (format.id == id)
            return format;
    return unknown;
}

} // namespace

Category categoryOf(FileFormat format)
{
    if (format == FileFormat::HaldPng)
        return Category::Color;
    if (isProVideo(format))
        return Category::Video;
    if (format == FileFormat::Extract)
        return Category::Archive;
    if (isPdfOperation(format))
        return Category::Document;
    if (format == FileFormat::Tiff32 || format == FileFormat::TiffPages
        || format == FileFormat::TiffSplit)
        return Category::Image;
    return isPrecisionTarget(format) ? Category::Image : info(format).category;
}
DocumentKind documentKind(FileFormat format)
{
    return info(format).kind;
}
QString formatName(FileFormat format)
{
    switch (format) {
    case FileFormat::HaldPng:
        return u"Hald CLUT (PNG)"_s;
    case FileFormat::Av1Mp4:
        return u"AV1 (MP4)"_s;
    case FileFormat::AnimGif:
        return u"GIF"_s;
    case FileFormat::AnimWebP:
        return u"WebP"_s;
    default:
        break;
    }
    if (format == FileFormat::Tiff32)
        return u"TIFF (32-bit float)"_s;
    if (isPrecisionTarget(format))
        return format == FileFormat::Png16 ? u"PNG (16-bit)"_s : u"TIFF (16-bit)"_s;
    return QString::fromLatin1(info(format).name);
}
QString outputSuffix(FileFormat format)
{
    using F = FileFormat;
    switch (format) {
    case F::HaldPng:
        return u"png"_s;
    case F::AnimGif:
        return u"gif"_s;
    case F::AnimWebP:
        return u"webp"_s;
    case F::Av1Mp4:
        return u"mp4"_s;
    case F::Alac:
        return u"m4a"_s;
    default:
        break;
    }
    if (isPrecisionTarget(format))
        return format == FileFormat::Png16 ? u"png"_s : u"tif"_s;
    if (format == FileFormat::Tiff32 || format == FileFormat::TiffPages)
        return u"tif"_s;
    if (format == FileFormat::PdfMerge || format == FileFormat::PdfExtract)
        return u"pdf"_s;
    if ((isRawInput(format) && format != FileFormat::Dng) || isLayeredInput(format)
        || format == FileFormat::Rar)
        return {};
    return QString::fromLatin1(info(format).suffix);
}

FileFormat formatForSuffix(const QString &suffix)
{
    static const auto lookup = [] {
        QHash<QString, FileFormat> map;
        for (const auto &item : formats) {
            map.insert(QString::fromLatin1(item.suffix), item.id);
            if (item.alias[0])
                map.insert(QString::fromLatin1(item.alias), item.id);
        }
        return map;
    }();
    return lookup.value(suffix.toLower(), FileFormat::Unknown);
}

FileFormat formatForPath(const QString &path)
{
    const QFileInfo file(path);
    const auto name = file.fileName();
    if (name.contains(u':') || name.contains(QChar::Null) || file.completeBaseName().isEmpty())
        return FileFormat::Unknown;
    if (name.size() > 7
        && (name.endsWith(u".tar.gz"_s, Qt::CaseInsensitive)
            || name.endsWith(u".tar.xz"_s, Qt::CaseInsensitive)))
        return formatForSuffix(name.right(6));
    return formatForSuffix(file.suffix());
}

QStringList filePatterns(Category category, bool studio)
{
    QStringList result;
    for (const auto &item : formats) {
        if ((!studio
             && (isProInput(item.id) || isProAudio(item.id) || isProVideo(item.id)
                 || isSubtitle(item.id) || item.category == Category::Vector
                 || item.category == Category::Font || item.category == Category::Color))
            || (category != Category::Unknown && item.category != category))
            continue;
        result << u"*."_s + QString::fromLatin1(item.suffix);
        if (item.alias[0])
            result << u"*."_s + QString::fromLatin1(item.alias);
    }
    return result;
}

QList<FileFormat> documentTargets(FileFormat input)
{
    using F = FileFormat;
    switch (documentKind(input)) {
    case DocumentKind::Text:
        return { F::Pdf, F::Docx, F::Doc, F::Odt, F::Rtf, F::Txt };
    case DocumentKind::Spreadsheet:
        return { F::Pdf, F::Xlsx, F::Xls, F::Ods, F::Csv };
    case DocumentKind::Presentation:
        return { F::Pdf, F::Pptx, F::Ppt, F::Odp };
    case DocumentKind::Pdf:
        return { F::Txt, F::Pdf, F::Png, F::Jpeg, F::PdfSplit, F::PdfExtract, F::PdfMerge };
    default:
        return {};
    }
}

} // namespace engineer
