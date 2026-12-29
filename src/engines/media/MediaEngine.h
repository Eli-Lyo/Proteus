// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#pragma once

#include "platform/ToolProcess.h"

class QFile;

namespace engineer {

bool readableTrack(QStringView codec, bool video, bool studio = false);
QStringList commonVideoOptions(FileFormat format);
QList<FileFormat> mediaTargets(Category category);
bool textSubtitleCodec(QStringView codec);
ImportIssue inspectMedia(QFile &file, FileSource &source, const CancelCheck &canceled,
                         bool collectSubtitles = false);
ConversionError convertMedia(const FileSource &source, FileFormat target, const QString &output,
                             const CancelCheck &canceled, const ProgressCallback &progress = {});
bool validateMedia(const FileSource &source, FileFormat target, const QString &output,
                   const CancelCheck &canceled);

} // namespace engineer
