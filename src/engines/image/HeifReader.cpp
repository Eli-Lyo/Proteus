// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#include "Codecs.h"

#include <QFile>
#include <QImage>

#include <libheif/heif.h>
#include <libheif/heif_items.h>
#include <libheif/heif_properties.h>
#include <libheif/heif_sequences.h>

#include <memory>

namespace engineer {
namespace {

struct HeifLibrary {
    bool ready = heif_init(nullptr).code == heif_error_Ok;
    ~HeifLibrary()
    {
        if (ready)
            heif_deinit();
    }
};

ImportIssue heifIssue(heif_error error)
{
    if (error.code == heif_error_Memory_allocation_error
        || error.subcode == heif_suberror_Security_limit_exceeded)
        return ImportIssue::TooLarge;
    if (error.code == heif_error_Unsupported_feature
        || error.code == heif_error_Unsupported_filetype)
        return ImportIssue::Unsupported;
    return ImportIssue::Corrupt;
}

// A tiled image often has a grid as the primary item. Follow its first image reference
// to identify the actual compression, independently of the extension or major brand.
uint32_t imageType(heif_context *context, heif_item_id id)
{
    for (int depth = 0; depth < 8; ++depth) {
        const uint32_t type = heif_item_get_item_type(context, id);
        if (type != heif_item_type_grid && type != heif_fourcc('i', 'd', 'e', 'n'))
            return type;
        bool found = false;
        for (int index = 0; index < 32 && !found; ++index) {
            uint32_t relation = 0;
            heif_item_id *targets = nullptr;
            const auto count =
                heif_context_get_item_references(context, id, index, &relation, &targets);
            if (count && targets && relation == heif_fourcc('d', 'i', 'm', 'g')) {
                id = targets[0];
                found = true;
            }
            if (targets)
                heif_release_item_references(context, &targets);
            if (!count)
                break;
        }
        if (!found)
            return 0;
    }
    return 0;
}

ImportIssue decodeHeif(const heif_image_handle *handle, QSize expected, QImage &pixels)
{
    std::unique_ptr<heif_decoding_options, decltype(&heif_decoding_options_free)> options(
        heif_decoding_options_alloc(), heif_decoding_options_free);
    if (!options)
        return ImportIssue::TooLarge;
    options->strict_decoding = 1;
    options->convert_hdr_to_8bit = 1;
    options->num_codec_threads = 1;
    heif_image *raw = nullptr;
    const auto error = heif_decode_image(handle, &raw, heif_colorspace_RGB,
                                         heif_chroma_interleaved_RGBA, options.get());
    std::unique_ptr<heif_image, decltype(&heif_image_release)> image(raw, heif_image_release);
    if (error.code != heif_error_Ok)
        return heifIssue(error);
    if (!image || heif_image_get_primary_width(raw) != expected.width()
        || heif_image_get_primary_height(raw) != expected.height())
        return ImportIssue::Corrupt;
    size_t stride = 0;
    const auto *data = heif_image_get_plane_readonly2(raw, heif_channel_interleaved, &stride);
    if (!data || stride < 4ULL * expected.width() || stride > size_t(kMaxEncodedBytes))
        return ImportIssue::Corrupt;
    const auto format = heif_image_is_premultiplied_alpha(raw)
                            ? QImage::Format_RGBA8888_Premultiplied
                            : QImage::Format_RGBA8888;
    pixels = QImage(data, expected.width(), expected.height(), qsizetype(stride), format).copy();
    return pixels.isNull() ? ImportIssue::TooLarge : ImportIssue::None;
}

} // namespace

ImportIssue readHeif(QFile &file, FileSource &source, QImage *pixels)
{
    static const HeifLibrary library;
    if (!library.ready)
        return ImportIssue::MissingDecoder;

    // QFile owns the read-only mapping and outlives the handle and context.
    auto *bytes = file.map(0, source.bytes);
    if (!bytes)
        return ImportIssue::Unreadable;
    if (heif_check_filetype(bytes, int(source.bytes)) == heif_filetype_no)
        return ImportIssue::Unsupported;
    if (heif_has_compatible_brand(bytes, int(source.bytes), "avis") == 1
        || heif_has_compatible_brand(bytes, int(source.bytes), "msf1") == 1)
        return ImportIssue::MultipleImages;

    std::unique_ptr<heif_context, decltype(&heif_context_free)> context(heif_context_alloc(),
                                                                        heif_context_free);
    auto *ctx = context.get();
    if (!ctx)
        return ImportIssue::TooLarge;
    auto *limits = heif_context_get_security_limits(ctx);
    limits->max_image_size_pixels = kMaxPixels;
    limits->max_total_memory = 512ULL * 1024 * 1024;
    heif_context_set_max_decoding_threads(ctx, 0);
    auto error =
        heif_context_read_from_memory_without_copy(ctx, bytes, size_t(source.bytes), nullptr);
    if (error.code != heif_error_Ok)
        return heifIssue(error);
    if (heif_context_has_sequence(ctx) || heif_context_get_number_of_top_level_images(ctx) > 1)
        return ImportIssue::MultipleImages;

    heif_image_handle *raw = nullptr;
    error = heif_context_get_primary_image_handle(ctx, &raw);
    std::unique_ptr<heif_image_handle, decltype(&heif_image_handle_release)> handle(
        raw, heif_image_handle_release);
    if (error.code != heif_error_Ok || !handle)
        return heifIssue(error);
    const auto id = heif_image_handle_get_item_id(raw);
    const auto type = imageType(ctx, id);
    heif_compression_format codec;
    if (type == heif_item_type_av01) {
        codec = heif_compression_AV1;
        source.format = FileFormat::Avif;
    } else if (type == heif_item_type_unci) {
        // This build includes native uncompressed samples, without generic data wrappers.
        constexpr auto compressed =
            static_cast<heif_item_property_type>(heif_fourcc('c', 'm', 'p', 'C'));
        if (heif_item_get_properties_of_type(ctx, id, compressed, nullptr, 0) > 0)
            return ImportIssue::Unsupported;
        codec = heif_compression_uncompressed;
    } else {
        return ImportIssue::Unsupported;
    }
    if (!heif_have_decoder_for_format(codec))
        return ImportIssue::MissingDecoder;
    source.hasAlphaChannel = heif_image_handle_has_alpha_channel(raw) != 0;
    source.hasTransform = heif_item_get_transformation_properties(ctx, id, nullptr, 0) > 0;
    source.storedDimensions = { heif_image_handle_get_ispe_width(raw),
                                heif_image_handle_get_ispe_height(raw) };
    source.dimensions = { heif_image_handle_get_width(raw), heif_image_handle_get_height(raw) };
    const auto sizeIssue = checkDimensions(source.dimensions);
    if (sizeIssue != ImportIssue::None || !pixels)
        return sizeIssue;
    return decodeHeif(raw, source.dimensions, *pixels);
}

} // namespace engineer
