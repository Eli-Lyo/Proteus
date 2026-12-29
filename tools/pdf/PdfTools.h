// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#pragma once

#include <QString>

// The controller owns the private output directory and publishes it only after
// the worker has reopened every result and reported the selected page count.
int runPdfJob(const QString &manifest);
