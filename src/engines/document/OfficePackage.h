// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#pragma once

#include "platform/ToolProcess.h"

class QFile;

namespace engineer {

ImportIssue inspectOfficeContainer(QFile &file, FileFormat format, const CancelCheck &canceled);

} // namespace engineer
