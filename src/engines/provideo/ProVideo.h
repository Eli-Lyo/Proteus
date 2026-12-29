// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#pragma once

#include "platform/ToolProcess.h"

class QFile;

namespace engineer {

// Identify animation containers before category selection. Static images
// stay in the existing image conversion pipeline, even with Pro Video installed.
FileFormat detectAnimation(const QString &path, FileFormat suffixFormat);
QList<FileFormat> proVideoTargets();
ImportIssue inspectProVideo(QFile &file, FileSource &source, const CancelCheck &canceled = {});
ConversionError convertProVideo(const FileSource &source, FileFormat target, const QString &stage,
                                const CancelCheck &canceled, const ProgressCallback &progress = {});
// Index refers to the absolute ffprobe stream number, not an ordinal.
ConversionError extractSubtitle(const FileSource &source, int streamIndex, const QString &srtStage,
                                const CancelCheck &canceled = {});

} // namespace engineer
