// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#pragma once

#include "ToolProcess.h"

namespace engineer {

QString installedLibreOffice();
QString extensionsDirectory();
bool microsoftOfficeAvailable(DocumentKind kind);
QList<Tool> officeTools(DocumentKind kind);

} // namespace engineer
