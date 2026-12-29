// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#pragma once

#include <QDateTime>
#include <QList>
#include <QSize>
#include <QStringList>

#include <optional>

namespace engineer {

enum class Category {
    Unknown,
    Image,
    Audio,
    Video,
    Document,
    Archive,
    Subtitle,
    Vector,
    Font,
    Color,
    Data
};
enum class DocumentKind { Unknown, Text, Spreadsheet, Presentation, Pdf };
enum class FileFormat {
    Unknown,
    Jpeg,
    Png,
    Gif,
    Bmp,
    WebP,
    Avif,
    Heif,
    JpegXL,
    Tiff,
    Ico,
    Dng,
    Cr2,
    Cr3,
    Nef,
    Arw,
    Raf,
    Orf,
    Rw2,
    Pef,
    Srw,
    Psd,
    Kra,
    Ora,
    Psb,
    Exr,
    Hdr,
    Jp2,
    J2k,
    Tga,
    Icns,
    BigTiff,
    Tiff32,
    TiffPages,
    TiffSplit,
    Png16,
    Tiff16,
    Mp3,
    Wav,
    Flac,
    M4a,
    Ogg = 42,
    Opus,
    // Preserve the persisted IDs of targets following retired formats.
    Mp4 = 45,
    Mov,
    Mkv,
    WebM,
    Avi,
    Flv = 51,
    Docx = 54,
    Doc,
    Odt,
    Rtf,
    Txt,
    Xlsx,
    Xls,
    Ods,
    Csv,
    Pptx,
    Ppt,
    Odp,
    Pdf,
    PdfMerge,
    PdfSplit,
    PdfExtract,
    Zip,
    SevenZip,
    Tar,
    TarGz,
    TarXz,
    Rar,
    Gzip,
    Xz,
    Extract,
    Alac = 80,
    Aiff,
    WavPack,
    Av1 = 87,
    AnimGif,
    Apng,
    AnimWebP,
    Av1Mp4 = 94,
    Srt,
    Vtt,
    Ass,
    Ssa,
    Lrc,
    Svg,
    Emf,
    Wmf,
    Eps,
    Pfm,
    Ttf,
    Otf,
    Woff,
    Woff2,
    Cube,
    Lut3dl,
    Spi3d,
    Spi1d,
    HaldPng,
    Tsv,
    Json,
    Jsonl,
    Yaml,
    Toml,
    Xml
};

enum class ImportIssue {
    None,
    Duplicate,
    Directory,
    Unreadable,
    Unsupported,
    Corrupt,
    MultipleImages,
    TooLarge,
    MissingDecoder,
    MissingStudio,
    UnsupportedFont,
    UnsupportedColor,
    UnsupportedSubtitle,
    UnsupportedVector,
    MissingComposite,
    UnsupportedProImage,
    Changed,
    NonLocal,
    UnknownSuffix,
    OtherCategory,
    CategoryLocked,
    ContentMismatch,
    MissingTool,
    ProtectedDocument,
    UnsupportedDocument,
    UnsupportedArchive,
    InvalidText,
    InvalidData,
    ToolFailed,
    TimedOut,
    Canceled,
    ExpansionPackage
};

struct FileSource {
    QString path;
    QString name;
    QString identity;
    qint64 bytes = 0;
    QDateTime modified;
    FileFormat format = FileFormat::Unknown;
    QSize storedDimensions;
    QSize dimensions;
    std::optional<bool> hasAlphaChannel;
    bool hasTransform = false;
    bool mismatchedSuffix = false;
    int iconCount = 0;
    int iconIndex = 0;
    qint64 durationMs = 0;
    QString codec;
    // Resolved once on the import worker. Only include conversions supported by this shape.
    QList<FileFormat> dataOutputs;
    int dataRecords = 0;
    QString textEncoding;
    int sampleRate = 0;
    int audioBits = 0;
    QList<int> subtitleStreams;
    int cueCount = 0;
    int channels = 0;
    int audioStreams = 0;
    int videoStreams = 0;
    bool extraStreams = false;
    int pages = 0;
    int archiveEntries = 0;
    bool archiveSingleFile = false;
    QString archiveMemberName;
    FileFormat fontOutline = FileFormat::Unknown;
    QString fontFamily;
    int lutSize = 0;
    int lutDimensions = 0;
    bool lutUnitDomain = true;
    bool lutNormalized = true;
    bool hdrImage = false;
    bool studioTiff = false;
    bool dngExport = false; // Camera-specific capability from the Pro Imaging probe.
};

struct Inspection {
    FileSource source;
    ImportIssue issue = ImportIssue::None;
};

struct Rejection {
    QString path;
    ImportIssue issue;
};

Category categoryOf(FileFormat format);
constexpr bool supportsTextOptions(FileFormat format)
{
    return format == FileFormat::Txt || format == FileFormat::Csv || format == FileFormat::Tsv;
}
constexpr bool isDataFormat(FileFormat format)
{
    return format == FileFormat::Csv || (format >= FileFormat::Tsv && format <= FileFormat::Xml);
}
inline bool acceptsFormat(Category category, FileFormat format)
{
    return categoryOf(format) == category
           || (category == Category::Data && format == FileFormat::Csv);
}
DocumentKind documentKind(FileFormat format);
QString formatName(FileFormat format);
QString outputSuffix(FileFormat format);
FileFormat formatForSuffix(const QString &suffix);
FileFormat formatForPath(const QString &path);
QStringList filePatterns(Category category = Category::Unknown, bool studio = false);
constexpr bool isProAudio(FileFormat format)
{
    return format >= FileFormat::Alac && format <= FileFormat::WavPack;
}
constexpr bool supportsAudioOptions(FileFormat format)
{
    using F = FileFormat;
    return format == F::Wav || format == F::Aiff || format == F::Flac || format == F::Alac
           || format == F::WavPack;
}
constexpr bool isAnimation(FileFormat format)
{
    return format == FileFormat::AnimGif || format == FileFormat::Apng
           || format == FileFormat::AnimWebP;
}
constexpr bool isProVideo(FileFormat format)
{
    return format == FileFormat::Av1 || isAnimation(format)
           || format == FileFormat::Av1Mp4;
}
constexpr bool isSubtitle(FileFormat format)
{
    return format >= FileFormat::Srt && format <= FileFormat::Lrc;
}
constexpr bool animationSuffix(FileFormat detected, FileFormat suffix)
{
    using F = FileFormat;
    return (detected == F::AnimGif && suffix == F::Gif)
           || (detected == F::AnimWebP && suffix == F::WebP)
           || (detected == F::Apng && suffix == F::Png);
}
constexpr bool isRawInput(FileFormat format)
{
    return format >= FileFormat::Dng && format <= FileFormat::Srw;
}
constexpr bool allowsDng(const FileSource &source)
{
    return source.format == FileFormat::Dng || (isRawInput(source.format) && source.dngExport);
}
constexpr bool isLayeredInput(FileFormat format)
{
    return format == FileFormat::Psd || format == FileFormat::Psb || format == FileFormat::Kra
           || format == FileFormat::Ora;
}
constexpr bool isStudioFormat(FileFormat format)
{
    return (format >= FileFormat::Exr && format <= FileFormat::BigTiff)
           || format == FileFormat::Pfm;
}
constexpr bool isPdfOperation(FileFormat format)
{
    return format == FileFormat::PdfSplit || format == FileFormat::PdfExtract
           || format == FileFormat::PdfMerge;
}
constexpr bool isCombined(FileFormat format)
{
    return format == FileFormat::PdfMerge || format == FileFormat::TiffPages;
}
constexpr bool isProInput(FileFormat format)
{
    return isRawInput(format) || isLayeredInput(format) || isStudioFormat(format);
}
constexpr bool isPrecisionTarget(FileFormat format)
{
    return format == FileFormat::Png16 || format == FileFormat::Tiff16;
}
QList<FileFormat> documentTargets(FileFormat input);

} // namespace engineer
