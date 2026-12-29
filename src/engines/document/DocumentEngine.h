// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#pragma once

#include "platform/ToolProcess.h"

class QFile;

namespace engineer {

ImportIssue inspectDocument(QFile &file, FileSource &source, const CancelCheck &canceled);
ConversionError convertDocument(const FileSource &source, FileFormat target, const QString &output,
                                const CancelCheck &canceled, OfficeProvider *used = nullptr);

} // namespace engineer
