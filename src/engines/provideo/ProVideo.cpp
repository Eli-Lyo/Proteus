// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#include "ProVideo.h"
#include "engines/media/MediaEngine.h"

#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QtEndian>

#include <cmath>

using namespace Qt::StringLiterals;

namespace engineer {
namespace {
using F = FileFormat;
using E = ConversionError;
using I = ImportIssue;

// GIF has no frame count. Skip the variable-size palette and data sub-blocks.
// A NETSCAPE extension usually precedes the first frame, even for large images.
bool animatedGif(QByteArrayView data, int *plays = nullptr)
{
    if (data.size() < 13 || (!data.startsWith("GIF89a") && !data.startsWith("GIF87a")))
        return false;
    const auto palette = [](quint8 flags) -> int {
        return (flags & 128) ? 3 << (1 + (flags & 7)) : 0;
    };
    qsizetype pos = 13 + palette(quint8(data[10]));
    int frames = 0;
    bool looping = false;
    while (pos < data.size()) {
        const auto kind = data[pos++];
        if (kind == 0x2c) {
            if (pos + 10 > data.size())
                return false;
            if (++frames == 2)
                return true;
            pos += 10 + palette(quint8(data[pos + 8]));
        } else if (kind == 0x21) {
            if (pos >= data.size())
                return false;
            if (quint8(data[pos]) == 0xff && pos + 17 <= data.size()
                && (data.mid(pos + 2, 11) == "NETSCAPE2.0"
                    || data.mid(pos + 2, 11) == "ANIMEXTS1.0")
                && data[pos + 13] == 3 && data[pos + 14] == 1) {
                looping = true;
                const int repeats = qFromLittleEndian<quint16>(data.data() + pos + 15);
                if (plays)
                    *plays = repeats ? repeats + 1 : 0;
            }
            ++pos;
        } else if (kind == 0x3b) {
            return false;
        } else
            return false;
        while (pos < data.size()) {
            const int length = quint8(data[pos++]);
            if (!length)
                break;
            pos += length;
        }
    }
    return looping && frames > 0;
}

F detect(QFile &file, F suffix)
{
    if (suffix == F::Gif)
        return animatedGif(file.peek(1024 * 1024)) ? F::AnimGif : F::Gif;
    if (suffix == F::WebP) {
        const auto data = file.peek(21);
        return data.size() == 21 && data.startsWith("RIFF") && data.mid(8, 8) == "WEBPVP8X"
                       && (quint8(data[20]) & 2)
                   ? F::AnimWebP
                   : F::WebP;
    }
    if (suffix == F::Png) {
        const auto head = file.peek(8);
        if (head != QByteArrayView("\x89PNG\r\n\x1a\n", 8))
            return suffix;
        qint64 offset = 8;
        // Skip chunk contents, including large ICC profiles.
        for (int n = 0; n < 128 && offset <= file.size() - 12; ++n) {
            if (!file.seek(offset))
                break;
            const auto chunk = file.read(8);
            if (chunk.size() != 8 || chunk.mid(4) == "IDAT" || chunk.mid(4) == "IEND")
                break;
            if (chunk.mid(4) == "acTL" && qFromBigEndian<quint32>(chunk.constData()) == 8)
                return F::Apng;
            offset += 12LL + qFromBigEndian<quint32>(chunk.constData());
        }
    }
    return suffix;
}

F container(F format)
{
    if (format == F::Av1Mp4)
        return F::Mp4;
    return format;
}

QString demuxer(F format, const QByteArray &head)
{
    switch (format) {
    case F::Mp4:
    case F::Mov:
        return u"mov"_s;
    case F::Mkv:
    case F::WebM:
        return u"matroska"_s;
    case F::Flv:
        return u"flv"_s;
    case F::Avi:
        return u"avi"_s;
    case F::AnimGif:
        return head.startsWith("GIF89a") || head.startsWith("GIF87a") ? u"gif"_s : QString{};
    case F::Apng:
        return head.startsWith(QByteArrayView("\x89PNG\r\n\x1a\n", 8)) ? u"apng"_s : QString{};
    case F::AnimWebP:
        return head.startsWith("RIFF") && head.mid(8, 8) == "WEBPVP8X" ? u"webp_anim"_s : QString{};
    case F::Av1:
        return head.startsWith("DKIF") ? u"ivf"_s : u"obu"_s;
    default:
        return {};
    }
}

QStringList input(const QString &path, F format, const QString &demux)
{
    QStringList options{ u"-protocol_whitelist"_s, u"file"_s, u"-f"_s, demux };
    if (isAnimation(format))
        options << u"-ignore_loop"_s << u"1"_s;
    options << u"-i"_s << path;
    return options;
}

struct Animation {
    int plays = 0;
    int frames = 0;
    double ms = 0;
    double lastMs = 0;
};

// ffprobe does not report a duration for APNG or animated WebP. Read only
// chunk headers and timing fields, skipping compressed image data entirely.
// All formats use plays=0 for infinite playback. GIF stores repeats instead.
I animationInfo(QFile &file, F format, Animation &info, const CancelCheck &cancel)
{
    if (!file.seek(0))
        return I::Unreadable;
    if (format == F::AnimGif) {
        info.plays = 1;
        animatedGif(file.peek(1024 * 1024), &info.plays);
        return I::None;
    }
    const auto size = file.size();
    const bool png = format == F::Apng;
    qint64 pos = png ? 8 : 12;
    bool control = false;
    quint32 expected = 0;
    for (int chunks = 0; pos < size; ++chunks) {
        if ((chunks & 127) == 0 && cancel && cancel())
            return I::Canceled;
        if (chunks >= 500000)
            return I::TooLarge;
        if (!file.seek(pos))
            return I::Unreadable;
        const auto header = file.read(8);
        if (header.size() != 8)
            return I::Corrupt;
        const auto kind = header.mid(png ? 4 : 0, 4);
        const qint64 length = png ? qFromBigEndian<quint32>(header.constData())
                                  : qFromLittleEndian<quint32>(header.constData() + 4);
        pos += 8 + length + (png ? 4 : (length & 1));
        if (pos > size)
            return I::Corrupt;
        if (png && kind == "IEND")
            break;
        if (kind == (png ? "acTL" : "ANIM")) {
            if (control || length != (png ? 8 : 6))
                return I::Corrupt;
            const auto data = file.read(length);
            if (data.size() != length)
                return I::Corrupt;
            const auto *p = data.constData();
            if (png)
                expected = qFromBigEndian<quint32>(p);
            const auto plays =
                png ? qFromBigEndian<quint32>(p + 4) : qFromLittleEndian<quint16>(p + 4);
            info.plays = int(qMin<quint32>(65535, plays));
            control = true;
        } else if (kind == (png ? "fcTL" : "ANMF")) {
            if (!control || (png ? length != 26 : length < 16))
                return I::Corrupt;
            const auto data = file.read(png ? 26 : 16);
            if (data.size() != (png ? 26 : 16))
                return I::Corrupt;
            const auto *p = data.constData();
            if (png) {
                const int denominator = qFromBigEndian<quint16>(p + 22);
                info.lastMs =
                    1000.0 * qFromBigEndian<quint16>(p + 20) / (denominator ? denominator : 100);
            } else {
                info.lastMs = qFromLittleEndian<quint32>(p + 12) & 0xffffff;
            }
            info.ms += info.lastMs;
            ++info.frames;
        }
    }
    if (info.frames < 2 || (png && expected != quint32(info.frames)))
        return I::Corrupt;
    return I::None;
}

struct Probe {
    QString pixelFormat;
    Animation animation;
};

I probeVideo(QFile &file, FileSource &src, const CancelCheck &cancel, Probe *detail = nullptr)
{
    if (!file.seek(0))
        return I::Unreadable;
    const auto type = demuxer(src.format, file.peek(65536));
    if (type.isEmpty())
        return I::ContentMismatch;
    // Standard containers already expose all text track indices in the core probe.
    if (!isProVideo(src.format) && !detail)
        return inspectMedia(file, src, cancel, true);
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
        u"format=duration:stream=index,codec_type,codec_name,profile,width,height,pix_fmt,channels,sample_rate,duration,nb_read_packets:stream_disposition=attached_pic"_s,
        u"-of"_s,
        u"json"_s
    };
    if (isAnimation(src.format))
        args << u"-count_packets"_s;
    args += input(src.path, src.format, type);
    const auto result =
        runTool(Tool::VideoProbe, args, isAnimation(src.format) ? 60000 : 20000, cancel);
    if (result.status != ToolStatus::Ok)
        return probeFailure(result.status);
    const auto obj = QJsonDocument::fromJson(result.output).object();
    auto seconds = obj.value("format"_L1).toObject().value("duration"_L1).toString().toDouble();
    const auto streams = obj.value("streams"_L1).toArray();
    if (streams.size() > 64)
        return I::TooLarge;
    int frames = 0;
    for (const auto &item : streams) {
        const auto stream = item.toObject();
        const auto codec = stream.value("codec_name"_L1).toString();
        const auto kind = stream.value("codec_type"_L1).toString();
        if (kind == u"subtitle") {
            const int id = stream.value("index"_L1).toInt(-1);
            if (id >= 0 && textSubtitleCodec(codec))
                src.subtitleStreams << id;
            src.extraStreams = true;
        } else if (kind == u"video"
                   && !stream.value("disposition"_L1).toObject().value("attached_pic"_L1).toInt()) {
            if (++src.videoStreams > 1)
                continue;
            src.codec = codec;
            if (!readableTrack(codec, true, true))
                return I::MissingDecoder;
            src.dimensions =
                QSize(stream.value("width"_L1).toInt(), stream.value("height"_L1).toInt());
            if (src.dimensions.isEmpty() || codec.isEmpty())
                return I::Corrupt;
            if (qint64(src.dimensions.width()) * src.dimensions.height() > 8192LL * 4320)
                return I::TooLarge;
            frames = stream.value("nb_read_packets"_L1).toString().toInt();
            if (detail) {
                detail->pixelFormat = stream.value("pix_fmt"_L1).toString();
            }
            if (!seconds)
                seconds = stream.value("duration"_L1).toString().toDouble();
        } else if (kind == u"audio") {
            if (++src.audioStreams > 1)
                continue;
            if (!readableTrack(codec, false, true))
                return I::MissingDecoder;
            src.sampleRate = stream.value("sample_rate"_L1).toString().toInt();
            src.channels = stream.value("channels"_L1).toInt();
            if (src.sampleRate < 1 || src.channels < 1 || codec.isEmpty())
                return I::Corrupt;
            if (src.sampleRate > 768000 || src.channels > 32)
                return I::TooLarge;
        } else
            src.extraStreams = true;
    }
    if (!src.videoStreams || (src.format == F::Av1 && src.codec != u"av1"))
        return I::ContentMismatch;
    if (isAnimation(src.format)) {
        if (frames < 2)
            return I::Corrupt;
        Animation animation;
        const auto issue = animationInfo(file, src.format, animation, cancel);
        if (issue != I::None)
            return issue;
        if (animation.frames && animation.frames != frames)
            return I::Corrupt;
        if (animation.ms > 0)
            seconds = animation.ms / 1000.0;
        if (detail)
            detail->animation = animation;
    }
    if (seconds > 0 && std::isfinite(seconds) && seconds < 365 * 86400)
        src.durationMs = qRound64(seconds * 1000);
    src.extraStreams |= src.audioStreams > 1 || src.videoStreams > 1;
    return I::None;
}

bool silentTarget(F target)
{
    return isAnimation(target) || target == F::Av1;
}

QStringList videoOptions(F target, const Animation &animation)
{
    QStringList opts{ u"-threads:v"_s, u"4"_s };
    if (isAnimation(target)) {
        opts << u"-fps_mode"_s << u"vfr"_s << u"-enc_time_base"_s << u"demux"_s;
        if (animation.lastMs > 0 && target == F::AnimGif)
            opts << u"-final_delay"_s
                 << QString::number(qBound(1, qRound(animation.lastMs / 10.0), 65535));
        if (animation.lastMs > 0 && target == F::Apng)
            opts << u"-final_delay"_s << u"%1/1000"_s.arg(qMax(1, qRound(animation.lastMs)));
    }
    if (target == F::AnimGif) {
        // Per-frame palettes keep quantization memory bounded on long clips.
        opts
            << u"-filter:v"_s
            << u"split[a][b];[a]palettegen=stats_mode=single[p];[b][p]paletteuse=new=1:dither=sierra2_4a"_s
            << u"-c:v"_s << u"gif"_s << u"-loop"_s
            << QString::number(animation.plays == 1 ? -1 : qMax(0, animation.plays - 1)) << u"-f"_s
            << u"gif"_s;
        return opts;
    }
    if (target == F::Apng)
        return opts << u"-c:v"_s << u"apng"_s << u"-pix_fmt"_s << u"rgba"_s << u"-plays"_s
                    << QString::number(qMin(65535, animation.plays)) << u"-f"_s << u"apng"_s;
    if (target == F::AnimWebP)
        return opts << u"-c:v"_s << u"libwebp_anim"_s << u"-lossless"_s << u"1"_s << u"-pix_fmt"_s
                    << u"bgra"_s << u"-loop"_s << QString::number(qMin(65535, animation.plays))
                    << u"-f"_s << u"webp"_s;
    if (!isProVideo(target))
        return commonVideoOptions(target);
    opts << u"-vf"_s << u"pad=ceil(iw/2)*2:ceil(ih/2)*2"_s << u"-pix_fmt"_s;
    if (target == F::Av1 || target == F::Av1Mp4) {
        opts << u"yuv420p10le"_s << u"-c:v"_s << u"libaom-av1"_s << u"-cpu-used"_s << u"8"_s
             << u"-crf"_s << u"32"_s << u"-b:v"_s << u"0"_s << u"-row-mt"_s << u"1"_s;
        if (target == F::Av1)
            return opts << u"-f"_s << u"ivf"_s;
    } else {
        return {};
    }
    opts << u"-c:a"_s << u"libopus"_s << u"-b:a"_s << u"128k"_s;
    return opts << u"-movflags"_s << u"+faststart"_s << u"-f"_s << u"mp4"_s;
}

bool verified(const FileSource &src, F target, const QString &path, const CancelCheck &cancel,
              const Animation &animation)
{
    FileSource out;
    out.format = container(target);
    out.path = path;
    QFile file(path);
    Probe detail;
    if (!file.open(QIODevice::ReadOnly) || probeVideo(file, out, cancel, &detail) != I::None
        || out.videoStreams != 1
        || out.audioStreams != int(src.audioStreams > 0 && !silentTarget(target)))
        return false;
    if (isAnimation(target) && detail.animation.plays != qMin(65535, animation.plays))
        return false;
    if (out.durationMs > 0 && src.durationMs > 2000
        && out.durationMs + qMax<qint64>(1000, src.durationMs / 10) < src.durationMs)
        return false;
    if ((target == F::Av1 || target == F::Av1Mp4) && out.codec != u"av1")
        return false;
    if ((target == F::Av1Mp4 || target == F::Av1)
        && !detail.pixelFormat.contains(u"10"_s))
        return false;
    file.seek(0);
    QStringList args{ u"-nostdin"_s, u"-v"_s, u"error"_s, u"-xerror"_s, u"-threads"_s, u"2"_s };
    args += input(path, out.format, demuxer(out.format, file.peek(65536)));
    if (!isAnimation(target))
        args << u"-t"_s << u"0.25"_s;
    args << u"-f"_s << u"null"_s << u"-"_s;
    return runTool(Tool::ProVideo, args, isAnimation(target) ? 300000 : 30000, cancel).status
           == ToolStatus::Ok;
}

bool matches(const FileSource &source)
{
    const auto suffix = formatForPath(source.path);
    return categoryOf(source.format) == Category::Video
           && (suffix == source.format || animationSuffix(source.format, suffix))
           && QFileInfo(source.path).isAbsolute();
}
} // namespace

F detectAnimation(const QString &path, F suffixFormat)
{
    if (suffixFormat != F::Gif && suffixFormat != F::WebP && suffixFormat != F::Png)
        return suffixFormat;
    QFile file(path);
    if (!QFileInfo(file).isFile() || !file.open(QIODevice::ReadOnly))
        return suffixFormat;
    return detect(file, suffixFormat);
}

QList<F> proVideoTargets()
{
    auto result = mediaTargets(Category::Video);
    if (!toolAvailable(Tool::ProVideo) || !toolAvailable(Tool::VideoProbe))
        return result;
    return result << F::Av1Mp4 << F::Av1 << F::AnimGif << F::Apng << F::AnimWebP;
}

I inspectProVideo(QFile &file, FileSource &source, const CancelCheck &canceled)
{
    if (!toolAvailable(Tool::VideoProbe) || !toolAvailable(Tool::ProVideo))
        return I::MissingStudio;
    if (!matches(source))
        return I::ContentMismatch;
    return probeVideo(file, source, canceled);
}

E convertProVideo(const FileSource &source, F target, const QString &stage,
                  const CancelCheck &canceled, const ProgressCallback &progress)
{
    if (!matches(source))
        return E::UnsupportedSource;
    const QFileInfo dest(stage);
    if (!dest.isAbsolute() || dest.suffix().toLower() != outputSuffix(target))
        return E::UnsupportedTarget;
    if (dest.exists() || dest.isSymLink())
        return E::Destination;
    QFile file(source.path);
    if (!file.open(QIODevice::ReadOnly))
        return E::Unreadable;
    Animation animation;
    if (isAnimation(source.format) && isAnimation(target)) {
        if (animationInfo(file, source.format, animation, canceled) != I::None || !file.seek(0))
            return E::Decode;
    }
    if (!isProVideo(target) && !mediaTargets(Category::Video).contains(target))
        return E::UnsupportedTarget;
    const auto options = videoOptions(target, animation);
    if (options.isEmpty())
        return E::UnsupportedTarget;
    const auto demux = demuxer(source.format, file.peek(65536));
    if (demux.isEmpty())
        return E::UnsupportedSource;
    QStringList args{ u"-nostdin"_s, u"-v"_s, u"error"_s,           u"-xerror"_s, u"-n"_s,
                      u"-threads"_s, u"4"_s,  u"-filter_threads"_s, u"2"_s };
    QByteArray pending;
    int last = 0;
    OutputSink sink;
    if (progress && source.durationMs > 0) {
        args << u"-nostats"_s << u"-stats_period"_s << u"0.4"_s << u"-progress"_s << u"pipe:1"_s;
        sink = [&](const QByteArray &bytes) {
            pending += bytes;
            qsizetype end;
            while ((end = pending.indexOf('\n')) >= 0) {
                const auto line = pending.left(end).trimmed();
                pending.remove(0, end + 1);
                if (!line.startsWith("out_time_us="))
                    continue;
                const auto us = line.mid(12).toLongLong();
                const int percent =
                    int(qBound(0.0, double(us) / double(source.durationMs) / 10.0, 98.0));
                if (percent > last) {
                    last = percent;
                    progress(percent);
                }
            }
            if (pending.size() > 4096)
                pending.clear();
        };
    }
    args += input(source.path, source.format, demux);
    args << u"-map"_s << u"0:V:0"_s;
    if (silentTarget(target))
        args << u"-an"_s;
    else {
        args << u"-map"_s << u"0:a:0?"_s;
        if (source.channels > 2)
            args << u"-ac"_s << u"2"_s;
    }
    args << u"-sn"_s << u"-dn"_s << u"-map_chapters"_s << u"-1"_s;
    args += options;
    args << stage;
    // Keep the Studio stream mapping and encoder options. A common output
    // never needs the extended filters or the 10-bit output checks.
    const bool commonTarget = !isProVideo(target) && toolAvailable(Tool::Transcode)
                              && toolAvailable(Tool::Probe);
    const bool commonInput = !isProVideo(source.format);
    const auto encoder = commonTarget && commonInput ? Tool::Transcode : Tool::ProVideo;
    const auto result = runTool(encoder, args, 12 * 3600 * 1000, canceled, sink);
    if (result.status != ToolStatus::Ok)
        return toolFailure(result.status);
    if (progress)
        progress(99);
    const bool valid = commonTarget ? validateMedia(source, target, stage, canceled)
                                    : verified(source, target, stage, canceled, animation);
    if (!valid && !(canceled && canceled()))
        return E::Validation;
    return E::None;
}

E extractSubtitle(const FileSource &src, int streamIndex, const QString &stage,
                  const CancelCheck &cancel)
{
    if (!matches(src) || !src.subtitleStreams.contains(streamIndex))
        return E::UnsupportedSource;
    const QFileInfo dest(stage);
    if (!dest.isAbsolute() || dest.exists() || dest.isSymLink())
        return E::Destination;
    QFile file(src.path);
    if (!file.open(QIODevice::ReadOnly))
        return E::Unreadable;
    const auto demux = demuxer(src.format, file.peek(65536));
    if (demux.isEmpty())
        return E::UnsupportedSource;
    QStringList args{ u"-nostdin"_s, u"-v"_s, u"error"_s, u"-xerror"_s, u"-n"_s };
    args += input(src.path, src.format, demux);
    args << u"-map"_s << u"0:%1"_s.arg(streamIndex) << u"-c:s"_s << u"srt"_s << u"-f"_s << u"srt"_s
         << stage;
    const auto result = runTool(Tool::ProVideo, args, 180000, cancel);
    if (result.status != ToolStatus::Ok)
        return toolFailure(result.status);
    QFile text(stage);
    return text.open(QIODevice::ReadOnly) && text.size() > 0 && text.peek(4096).contains("-->")
               ? E::None
               : E::Validation;
}

} // namespace engineer
