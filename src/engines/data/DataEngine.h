// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#pragma once

#include "platform/ToolProcess.h"

class QFile;

namespace engineer {

QList<FileFormat> dataTargets(FileFormat input);
ImportIssue inspectData(QFile &file, FileSource &source, bool requireTable,
                        const CancelCheck &canceled);
ConversionError convertData(QFile &input, FileFormat format, FileFormat target, const QString &path,
                            const ConversionOptions &options, const CancelCheck &canceled,
                            const ProgressCallback &progress = {});

} // namespace engineer
