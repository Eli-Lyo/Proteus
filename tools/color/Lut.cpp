// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#include "Lut.h"
#include "../StudioRead.h"

#include <QFile>
#include <QFileInfo>
#include <QScopeGuard>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <limits>
#include <string_view>

namespace colorTool {
namespace {
using Text = std::string_view;
using E = Error;

struct Line {
    std::array<Text, 4096> token{};
    int count = 0;
    Text operator[](int i) const
    {
        return token[i];
    }
};

// Files are bounded before reading, and a line is scanned only once. Numeric
// parsing is locale-independent, including scientific notation.
class Reader {
    Text rest;

public:
    explicit Reader(const QByteArray &input)
        : rest(input.constData(), size_t(input.size()))
    {
        if (rest.starts_with("\xef\xbb\xbf"))
            rest.remove_prefix(3);
    }
    int bits = 0;
    bool broken = false;
    bool next(Line &row)
    {
        while (!rest.empty()) {
            auto pos = rest.find_first_of("\r\n");
            auto text = rest.substr(0, pos);
            rest.remove_prefix(pos == Text::npos ? rest.size() : pos + 1);
            if (text.size() > 65536) {
                broken = true;
                return false;
            }
            if (text == "# STUDIO_3DL_BITS 12")
                bits = 12;
            text = text.substr(0, text.find('#'));
            row.count = 0;
            for (;;) {
                const auto start = text.find_first_not_of(" \t");
                if (start == Text::npos)
                    break;
                text.remove_prefix(start);
                const auto end = text.find_first_of(" \t");
                if (row.count >= int(row.token.size())) {
                    broken = true;
                    return false;
                }
                row.token[row.count++] = text.substr(0, end);
                if (end == Text::npos)
                    break;
                text.remove_prefix(end);
            }
            if (row.count)
                return true;
        }
        return false;
    }
};

template <typename T> bool number(Text field, T &out)
{
    if (field.empty() || field.size() > 64)
        return false;
    if (field.front() == '+' && field.size() > 1 && field[1] != '-')
        field.remove_prefix(1);
    const auto end = field.data() + field.size();
    auto result = std::from_chars(field.data(), end, out);
    if (result.ec != std::errc() || result.ptr != end)
        return false;
    if constexpr (std::is_floating_point_v<T>)
        return std::isfinite(out) && std::abs(out) <= 1e9f;
    return true;
}

bool triples(const Line &line, Rgb &out, int start = 0)
{
    return line.count == start + 3 && number(line[start], out[0]) && number(line[start + 1], out[1])
           && number(line[start + 2], out[2]);
}

bool reserve(Lut &lut, int dim, int size)
{
    if (size < 2 || size > (dim == 3 ? maxAxis : maxRamp))
        return false;
    lut.dimensions = dim;
    lut.size = size;
    lut.samples.resize(dim == 3 ? size * size * size : size);
    return true;
}

bool uniform(const Rgb &v)
{
    return v[0] == v[1] && v[0] == v[2];
}
bool setRange(const Line &row, Lut &lut)
{
    float min = 0, max = 0;
    if (row.count != 3 || !number(row[1], min) || !number(row[2], max) || !(max > min))
        return false;
    lut.low.fill(min);
    lut.high.fill(max);
    return true;
}

E cube(Reader &reader, Lut &lut)
{
    Line line;
    size_t used = 0;
    bool min = false, max = false;
    int rangeDimension = 0;
    while (reader.next(line)) {
        const auto key = line[0];
        if (!used && key == "TITLE")
            continue;
        if (!used && (key == "LUT_3D_SIZE" || key == "LUT_1D_SIZE")) {
            if (lut.size)
                return E::Unsupported; // Compound shaper plus cube.
            int size = 0;
            if (line.count != 2 || !number(line[1], size))
                return E::Invalid;
            if (!reserve(lut, key == "LUT_3D_SIZE" ? 3 : 1, size))
                return E::Unsupported;
        } else if (!used && key == "DOMAIN_MIN") {
            if (min || !triples(line, lut.low, 1))
                return E::Invalid;
            min = true;
        } else if (!used && key == "DOMAIN_MAX") {
            if (max || !triples(line, lut.high, 1))
                return E::Invalid;
            max = true;
        } else if (!used && (key == "LUT_1D_INPUT_RANGE" || key == "LUT_3D_INPUT_RANGE")) {
            if (min || max || !setRange(line, lut))
                return E::Invalid;
            min = max = true;
            rangeDimension = key == "LUT_1D_INPUT_RANGE" ? 1 : 3;
        } else {
            if (used >= lut.samples.size() || !triples(line, lut.samples[used]))
                return E::Invalid;
            ++used;
        }
    }
    if (!used || used != lut.samples.size() || (rangeDimension && rangeDimension != lut.dimensions))
        return E::Invalid;
    for (int channel = 0; channel < 3; ++channel)
        if (!(lut.high[channel] > lut.low[channel]))
            return E::Invalid;
    // Single-axis SPI tables have one shared domain.
    if (lut.dimensions == 1 && (!uniform(lut.low) || !uniform(lut.high)))
        return E::Unsupported;
    return E::None;
}

E spi1d(Reader &reader, Lut &lut)
{
    Line row;
    if (!reader.next(row) || row.count != 2 || row[0] != "Version" || row[1] != "1")
        return E::Invalid;
    int channels = 0;
    bool range = false, started = false, ended = false;
    size_t count = 0;
    while (reader.next(row)) {
        if (ended)
            return E::Invalid;
        if (!started) {
            if (row[0] == "From" && !range && setRange(row, lut)) {
                range = true;
                continue;
            }
            if (row[0] == "Length" && row.count == 2 && !lut.size) {
                int n = 0;
                if (!number(row[1], n))
                    return E::Invalid;
                if (!reserve(lut, 1, n))
                    return E::Unsupported;
            } else if (row[0] == "Components" && row.count == 2 && !channels) {
                if (!number(row[1], channels) || (channels != 1 && channels != 3))
                    return E::Unsupported;
            } else if (row[0] == "{" && row.count == 1 && channels && lut.size)
                started = true;
            else
                return E::Invalid;
        } else if (row.count == 1 && row[0] == "}")
            ended = true;
        else {
            if (count >= lut.samples.size() || row.count != channels)
                return E::Invalid;
            auto &sample = lut.samples[count++];
            if (channels == 1) {
                float value = 0;
                if (!number(row[0], value))
                    return E::Invalid;
                sample.fill(value);
            } else if (!triples(row, sample))
                return E::Invalid;
        }
    }
    return ended && count == lut.samples.size() ? E::None : E::Invalid;
}

E spi3d(Reader &reader, Lut &lut)
{
    Line row;
    if (!reader.next(row) || row.count != 2 || row[0] != "SPILUT" || row[1] != "1.0")
        return E::Invalid;
    if (!reader.next(row) || row.count != 2 || row[0] != "3" || row[1] != "3")
        return E::Invalid;
    int n = 0;
    if (!reader.next(row) || row.count != 3 || row[0] != row[1] || row[0] != row[2]
        || !number(row[0], n))
        return E::Invalid;
    if (!reserve(lut, 3, n))
        return E::Unsupported;
    std::vector<bool> seen(lut.samples.size());
    size_t count = 0;
    while (reader.next(row)) {
        if (row.count != 6)
            return E::Invalid;
        int index = 0;
        for (int axis = 2; axis >= 0; --axis) {
            int v = 0;
            if (!number(row[axis], v) || v < 0 || v >= n)
                return E::Invalid;
            index = index * n + v;
        }
        if (seen[index] || !triples(row, lut.samples[index], 3))
            return E::Invalid;
        seen[index] = true;
        ++count;
    }
    return count == seen.size() ? E::None : E::Invalid;
}

// 3DL writes the blue coordinate first in traversal order. Convert between
// traversal orders by exchanging the outer and inner grid axes.
int reversed(int i, int n)
{
    return i / (n * n) + (i / n % n) * n + (i % n) * n * n;
}

E threeDl(Reader &reader, Lut &lut)
{
    Line row;
    if (!reader.next(row))
        return E::Invalid;
    const bool mesh = row[0] == "3DMESH";
    int declared = 0;
    if (mesh) {
        int depth = 0;
        if (!reader.next(row) || row.count != 3 || row[0] != "Mesh" || !number(row[1], depth)
            || depth < 1 || depth > 7 || !number(row[2], reader.bits) || reader.bits < 8
            || reader.bits > 16)
            return E::Unsupported;
        declared = (1 << depth) + 1;
        if (!reader.next(row))
            return E::Invalid;
    }
    // Flame and Lustre files may use a shaper with a different number of
    // samples from the cube axis. Check that it is a linear shaper, then
    // deduce the grid from the number of RGB records instead.
    const int stops = row.count;
    int scale = 0;
    if (stops < 2 || !number(row[stops - 1], scale) || scale < stops - 1 || scale > 65535)
        return E::Invalid;
    int previous = -1;
    for (int i = 0; i < stops; ++i) {
        int v = 0;
        if (!number(row[i], v) || v <= previous || v > scale)
            return E::Invalid;
        if (std::abs(double(v) - double(scale) * i / (stops - 1)) > 1.0)
            return E::Unsupported;
        previous = v;
    }
    auto counter = reader;
    int records = 0;
    while (counter.next(row) && row.count == 3) {
        if (++records > maxAxis * maxAxis * maxAxis)
            return E::TooLarge;
    }
    const int n = qRound(std::cbrt(double(records)));
    if ((declared && n != declared) || n * n * n != records || !reserve(lut, 3, n))
        return E::Invalid;
    int largest = 0;
    for (int i = 0; i < int(lut.samples.size()); ++i) {
        if (!reader.next(row) || row.count != 3)
            return E::Invalid;
        auto &out = lut.samples[reversed(i, n)];
        for (int c = 0; c < 3; ++c) {
            int v = 0;
            if (!number(row[c], v) || v < 0 || v > 65535)
                return E::Invalid;
            largest = std::max(largest, v);
            out[c] = float(v);
        }
    }
    if (reader.next(row)) {
        if (!mesh || row.count != 1 || row[0] != "LUT8" || !reader.next(row) || row.count != 2
            || row[0] != "gamma" || row[1] != "1.0" || reader.next(row))
            return E::Unsupported;
    }
    if (!reader.bits)
        reader.bits = largest <= 255 ? 8 : largest <= 1023 ? 10 : largest <= 4095 ? 12 : 16;
    const auto denominator = (1 << reader.bits) - 1;
    if (largest > denominator)
        return E::Unsupported;
    for (auto &rgb : lut.samples)
        for (auto &v : rgb)
            v /= float(denominator);
    return E::None;
}
} // namespace

E readLut(const QString &path, Lut &out)
{
    const QFileInfo info(path);
    QFile f(path);
    if (!info.isAbsolute() || !info.isFile() || !f.open(QFile::ReadOnly))
        return E::Read;
    QByteArray bytes;
    const auto status = engineer::studio::readFile(f, maxBytes, bytes);
    if (status == engineer::studio::ReadStatus::TooLarge)
        return E::TooLarge;
    if (status != engineer::studio::ReadStatus::Ok || bytes.contains('\0'))
        return E::Invalid;
    Reader reader(bytes);
    const auto suffix = info.suffix().toLower();
    const auto err = suffix == u"cube"    ? cube(reader, out)
                     : suffix == u"3dl"   ? threeDl(reader, out)
                     : suffix == u"spi3d" ? spi3d(reader, out)
                     : suffix == u"spi1d" ? spi1d(reader, out)
                                          : E::Unsupported;
    return reader.broken ? E::Invalid : err;
}

bool Lut::unit() const
{
    return low == Rgb{ 0, 0, 0 } && high == Rgb{ 1, 1, 1 };
}
bool Lut::normalized() const
{
    for (const auto &rgb : samples)
        for (float v : rgb)
            if (v < 0 || v > 1)
                return false;
    return true;
}

Rgb Lut::sample(const Rgb &rgb) const
{
    int index[3];
    float t[3];
    for (int i = 0; i < 3; ++i) {
        const double unit =
            std::clamp((double(rgb[i]) - low[i]) / (double(high[i]) - low[i]), 0.0, 1.0);
        const auto value = float(unit * (size - 1));
        index[i] = std::min(int(value), size - 2);
        t[i] = value - index[i];
    }
    Rgb result{};
    if (dimensions == 1) {
        for (int i = 0; i < 3; ++i)
            result[i] = std::lerp(samples[index[i]][i], samples[index[i] + 1][i], t[i]);
    } else {
        const int stride = size * size;
        const int base = index[0] + index[1] * size + index[2] * stride;
        for (int c = 0; c < 3; ++c) {
            const auto row = [&](int pos) {
                return std::lerp(samples[pos][c], samples[pos + 1][c], t[0]);
            };
            const auto slice = [&](int pos) { return std::lerp(row(pos), row(pos + size), t[1]); };
            result[c] = std::lerp(slice(base), slice(base + stride), t[2]);
        }
    }
    return result;
}

E writeLut(const QString &path, const Lut &lut)
{
    const auto suffix = QFileInfo(path).suffix().toLower();
    const bool isCube = suffix == u"cube", three = suffix == u"3dl", spi = suffix == u"spi3d",
               ramp = suffix == u"spi1d";
    if (!isCube && !(ramp && lut.dimensions == 1)
        && !(lut.dimensions == 3 && lut.unit() && (spi || (three && lut.normalized()))))
        return E::Unsupported;
    QFile file(path);
    if (!file.open(QFile::WriteOnly | QFile::NewOnly))
        return E::Write;
    auto discard = qScopeGuard([&] { file.remove(); });
    QByteArray data;
    auto append = [&](auto v, char end = ' ') {
        char buffer[64];
        const auto pos = std::to_chars(buffer, buffer + sizeof buffer, v);
        data.append(buffer, pos.ptr - buffer);
        data.append(end);
    };
    auto triple = [&](const Rgb &v) {
        append(v[0]);
        append(v[1]);
        append(v[2], '\n');
    };
    const int n = lut.size;
    if (isCube) {
        data += lut.dimensions == 1 ? "LUT_1D_SIZE " : "LUT_3D_SIZE ";
        append(n, '\n');
        data += "DOMAIN_MIN ";
        triple(lut.low);
        data += "DOMAIN_MAX ";
        triple(lut.high);
    } else if (ramp) {
        data += "Version 1\nFrom ";
        append(lut.low[0]);
        append(lut.high[0], '\n');
        data += "Length ";
        append(n, '\n');
        data += "Components 3\n{\n";
    } else if (spi) {
        data += "SPILUT 1.0\n3 3\n";
        append(n);
        append(n);
        append(n, '\n');
    } else {
        data += "# STUDIO_3DL_BITS 12\n";
        const int stops = n < 4 ? 17 : n;
        for (int i = 0; i < stops; ++i)
            append(qRound(1023.0 * i / (stops - 1)), i == stops - 1 ? '\n' : ' ');
    }
    for (int i = 0; i < int(lut.samples.size()); ++i) {
        if (spi) {
            append(i / (n * n));
            append(i / n % n);
            append(i % n);
        }
        const auto &sample = lut.samples[spi || three ? reversed(i, n) : i];
        if (three) {
            for (int j = 0; j < 3; ++j)
                append(qRound(sample[j] * 4095), j == 2 ? '\n' : ' ');
        } else
            triple(sample);
        if (data.size() >= 65536) {
            if (file.write(data) != data.size())
                return E::Write;
            if (file.pos() > maxBytes)
                return E::TooLarge;
            data.clear();
        }
    }
    if (ramp)
        data += "}\n";
    if (file.write(data) != data.size() || !file.flush())
        return E::Write;
    if (file.size() > maxBytes)
        return E::TooLarge;
    file.close();
    Lut check;
    if (readLut(path, check) != E::None || check.size != n || check.dimensions != lut.dimensions
        || check.low != lut.low || check.high != lut.high)
        return E::Verify;
    for (size_t i = 0; i < check.samples.size(); ++i)
        for (int c = 0; c < 3; ++c)
            if (std::abs(check.samples[i][c] - lut.samples[i][c])
                > (three ? 0.5006f / 4095.0f : 0.f))
                return E::Verify;
    discard.dismiss();
    return E::None;
}
} // namespace colorTool
