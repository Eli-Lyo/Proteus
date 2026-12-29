// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#pragma once

namespace pro {
// Shared process exit codes. No pointers or platform-specific structs cross the boundary.
enum class Error { None, Invalid, Unsupported, TooLarge, NoComposite, Read, Write, Verify };
} // namespace pro
