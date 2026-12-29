// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#include "ProAudio.h"
#include "engines/media/MediaEngine.h"

#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <cmath>

using namespace Qt::StringLiterals;

namespace engineer {
namespace {

using F = FileFormat;

QString demuxer(F format)
{
    switch (format) {
    case F::Alac:
    case F::M4a:
        return u"mov"_s;
    case F::Aiff:
        return u"aiff"_s;
    case F::WavPack:
        return u"wv"_s;
    case F::Opus:
    case F::Ogg:
        return u"ogg"_s;
    case F::Wav:
    case F::Flac:
    case F::Mp3:
        return outputSuffix(format);
    default:
        return {};
    }
}

// Do not ask FFmpeg to guess the input format. The demuxer, container
// signature and first audio stream must all match the selected input type.
bool headerMatches(F format, const QByteArray &header)
{
    if (header.size() < 8)
        return false;
    switch (format) {
    case F::Aiff:
        return header.startsWith("FORM")
               && (header.mid(8, 4) == "AIFF" || header.mid(8, 4) == "AIFC");
    case F::WavPack:
        return header.startsWith("wvpk");
    case F::Wav:
        return (header.startsWith("RIFF") || header.startsWith("RF64"))
               && header.mid(8, 4) == "WAVE";
    case F::Mp3:
        return header.startsWith("ID3")
               || (quint8(header[0]) == 0xff && (quint8(header[1]) & 0xe0) == 0xe0);
    case F::Flac:
        return header.startsWith("fLaC") || header.startsWith("ID3");
    case F::M4a:
    case F::Alac: {
        const auto box = header.mid(4, 4);
        return box == "ftyp" || box == "moov" || box == "mdat" || box == "wide" || box == "free";
    }
    case F::Ogg:
    case F::Opus:
        return header.startsWith("OggS");
    default:
        return false;
    }
}

QString codecFor(F format)
{
    switch (format) {
    case F::WavPack:
        return u"wavpack"_s;
    case F::Mp3:
        return u"mp3"_s;
    case F::Opus:
        return u"opus"_s;
    case F::Flac:
        return u"flac"_s;
    case F::Alac:
        return u"alac"_s;
    default:
        return {};
    }
}

bool outputName(F target, const QString &path)
{
    // ALAC is normally published as MPEG-4 audio, with .m4a as its suffix.
    return formatForPath(path) == (target == F::Alac ? F::M4a : target);
}

QStringList input(F type, const QString &path)
{
    return { u"-protocol_whitelist"_s, u"file"_s, u"-f"_s, demuxer(type), u"-i"_s, path };
}

qint64 durationMs(const QJsonObject &info)
{
    const double duration = info.value("duration"_L1).toString().toDouble();
    return duration > 0 && duration < 365.0 * 86400 ? qRound64(duration * 1000.0) : 0;
}

int bitDepth(const FileSource &source, F target, const ConversionOptions &options)
{
    const int limit = target == F::Flac || target == F::Alac ? 24 : 32;
    if (options.audioBits)
        return options.audioBits > limit ? 0 : options.audioBits;
    return source.audioBits > 24 ? limit : source.audioBits > 16 ? 24 : 16;
}

QStringList encoding(const FileSource &source, F target, const ConversionOptions &options)
{
    QStringList args;
    if (supportsAudioOptions(target)) {
        const int bits = bitDepth(source, target, options);
        if ((bits != 16 && bits != 24 && bits != 32) || options.audioRate < 0
            || (options.audioRate && options.audioRate < 8000) || options.audioRate > 384000)
            return {};
        if (options.audioRate)
            args << u"-ar"_s << QString::number(options.audioRate);
        if (target == F::Wav || target == F::Aiff) {
            const auto codec = (target == F::Wav ? u"pcm_s%1le"_s : u"pcm_s%1be"_s).arg(bits);
            args << u"-c:a"_s << codec << u"-f"_s << demuxer(target);
            if (target == F::Wav)
                args << u"-rf64"_s << u"auto"_s;
            return args;
        }
        auto sampleFormat = bits == 16 ? u"s16"_s : u"s32"_s;
        if (target != F::Flac)
            sampleFormat += u'p';
        args << u"-c:a"_s << codecFor(target) << u"-sample_fmt"_s << sampleFormat
             << u"-bits_per_raw_sample"_s << QString::number(bits) << u"-f"_s
             << (target == F::Alac ? u"ipod"_s : demuxer(target));
        return args;
    }
    if (source.channels > 2)
        args << u"-ac"_s << u"2"_s;
    switch (target) {
    case F::Mp3:
        args << u"-c:a"_s << u"libmp3lame"_s << u"-b:a"_s << u"192k"_s << u"-f"_s << u"mp3"_s;
        break;
    case F::Opus:
        args << u"-c:a"_s << u"libopus"_s << u"-b:a"_s << u"128k"_s << u"-f"_s << u"opus"_s;
        break;
    case F::Ogg:
        args << u"-c:a"_s << u"libvorbis"_s << u"-q:a"_s << u"5"_s << u"-f"_s << u"ogg"_s;
        break;
    default:
        return {};
    }
    return args;
}

} // namespace

QList<FileFormat> proAudioTargets()
{
    if (!toolAvailable(Tool::ProAudio) || !toolAvailable(Tool::ProAudioProbe))
        return {};
    auto targets = mediaTargets(Category::Audio);
    // Studio uses the precision-aware ALAC target for the same M4A container.
    targets.removeAll(F::M4a);
    return targets << F::Aiff << F::Alac << F::WavPack;
}

ImportIssue inspectProAudio(QFile &file, FileSource &source, const CancelCheck &canceled)
{
    const auto format = source.format;
    if (formatForPath(source.path) != format || !headerMatches(format, file.peek(32)))
        return ImportIssue::ContentMismatch;
    QStringList args{
        u"-v"_s,
        u"error"_s,
        u"-max_alloc"_s,
        u"268435456"_s,
        u"-probesize"_s,
        u"8388608"_s,
        u"-analyzeduration"_s,
        u"5000000"_s,
        u"-show_entries"_s,
        u"format=format_name,duration:stream=codec_type,codec_name,channels,sample_rate,duration,bits_per_sample,bits_per_raw_sample:stream_disposition=attached_pic"_s,
        u"-of"_s,
        u"json"_s
    };
    args += input(format, source.path);
    // The shared core build can inspect ordinary containers, including ALAC
    // in M4A. Keep the Studio metadata and codec checks on both routes.
    const auto probe = !isProAudio(format) && toolAvailable(Tool::Probe) ? Tool::Probe
                                                                        : Tool::ProAudioProbe;
    const auto result = runTool(probe, args, 20000, canceled);
    if (result.status == ToolStatus::Missing)
        return ImportIssue::MissingStudio;
    if (result.status != ToolStatus::Ok)
        return probeFailure(result.status);
    const auto json = QJsonDocument::fromJson(result.output).object();
    const auto container = json.value("format"_L1).toObject();
    if (!container.value("format_name"_L1).toString().split(u',').contains(demuxer(format)))
        return ImportIssue::ContentMismatch;
    const auto streams = json.value("streams"_L1).toArray();
    if (streams.size() > 64)
        return ImportIssue::TooLarge;
    source.durationMs = durationMs(container);
    source.audioStreams = 0;
    source.extraStreams = streams.size() > 1;
    for (const auto &value : streams) {
        const auto stream = value.toObject();
        const auto type = stream.value("codec_type"_L1).toString();
        if (type == u"video"
            && !stream.value("disposition"_L1).toObject().value("attached_pic"_L1).toInt())
            return ImportIssue::ContentMismatch;
        if (type != u"audio" || ++source.audioStreams != 1)
            continue;
        source.channels = stream.value("channels"_L1).toInt();
        source.sampleRate = stream.value("sample_rate"_L1).toString().toInt();
        source.codec = stream.value("codec_name"_L1).toString();
        if (!readableTrack(source.codec, false, true))
            return ImportIssue::MissingDecoder;
        source.audioBits = stream.value("bits_per_raw_sample"_L1).toString().toInt();
        if (!source.audioBits)
            source.audioBits = stream.value("bits_per_sample"_L1).toInt();
        if (!source.durationMs)
            source.durationMs = durationMs(stream);
        if (source.channels < 1 || source.sampleRate < 1 || source.codec.isEmpty())
            return ImportIssue::Corrupt;
        if (source.channels > 32 || source.sampleRate > 768000 || source.audioBits > 64)
            return ImportIssue::TooLarge;
        const auto expected = codecFor(format);
        if (!expected.isEmpty() && source.codec != expected)
            return ImportIssue::ContentMismatch;
    }
    return source.audioStreams ? ImportIssue::None : ImportIssue::ContentMismatch;
}

ConversionError convertProAudio(const FileSource &source, FileFormat target, const QString &output,
                                const ConversionOptions &options, const CancelCheck &canceled,
                                const ProgressCallback &progress)
{
    if (formatForPath(source.path) != source.format || demuxer(source.format).isEmpty()
        || !QFileInfo(source.path).isAbsolute())
        return ConversionError::UnsupportedSource;
    const auto settings = encoding(source, target, options);
    if (!outputName(target, output) || settings.isEmpty() || !QFileInfo(output).isAbsolute())
        return ConversionError::UnsupportedTarget;
    QStringList args{ u"-nostdin"_s, u"-v"_s, u"error"_s,      u"-xerror"_s,   u"-n"_s,
                      u"-threads"_s, u"2"_s,  u"-max_alloc"_s, u"268435456"_s, u"-filter_threads"_s,
                      u"2"_s };
    OutputSink sink;
    QByteArray pending;
    int last = 0;
    if (progress && source.durationMs > 0) {
        args << u"-nostats"_s << u"-stats_period"_s << u"0.4"_s << u"-progress"_s << u"pipe:1"_s;
        sink = [&](const QByteArray &block) {
            pending += block;
            qsizetype pos;
            while ((pos = pending.indexOf('\n')) >= 0) {
                const auto line = pending.first(pos);
                pending.remove(0, pos + 1);
                if (!line.startsWith("out_time_us="))
                    continue;
                const auto us = line.mid(12).trimmed().toLongLong();
                if (us <= 0)
                    continue;
                const int percent = int(qMin(99.0, double(us) / double(source.durationMs) / 10.0));
                if (percent > last)
                    progress(last = percent);
            }
            if (pending.size() > 4096)
                pending.clear();
        };
    }
    args += input(source.format, source.path);
    args << u"-map"_s << u"0:a:0"_s << u"-vn"_s << u"-sn"_s << u"-dn"_s << u"-map_chapters"_s
         << u"-1"_s;
    args += settings;
    args << output;
    // Keep precision, explicit audio options and professional formats on Studio.
    // Both builds support the same settings for the standard lossy encoders.
    const bool common = !isProAudio(source.format) && !isProAudio(target)
                        && !supportsAudioOptions(target);
    const auto encoder = common && toolAvailable(Tool::Transcode) ? Tool::Transcode : Tool::ProAudio;
    return toolFailure(runTool(encoder, args, 12 * 60 * 60 * 1000, canceled, sink).status);
}

bool validateProAudio(const FileSource &source, FileFormat target, const QString &output,
                      const ConversionOptions &options, const CancelCheck &canceled)
{
    if (!outputName(target, output))
        return false;
    QFile file(output);
    FileSource encoded;
    encoded.path = output;
    encoded.format = formatForPath(output);
    if (!file.open(QIODevice::ReadOnly)
        || inspectProAudio(file, encoded, canceled) != ImportIssue::None
        || encoded.audioStreams != 1 || encoded.videoStreams)
        return false;
    if (target == F::Alac && encoded.codec != u"alac")
        return false;
    if (supportsAudioOptions(target)
        && (encoded.audioBits != bitDepth(source, target, options)
            || encoded.sampleRate != (options.audioRate ? options.audioRate : source.sampleRate)
            || encoded.channels != source.channels))
        return false;
    if (source.durationMs > 2000 && encoded.durationMs > 0
        && encoded.durationMs + qMax<qint64>(1000, source.durationMs / 10) < source.durationMs)
        return false;
    QStringList args{ u"-nostdin"_s, u"-v"_s, u"error"_s, u"-xerror"_s, u"-threads"_s, u"2"_s };
    args += input(encoded.format, output);
    args << u"-t"_s << u"0.25"_s << u"-f"_s << u"null"_s << u"-"_s;
    const auto decoder = !isProAudio(encoded.format) && toolAvailable(Tool::Transcode)
                             ? Tool::Transcode
                             : Tool::ProAudio;
    return runTool(decoder, args, 30000, canceled).status == ToolStatus::Ok;
}

} // namespace engineer
