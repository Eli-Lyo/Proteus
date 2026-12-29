// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#pragma once
#include "platform/ToolProcess.h"

namespace engineer {
QList<FileFormat> fontTargets(FileFormat input, FileFormat outline = FileFormat::Unknown);
QList<FileFormat> fontTargets(const FileSource &source);
// Metadata only. Intersect with available formats when filtering a batch.
QList<FileFormat> fontTargetsForOutline(const FileSource &source);
ImportIssue inspectFont(FileSource &source, const CancelCheck &canceled = {});
ConversionError convertFont(const FileSource &source, FileFormat target, const QString &stage,
                            const CancelCheck &canceled = {});
} // namespace engineer
