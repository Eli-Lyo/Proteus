// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#pragma once

#include "core/Conversion.h"

namespace engineer::imageSchedule {

constexpr qint64 MiB = 1024 * 1024;

// Reserve CPU capacity for the desktop and codecs with internal worker threads.
inline int workers(const ConversionBatch &batch, int logicalCpus)
{
    using F = FileFormat;
    if (batch.jobs.size() < 2 || logicalCpus < 2 || !batch.options.lutPath.isEmpty())
        return 1;
    switch (batch.target) {
    case F::Jpeg:
    case F::Png:
    case F::WebP:
    case F::Bmp:
    case F::Tiff:
    case F::Ico:
        break;
    default:
        return 1;
    }
    int eligible = 0;
    for (const auto &job : batch.jobs) {
        if (categoryOf(job.source.format) != Category::Image)
            return 1;
        if (!isProInput(job.source.format) && !job.source.studioTiff && !job.source.hdrImage)
            ++eligible;
    }
    return qMax(1, qMin(eligible, qBound(2, logicalCpus / 2, 8)));
}

inline qint64 budget(qint64 available)
{
    return qBound<qint64>(1, available / 4, 1024 * MiB);
}

inline qint64 cost(const FileSource &source, FileFormat target)
{
    // External imaging tools and sources with no trustworthy pixel count run alone.
    if (isProInput(source.format) || source.studioTiff || source.hdrImage
        || source.dimensions.isEmpty())
        return 1024 * MiB;
    // Allow for decode, orientation, alpha compositing, encoder scratch and verification.
    // WebP and modern decoders can need substantially more than an RGBA buffer.
    const auto area = [](QSize size) { return qint64(size.width()) * size.height(); };
    // A cropped HEIF/AVIF may decode a larger stored frame before cropping.
    const auto pixels = qMin<qint64>(qMax(area(source.dimensions), area(source.storedDimensions)),
                                     64 * 1024 * 1024);
    const bool heavy = target == FileFormat::WebP || source.format == FileFormat::WebP
                       || source.format == FileFormat::Heif || source.format == FileFormat::Avif
                       || source.format == FileFormat::JpegXL;
    return 8 * MiB + pixels * (heavy ? 32 : 16) + qBound<qint64>(0, source.bytes, 512 * MiB);
}

inline bool fits(qint64 active, qint64 next, qint64 limit)
{
    // A single large job can always proceed. Never queue a second one over budget.
    return active == 0 || next <= limit - active;
}

} // namespace engineer::imageSchedule
