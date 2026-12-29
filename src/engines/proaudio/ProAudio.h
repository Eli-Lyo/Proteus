// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#pragma once

#include "platform/ToolProcess.h"

class QFile;

namespace engineer {

QList<FileFormat> proAudioTargets();
ImportIssue inspectProAudio(QFile &file, FileSource &source, const CancelCheck &canceled);
ConversionError convertProAudio(const FileSource &source, FileFormat target, const QString &output,
                                const ConversionOptions &options, const CancelCheck &canceled,
                                const ProgressCallback &progress = {});
bool validateProAudio(const FileSource &source, FileFormat target, const QString &output,
                      const ConversionOptions &options, const CancelCheck &canceled);

} // namespace engineer
