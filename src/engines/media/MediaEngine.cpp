// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#include "MediaEngine.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <cmath>

using namespace Qt::StringLiterals;

namespace engineer {
namespace {

using F = FileFormat;

// Check a short signature before launching a parser. No URL, playlist, concat
// script, raw image sequence or arbitrary demuxer is accepted as media.
bool plausibleHeader(F format, const QByteArray &head)
{
    if (head.size() < 8)
        return false;
    switch (format) {
    case F::Wav:
        return (head.startsWith("RIFF") || head.startsWith("RF64")) && head.mid(8, 4) == "WAVE";
    case F::Avi:
        return head.startsWith("RIFF") && head.mid(8, 4) == "AVI ";
    case F::Flac:
        return head.startsWith("fLaC") || head.startsWith("ID3");
    case F::Mp3:
        return head.startsWith("ID3")
               || (quint8(head[0]) == 0xff && (quint8(head[1]) & 0xe0) == 0xe0);
    case F::Ogg:
    case F::Opus:
        return head.startsWith("OggS");
    case F::M4a:
    case F::Mov:
    case F::Mp4: {
        const auto box = head.mid(4, 4);
        return box == "ftyp" || box == "moov" || box == "mdat" || box == "wide" || box == "free";
    }
    case F::Mkv:
    case F::WebM:
        return head.startsWith(QByteArray::fromHex("1a45dfa3"))
               && (format != F::WebM || head.contains("webm"));
    case F::Flv:
        return head.startsWith("FLV");
    default:
        return false;
    }
}

QString demuxer(F format)
{
    switch (format) {
    case F::M4a:
    case F::Mov:
    case F::Mp4:
        return u"mov"_s;
    case F::WebM:
    case F::Mkv:
        return u"matroska"_s;
    case F::Opus:
        return u"ogg"_s;
    default:
        return outputSuffix(format);
    }
}

QStringList inputOptions(F format, const QString &path)
{
    return { u"-protocol_whitelist"_s, u"file"_s, u"-f"_s, demuxer(format), u"-i"_s, path };
}

qint64 duration(const QJsonObject &info)
{
    const auto seconds = info.value("duration"_L1).toString().toDouble();
    return std::isfinite(seconds) && seconds > 0 && seconds < 86400.0 * 365
               ? qRound64(seconds * 1000)
               : 0;
}

QStringList audioOptions(F format)
{
    switch (format) {
    case F::Mp3:
        return { u"-c:a"_s, u"libmp3lame"_s, u"-b:a"_s, u"192k"_s, u"-f"_s, u"mp3"_s };
    case F::Wav:
        return { u"-c:a"_s, u"pcm_s16le"_s, u"-f"_s, u"wav"_s };
    case F::Flac:
        return { u"-c:a"_s, u"flac"_s, u"-f"_s, u"flac"_s };
    case F::M4a:
        return { u"-c:a"_s, u"alac"_s, u"-f"_s, u"ipod"_s };
    case F::Ogg:
        return { u"-c:a"_s, u"libvorbis"_s, u"-q:a"_s, u"5"_s, u"-f"_s, u"ogg"_s };
    case F::Opus:
        return { u"-c:a"_s, u"libopus"_s, u"-b:a"_s, u"128k"_s, u"-f"_s, u"opus"_s };
    default:
        return {};
    }
}

} // namespace

bool readableTrack(QStringView codec, bool video, bool studio)
{
    if (video) {
        return codec == u"av1" || codec == u"vp8" || codec == u"vp9" || codec == u"mjpeg"
               || codec == u"png" || codec == u"rawvideo" || codec == u"ffv1"
               || (studio && (codec == u"apng" || codec == u"gif" || codec == u"webp"
                              || codec == u"webp_anim"));
    }
    return codec.startsWith(u"pcm_") || codec == u"adpcm_ima_qt" || codec == u"adpcm_ima_wav"
           || codec == u"adpcm_ms" || codec == u"mp3" || codec == u"flac" || codec == u"alac"
           || codec == u"opus" || codec == u"vorbis" || (studio && codec == u"wavpack");
}

QStringList commonVideoOptions(F format)
{
    QStringList options{ u"-vf"_s,      u"pad=ceil(iw/2)*2:ceil(ih/2)*2"_s,
                         u"-threads"_s, u"4"_s };
    switch (format) {
    case F::Mp4:
    case F::Mkv:
    case F::WebM:
        options << u"-pix_fmt"_s << u"yuv420p"_s;
        options << u"-c:v"_s << u"libvpx-vp9"_s << u"-row-mt"_s << u"1"_s << u"-cpu-used"_s
                << u"4"_s << u"-crf"_s << u"31"_s << u"-b:v"_s << u"0"_s << u"-c:a"_s
                << u"libopus"_s << u"-b:a"_s << u"128k"_s;
        if (format == F::Mp4)
            options << u"-movflags"_s << u"+faststart"_s;
        options << u"-f"_s << (format == F::Mkv ? u"matroska"_s : outputSuffix(format));
        break;
    case F::Mov:
    case F::Avi:
        options << u"-pix_fmt"_s << u"yuvj420p"_s << u"-c:v"_s << u"mjpeg"_s << u"-q:v"_s
                << u"4"_s << u"-c:a"_s;
        if (format == F::Mov)
            options << u"pcm_s16le"_s << u"-f"_s << u"mov"_s;
        else
            options << u"libmp3lame"_s << u"-b:a"_s << u"192k"_s << u"-f"_s << u"avi"_s;
        break;
    default:
        return {};
    }
    return options;
}

QList<FileFormat> mediaTargets(Category category)
{
    if (!toolAvailable(Tool::Probe) || !toolAvailable(Tool::Transcode))
        return {};
    QList<F> result;
    if (category == Category::Audio) {
        result << F::Mp3 << F::Wav << F::Flac << F::M4a << F::Ogg << F::Opus;
    } else if (category == Category::Video) {
        result << F::WebM << F::Mkv << F::Mp4 << F::Mov << F::Avi;
    }
    return result;
}

bool textSubtitleCodec(QStringView codec)
{
    return codec == u"ass" || codec == u"ssa" || codec == u"subrip" || codec == u"srt"
           || codec == u"webvtt" || codec == u"mov_text" || codec == u"text";
}

ImportIssue inspectMedia(QFile &file, FileSource &source, const CancelCheck &canceled,
                         bool collectSubtitles)
{
    if (!plausibleHeader(source.format, file.peek(4096)))
        return ImportIssue::ContentMismatch;
    const auto category = categoryOf(source.format);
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
        u"format=format_name,duration:stream=index,codec_type,codec_name,profile,width,height,channels,sample_rate,duration:stream_disposition=attached_pic"_s,
        u"-of"_s,
        u"json"_s
    };
    args += inputOptions(source.format, source.path);
    const auto probe = runTool(Tool::Probe, args, 20000, canceled);
    if (probe.status != ToolStatus::Ok)
        return probeFailure(probe.status);
    const auto info = QJsonDocument::fromJson(probe.output).object();
    const auto container = info.value("format"_L1).toObject();
    if (!container.value("format_name"_L1).toString().split(u',').contains(demuxer(source.format)))
        return ImportIssue::ContentMismatch;
    source.durationMs = duration(container);
    const auto streams = info.value("streams"_L1).toArray();
    if (streams.size() > 64)
        return ImportIssue::TooLarge;
    for (const auto &value : streams) {
        const auto stream = value.toObject();
        const auto type = stream.value("codec_type"_L1).toString();
        const auto codec = stream.value("codec_name"_L1).toString();
        if (type == "audio"_L1) {
            if (++source.audioStreams != 1)
                continue;
            if (!readableTrack(codec, false))
                return ImportIssue::MissingDecoder;
            source.channels = stream.value("channels"_L1).toInt();
            source.sampleRate = stream.value("sample_rate"_L1).toString().toInt();
            if (codec.isEmpty() || source.channels <= 0 || source.sampleRate <= 0)
                return ImportIssue::Corrupt;
            if (source.channels > 32 || source.sampleRate > 768000)
                return ImportIssue::TooLarge;
            if (category == Category::Audio)
                source.codec = codec;
        } else if (type == "video"_L1
                   && !stream.value("disposition"_L1).toObject().value("attached_pic"_L1).toInt()) {
            if (++source.videoStreams != 1)
                continue;
            if (!readableTrack(codec, true))
                return ImportIssue::MissingDecoder;
            source.dimensions =
                QSize(stream.value("width"_L1).toInt(), stream.value("height"_L1).toInt());
            if (codec.isEmpty() || source.dimensions.isEmpty())
                return ImportIssue::Corrupt;
            if (qint64(source.dimensions.width()) * source.dimensions.height() > 8192LL * 4320)
                return ImportIssue::TooLarge;
            source.codec = codec;
        } else {
            if (collectSubtitles && type == u"subtitle" && textSubtitleCodec(codec)) {
                const int index = stream.value("index"_L1).toInt(-1);
                if (index >= 0)
                    source.subtitleStreams << index;
            }
            source.extraStreams = true;
            continue;
        }
        if (!source.durationMs)
            source.durationMs = duration(stream);
    }
    if ((category == Category::Audio && (!source.audioStreams || source.videoStreams))
        || (category == Category::Video && !source.videoStreams)
        || (source.format == F::Opus && source.codec != "opus"_L1)
        || (source.format == F::Mp3 && source.codec != "mp3"_L1))
        return ImportIssue::ContentMismatch;
    source.extraStreams |= source.audioStreams > 1 || source.videoStreams > 1;
    return ImportIssue::None;
}

ConversionError convertMedia(const FileSource &source, F target, const QString &output,
                             const CancelCheck &canceled, const ProgressCallback &progress)
{
    const auto category = categoryOf(source.format);
    if (formatForPath(source.path) != source.format
        || (category != Category::Audio && category != Category::Video))
        return ConversionError::UnsupportedSource;
    if (category != categoryOf(target) || formatForPath(output) != target)
        return ConversionError::UnsupportedTarget;
    const bool video = category == Category::Video;
    if (!mediaTargets(category).contains(target))
        return ConversionError::UnsupportedTarget;
    const auto options = video ? commonVideoOptions(target) : audioOptions(target);
    if (options.isEmpty())
        return ConversionError::UnsupportedTarget;
    QStringList args{ u"-nostdin"_s, u"-hide_banner"_s,    u"-v"_s, u"error"_s,    u"-xerror"_s,
                      u"-n"_s,       u"-filter_threads"_s, u"2"_s,  u"-threads"_s, u"4"_s };
    QByteArray pending;
    int last = 0;
    OutputSink sink;
    if (progress && source.durationMs > 0) {
        args << u"-nostats"_s << u"-stats_period"_s << u"0.4"_s << u"-progress"_s << u"pipe:1"_s;
        // Only the encoder's reported timestamp contributes to progress. Keep
        // the final percent for verification and atomic publication.
        sink = [&](const QByteArray &bytes) {
            pending += bytes;
            qsizetype end = 0;
            while ((end = pending.indexOf('\n')) >= 0) {
                const auto line = pending.left(end).trimmed();
                pending.remove(0, end + 1);
                if (!line.startsWith("out_time_us="))
                    continue;
                const auto us = line.mid(12).toLongLong();
                if (us <= 0)
                    continue;
                const int percent = int(qMin(99.0, double(us) / double(source.durationMs) / 10.0));
                if (percent > last) {
                    last = percent;
                    progress(percent);
                }
            }
            if (pending.size() > 4096)
                pending.clear();
        };
    }
    args += inputOptions(source.format, source.path);
    if (video)
        args << u"-map"_s << u"0:V:0"_s << u"-map"_s << u"0:a:0?"_s;
    else
        args << u"-map"_s << u"0:a:0"_s << u"-vn"_s;
    args << u"-sn"_s << u"-dn"_s << u"-map_chapters"_s << u"-1"_s;
    if (source.channels > 2 && target != F::Wav && target != F::Flac)
        args << u"-ac"_s << u"2"_s;
    args += options;
    args << output;
    return toolFailure(runTool(Tool::Transcode, args, 12 * 60 * 60 * 1000, canceled, sink).status);
}

bool validateMedia(const FileSource &source, F target, const QString &output,
                   const CancelCheck &canceled)
{
    QFile file(output);
    FileSource result;
    result.format = target;
    result.path = output;
    if (!file.open(QIODevice::ReadOnly)
        || inspectMedia(file, result, canceled) != ImportIssue::None)
        return false;
    if ((target == F::M4a && result.codec != u"alac")
        || ((target == F::Mp4 || target == F::Mkv || target == F::WebM) && result.codec != u"vp9")
        || ((target == F::Mov || target == F::Avi) && result.codec != u"mjpeg"))
        return false;
    if (result.videoStreams != (source.videoStreams ? 1 : 0)
        || result.audioStreams != (source.audioStreams ? 1 : 0))
        return false;
    // Allow frame rounding, encoder priming and imprecise durations in VBR containers.
    if (source.durationMs > 2000 && result.durationMs > 0
        && result.durationMs + qMax<qint64>(1000, source.durationMs / 10) < source.durationMs)
        return false;
    QStringList args{ u"-nostdin"_s, u"-v"_s, u"error"_s, u"-xerror"_s, u"-threads"_s, u"2"_s };
    args += inputOptions(target, output);
    args << u"-t"_s << u"0.25"_s << u"-f"_s << u"null"_s << u"-"_s;
    return runTool(Tool::Transcode, args, 30000, canceled).status == ToolStatus::Ok;
}

} // namespace engineer
