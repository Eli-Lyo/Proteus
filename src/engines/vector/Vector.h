// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#pragma once
#include "platform/ToolProcess.h"

namespace engineer {
ImportIssue inspectVector(FileSource &source, const CancelCheck &canceled = {});
QList<FileFormat> vectorTargets(FileFormat input);
ConversionError convertVector(const FileSource &source, FileFormat target, const QString &stage,
                              const CancelCheck &canceled, const ConversionOptions &options = {});
} // namespace engineer
