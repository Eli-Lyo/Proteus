// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#pragma once

#include <QString>

class QFile;
class QFileInfo;

namespace engineer {
QString fileIdentity(QFile &file, const QFileInfo &info);
}
