// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#pragma once

#include "platform/ToolProcess.h"

class QFile;

namespace engineer {

// The public importer checks the filename before opening any image, document or media reader.
FileFormat importFormat(const QString &path, bool animations);
// A batch can reuse the result of importFormat for ambiguous image suffixes.
// Inspection still checks the suffix, content and file identity.
Inspection inspectSource(const QString &path, Category allowed = Category::Unknown,
                         const CancelCheck &canceled = {}, const QSet<QString> &knownFiles = {},
                         FileFormat classified = FileFormat::Unknown);
QList<FileFormat> targetsFor(FileFormat input);
// Metadata-only filter for fonts and LUTs. Intersect with commonTargets for tool availability.
QList<FileFormat> specificTargets(const FileSource &source);
QList<FileFormat> commonTargets(const QList<FileFormat> &inputs);
bool matchesSnapshot(QFile &input, const FileSource &source);

} // namespace engineer
