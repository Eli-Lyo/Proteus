// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#pragma once
#include "platform/ToolProcess.h"

namespace engineer {
QList<FileFormat> subtitleTargets();
ImportIssue inspectSubtitle(FileSource &source, const CancelCheck &canceled);
ConversionError convertSubtitle(const FileSource &source, FileFormat target, const QString &output,
                                int track, const CancelCheck &canceled);
} // namespace engineer
