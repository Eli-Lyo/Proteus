// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#pragma once

#include "FileSource.h"

#include <QList>
#include <QSet>

#include <functional>

namespace engineer {

using ProgressCallback = std::function<void(int)>;

struct ConversionJob {
    quint64 id;
    FileSource source;
};

enum class TextEncoding { Automatic, Utf8, Utf8Bom, Utf16LE, Utf16BE };
enum class LineEnding { Automatic, LF, CRLF };

struct ConversionOptions {
    TextEncoding encoding = TextEncoding::Automatic;
    LineEnding lineEnding = LineEnding::Automatic;
    bool rewriteText() const
    {
        return encoding != TextEncoding::Automatic || lineEnding != LineEnding::Automatic;
    }
    QString pageRange;
    int dpi = 150;
    int tiffPage = 1;
    QString profile;
    QString lutPath;
    double exposure = 0;
    int toneMap = 0;
    int audioBits = 0;
    int audioRate = 0;
    int subtitleTrack = 0; // Ordinal among text tracks (zero based).
};

struct ConversionBatch {
    FileFormat target = FileFormat::Unknown;
    QString directory;
    QList<ConversionJob> jobs;
    QSet<QString> inputPaths;
    ConversionOptions options;
};

enum class ConversionState {
    Ready,
    Queued,
    Running,
    Succeeded,
    Copied,
    AlreadyInFolder,
    Failed,
    Canceled
};
enum class ConversionError {
    None,
    UnsupportedTarget,
    Unreadable,
    SourceChanged,
    Decode,
    Destination,
    Encode,
    Write,
    Validation,
    Commit,
    UnsupportedSource,
    MissingTool,
    TimedOut,
    ToolFailed,
    OfficeUnavailable,
    OfficeIncompatible,
    NoText,
    ProtectedDocument,
    InvalidPages,
    LimitExceeded,
    DataMapping,
    DataLimit
};

enum class OfficeProvider { None, Microsoft, LibreOffice };

struct ConversionResult {
    quint64 id = 0;
    ConversionState state = ConversionState::Ready;
    ConversionError error = ConversionError::None;
    QString output;
    qint64 bytes = 0;
    qint64 elapsedMs = 0;
    OfficeProvider office = OfficeProvider::None;
};

} // namespace engineer
