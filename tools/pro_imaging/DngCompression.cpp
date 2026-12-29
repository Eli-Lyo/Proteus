// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#include "Dng.h"

#include <csetjmp>
#include <cstdio>
#include <jpeglib.h>

namespace pro {
namespace {

// A single lossless JPEG (SOF3) strip represents the complete CFA raster.
// Write into a fixed buffer. If compression would expand the source, the
// writer can store the same samples in a plain 16-bit DNG strip instead.
#ifdef _MSC_VER
// jmp_buf is intentionally aligned. The jump is confined to C-style JPEG
// callbacks and encode(), which has no local C++ objects to unwind.
#pragma warning(push)
#pragma warning(disable : 4324 4611)
#endif
struct Encoder {
    jpeg_compress_struct jpeg{};
    jpeg_error_mgr errors{};
    jpeg_destination_mgr sink{};
    std::jmp_buf failure;
};

[[noreturn]] void fail(j_common_ptr info)
{
    auto *state = static_cast<Encoder *>(info->client_data);
    std::longjmp(state->failure, 1);
}

void noop(j_compress_ptr) {}
boolean overflow(j_compress_ptr info)
{
    fail(reinterpret_cast<j_common_ptr>(info));
}

// Keep setjmp away from C++ objects with nontrivial destructors.
bool encode(Encoder &state, const quint16 *data, int width, int height, int stride)
{
    auto *c = &state.jpeg;
    c->err = jpeg_std_error(&state.errors);
    c->err->error_exit = fail;
    c->client_data = &state;
    if (setjmp(state.failure))
        return false;
    jpeg_create_compress(c);
    c->dest = &state.sink;
    c->image_width = JDIMENSION(width);
    c->image_height = JDIMENSION(height);
    c->input_components = 1;
    c->in_color_space = JCS_GRAYSCALE;
    jpeg_set_defaults(c);
    c->data_precision = 16;
    // Predict from the left. Zero point transform preserves every input bit.
    jpeg_enable_lossless(c, 1, 0);
    c->write_JFIF_header = FALSE;
    c->write_Adobe_marker = FALSE;
    jpeg_start_compress(c, TRUE);
    while (c->next_scanline < c->image_height) {
        J16SAMPROW row = const_cast<quint16 *>(data + qsizetype(c->next_scanline) * stride);
        if (jpeg16_write_scanlines(c, &row, 1) != 1)
            return false;
    }
    jpeg_finish_compress(c);
    return true;
}

#ifdef _MSC_VER
#pragma warning(pop)
#endif

} // namespace

QByteArray compressDng(const quint16 *samples, int width, int height, int pitchBytes)
{
    if (!samples || width <= 0 || height <= 0 || width > JPEG_MAX_DIMENSION
        || height > JPEG_MAX_DIMENSION || pitchBytes < width * 2 || pitchBytes % 2
        || qint64(width) * height > maxPixels)
        return {};
    QByteArray bytes(qsizetype(width) * height * 2, Qt::Uninitialized);
    Encoder state;
    state.sink.init_destination = noop;
    state.sink.empty_output_buffer = overflow;
    state.sink.term_destination = noop;
    state.sink.next_output_byte = reinterpret_cast<JOCTET *>(bytes.data());
    state.sink.free_in_buffer = size_t(bytes.size());
    const bool ok = encode(state, samples, width, height, pitchBytes / 2);
    jpeg_destroy_compress(&state.jpeg);
    if (!ok)
        return {};
    bytes.chop(qsizetype(state.sink.free_in_buffer));
    return bytes;
}

} // namespace pro
