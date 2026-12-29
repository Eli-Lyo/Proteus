// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#pragma once
#include "platform/ToolProcess.h"

namespace engineer {

ImportIssue inspectProImage(FileSource &source, const CancelCheck &canceled);
ConversionError convertProImage(const FileSource &source, FileFormat target, const QString &stage,
                                const CancelCheck &canceled, const ConversionOptions &options = {});

} // namespace engineer
