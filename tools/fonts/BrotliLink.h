// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
// The encoder is linked statically. Its common data symbols are imported from
// the Brotli runtime already deployed with JPEG XL.
#define BROTLI_SHARED_COMPILATION
#include <brotli/port.h>
#undef BROTLI_ENC_API
#define BROTLI_ENC_API
