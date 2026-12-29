// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#pragma once

#include "platform/ToolProcess.h"

namespace engineer {

ImportIssue inspectArchive(FileSource &source, const CancelCheck &canceled = {});

// Stage must be absent inside the caller's private workspace. Extract creates
// a directory, other targets create one file. Only publish on success.
ConversionError convertArchive(const FileSource &source, FileFormat target, const QString &stage,
                               const CancelCheck &canceled = {},
                               const ProgressCallback &progress = {});

} // namespace engineer
