// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#pragma once
namespace colorTool {
enum class Error { None, Read, Invalid, Unsupported, TooLarge, Write, Verify };
inline constexpr int maxBytes = 128 * 1024 * 1024;
inline constexpr int maxAxis = 129;
inline constexpr int maxRamp = 65536;
} // namespace colorTool
