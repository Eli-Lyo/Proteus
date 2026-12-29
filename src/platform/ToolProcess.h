// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#pragma once

#include "core/Conversion.h"

#include <QByteArray>
#include <QStringList>

#include <functional>

namespace engineer {

enum class Tool {
    Probe,
    Transcode,
    MicrosoftOffice,
    LibreOffice,
    Pdf,
    Archive,
    ProImaging,
    ProAudio,
    ProAudioProbe,
    ProVideo,
    VideoProbe,
    Subtitle,
    Vector,
    Fonts,
    Color
};
enum class ToolStatus { Ok, Missing, Failed, TimedOut, Canceled };

struct ToolResult {
    ToolStatus status = ToolStatus::Failed;
    int exitCode = -1;
    QByteArray output;
};

using CancelCheck = std::function<bool()>;
using OutputSink = std::function<void(const QByteArray &)>;
QString toolPath(Tool tool);
bool toolAvailable(Tool tool);
ToolResult runTool(Tool tool, const QStringList &arguments, int timeoutMs,
                   const CancelCheck &canceled = {}, const OutputSink &sink = {});
ImportIssue probeFailure(ToolStatus status);
ConversionError toolFailure(ToolStatus status);

} // namespace engineer
