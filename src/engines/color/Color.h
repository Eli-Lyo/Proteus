// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#pragma once
#include "platform/ToolProcess.h"

namespace engineer {
ImportIssue inspectColor(FileSource &source, const CancelCheck &canceled = {});
QList<FileFormat> colorTargets(const FileSource &source);
// Metadata only. Intersect with available formats when filtering a batch.
QList<FileFormat> colorTargetsForLut(const FileSource &source);
ConversionError convertColor(const FileSource &source, FileFormat target, const QString &stage,
                             const CancelCheck &canceled = {});
bool supportsImageLut(FileFormat target);
ConversionError applyImageLut(const FileSource &source, FileFormat target, const QString &stage,
                              const QString &lutPath, const CancelCheck &canceled,
                              const ConversionOptions &options = {});
} // namespace engineer
