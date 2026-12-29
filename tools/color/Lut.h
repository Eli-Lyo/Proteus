// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#pragma once
#include "Protocol.h"
#include <QString>
#include <array>
#include <vector>

namespace colorTool {
using Rgb = std::array<float, 3>;
struct Lut {
    int dimensions = 0;
    int size = 0;
    Rgb low = { 0, 0, 0 }, high = { 1, 1, 1 };
    // Red is the fastest-changing index, as in Cube and Hald images.
    std::vector<Rgb> samples;
    bool unit() const;
    bool normalized() const;
    Rgb sample(const Rgb &rgb) const;
};
Error readLut(const QString &path, Lut &out);
Error writeLut(const QString &path, const Lut &lut);
} // namespace colorTool
