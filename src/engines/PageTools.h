// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#pragma once
#include "platform/ToolProcess.h"

namespace engineer {
// Page-producing operations use a private sibling directory until the
// underlying worker has validated the complete result.
bool pageOperation(FileFormat input, FileFormat target);
bool folderOutput(FileFormat input, FileFormat target);
ConversionError convertPages(const QList<ConversionJob> &jobs, FileFormat target,
                             const ConversionOptions &options, const QString &stage,
                             const CancelCheck &canceled, const ProgressCallback &progress);
} // namespace engineer
