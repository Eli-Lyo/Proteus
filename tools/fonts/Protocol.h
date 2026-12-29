// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#pragma once

namespace engineer::fontTool {
constexpr int MaxBytes = 64 * 1024 * 1024;
constexpr int MaxSfnt = 96 * 1024 * 1024;
enum class Error { Ok, Invalid, Unsupported, TooLarge, Read, Write, Verify, Mismatch };
} // namespace engineer::fontTool
