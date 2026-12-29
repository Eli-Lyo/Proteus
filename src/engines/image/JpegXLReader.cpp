// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#include "Codecs.h"

#include <QFile>
#include <QImage>

#include <jxl/decode.h>

#include <memory>

namespace engineer {

ImportIssue readJpegXL(QFile &file, FileSource &source, QImage *pixels)
{
    const auto *bytes = file.map(0, source.bytes);
    if (!bytes)
        return ImportIssue::Unreadable;
    const auto length = size_t(source.bytes);
    const auto signature = JxlSignatureCheck(bytes, length);
    if (signature != JXL_SIG_CODESTREAM && signature != JXL_SIG_CONTAINER)
        return ImportIssue::Corrupt;
    std::unique_ptr<JxlDecoder, decltype(&JxlDecoderDestroy)> owner(JxlDecoderCreate(nullptr),
                                                                    JxlDecoderDestroy);
    auto *decoder = owner.get();
    if (!decoder)
        return ImportIssue::TooLarge;

    const auto start = [&](bool keepOrientation) {
        const int events = JXL_DEC_FRAME | (keepOrientation ? JXL_DEC_BASIC_INFO : 0)
                           | (pixels ? JXL_DEC_FULL_IMAGE : 0);
        if (JxlDecoderSubscribeEvents(decoder, events) != JXL_DEC_SUCCESS
            || JxlDecoderSetKeepOrientation(decoder, keepOrientation ? JXL_TRUE : JXL_FALSE)
                   != JXL_DEC_SUCCESS
            || JxlDecoderSetInput(decoder, bytes, length) != JXL_DEC_SUCCESS)
            return false;
        JxlDecoderCloseInput(decoder);
        return true;
    };
    if (!start(true))
        return ImportIssue::Corrupt;

    const JxlPixelFormat format{ 4, JXL_TYPE_UINT8, JXL_NATIVE_ENDIAN, 0 };
    for (;;) {
        switch (JxlDecoderProcessInput(decoder)) {
        case JXL_DEC_BASIC_INFO: {
            JxlBasicInfo info{};
            if (JxlDecoderGetBasicInfo(decoder, &info) != JXL_DEC_SUCCESS)
                return ImportIssue::Corrupt;
            if (info.have_animation)
                return ImportIssue::MultipleImages;
            if (quint64(info.xsize) * info.ysize > kMaxPixels)
                return ImportIssue::TooLarge;
            source.storedDimensions = { int(info.xsize), int(info.ysize) };
            source.dimensions = info.orientation >= JXL_ORIENT_TRANSPOSE
                                    ? source.storedDimensions.transposed()
                                    : source.storedDimensions;
            source.hasTransform = info.orientation != JXL_ORIENT_IDENTITY;
            source.hasAlphaChannel = info.alpha_bits != 0;
            if (source.dimensions.isEmpty())
                return ImportIssue::Corrupt;
            if (pixels && source.hasTransform) {
                // Decode directly into the oriented buffer, preserving the original metadata.
                JxlDecoderRewind(decoder);
                if (!start(false))
                    return ImportIssue::Corrupt;
            }
            break;
        }
        case JXL_DEC_FRAME:
            if (!pixels)
                return checkDimensions(source.dimensions);
            break;
        case JXL_DEC_NEED_IMAGE_OUT_BUFFER: {
            if (!pixels || source.dimensions.isEmpty())
                return ImportIssue::Corrupt;
            *pixels = QImage(source.dimensions, QImage::Format_RGBA8888);
            if (pixels->isNull())
                return ImportIssue::TooLarge;
            if (JxlDecoderSetImageOutBuffer(decoder, &format, pixels->bits(),
                                            size_t(pixels->sizeInBytes()))
                != JXL_DEC_SUCCESS)
                return ImportIssue::Corrupt;
            break;
        }
        case JXL_DEC_FULL_IMAGE:
            return pixels && !pixels->isNull() ? ImportIssue::None : ImportIssue::Corrupt;
        default:
            return ImportIssue::Corrupt;
        }
    }
}

} // namespace engineer
