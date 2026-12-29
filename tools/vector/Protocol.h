// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#pragma once
namespace vectorTool {
enum class Error { None, Invalid, Unsupported, TooLarge, Read, Write, Verify };
inline constexpr long long MaxBytes = 32LL * 1024 * 1024;
inline constexpr long long MaxPixels = 67108864;
} // namespace vectorTool
