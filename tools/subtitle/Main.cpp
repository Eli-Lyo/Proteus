// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#include "../StudioRead.h"

#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QStringConverter>
#include <algorithm>
#include <cstdio>
#include <optional>

using namespace Qt::StringLiterals;
namespace {
struct Cue {
    qint64 begin, end;
    QString text;
};
using Cues = QList<Cue>;

constexpr qint64 maxBytes = 16 * 1024 * 1024;
constexpr int maxCues = 100000;
constexpr qint64 endLimit = 1000LL * 60 * 60 * 1000;

QString loadText(const QString &path)
{
    QFile data(path);
    const QFileInfo info(path);
    QByteArray bytes;
    if (!info.isAbsolute() || !info.isFile() || !data.open(QIODevice::ReadOnly)
        || engineer::studio::readFile(data, maxBytes, bytes) != engineer::studio::ReadStatus::Ok
        || bytes.isEmpty())
        return {};
    const auto encoding = QStringConverter::encodingForData(bytes).value_or(QStringConverter::Utf8);
    QStringDecoder reader(encoding, QStringConverter::Flag::Stateless);
    QString text = reader(bytes);
    if (reader.hasError() || text.contains(QChar::Null))
        return {};
    return text.replace(u"\r\n"_s, u"\n"_s).replace(u'\r', u'\n').trimmed();
}

std::optional<qint64> clockMs(const QString &text, bool lrc = false)
{
    static const QRegularExpression pattern(
        uR"(^(?:(\d{1,3}):)?(\d{1,5}):([0-5]\d)(?:[.,](\d{1,3}))?$)"_s);
    auto m = pattern.match(text.trimmed());
    if (!m.hasMatch())
        return {};
    auto h = m.captured(1).toLongLong(), minutes = m.captured(2).toLongLong();
    if ((lrc && m.hasCaptured(1)) || (!lrc && minutes > 59))
        return {};
    return (h * 3600 + minutes * 60 + m.captured(3).toInt()) * 1000
           + m.captured(4).leftJustified(3, u'0').toInt();
}

QString plain(QString text)
{
    static const QRegularExpression tags(
        uR"(<(?:/?(?:b|i|u|s|ruby|rt|font|c|v|lang)(?:[ .][^<>\n]{0,512})?|\d[\d:.]{5,15})>)"_s,
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression ass(uR"(\{\\[^{}\n]{0,2048}\})"_s);
    text.remove(tags).remove(ass);
    return text.replace(u"&lt;"_s, u"<"_s)
        .replace(u"&gt;"_s, u">"_s)
        .replace(u"&amp;"_s, u"&"_s)
        .trimmed();
}

bool add(Cues &cues, qint64 start, qint64 end, QString text)
{
    text = text.trimmed();
    if (cues.size() >= maxCues || start < 0 || start >= end || end >= endLimit
        || text.size() > 65536 || text.isEmpty())
        return false;
    cues.append({ start, end, std::move(text) });
    return true;
}

bool timedBlocks(const QStringList &lines, bool vtt, Cues &out)
{
    int index = 0;
    if (vtt) {
        if (lines.isEmpty()
            || !(lines.first() == u"WEBVTT" || lines.first().startsWith(u"WEBVTT ")))
            return false;
        ++index;
        while (index < lines.size() && !lines[index].trimmed().isEmpty())
            ++index;
    }
    static const QRegularExpression timing(uR"(^(\S+)\s+-->\s+(\S+)(?:\s+.*)?$)"_s);
    while (index < lines.size()) {
        if (lines[index].trimmed().isEmpty()) {
            ++index;
            continue;
        }
        int end = index;
        while (end < lines.size() && !lines[end].trimmed().isEmpty())
            ++end;
        QString header = lines[index].trimmed();
        if (vtt
            && (header == u"NOTE" || header.startsWith(u"NOTE ") || header == u"STYLE"
                || header == u"REGION")) {
            index = end;
            continue;
        }
        if (!header.contains(u"-->")) {
            bool numeric = false;
            header.toUInt(&numeric);
            if ((!vtt && !numeric) || ++index >= end)
                return false;
            header = lines[index].trimmed();
        }
        const auto match = timing.match(header);
        if (!match.hasMatch())
            return false;
        const auto a = clockMs(match.captured(1)), b = clockMs(match.captured(2));
        if (!a || !b || ++index >= end)
            return false;
        QStringList body;
        for (; index < end; ++index) {
            if (lines[index].contains(u"-->"))
                return false;
            body << lines[index];
        }
        if (!add(out, *a, *b, plain(body.join(u'\n'))))
            return false;
    }
    return !out.isEmpty();
}

bool scripts(const QStringList &lines, Cues &out)
{
    bool events = false;
    int fields = 10, start = 1, end = 2;
    for (const auto &raw : lines) {
        const auto line = raw.trimmed();
        if (line.startsWith(u'['))
            events = line.compare(u"[Events]", Qt::CaseInsensitive) == 0;
        if (!events)
            continue;
        if (line.startsWith(u"Format:", Qt::CaseInsensitive)) {
            auto names = line.mid(7).toLower().split(u',');
            for (auto &name : names)
                name = name.trimmed();
            fields = int(names.size());
            start = int(names.indexOf(u"start"_s));
            end = int(names.indexOf(u"end"_s));
            if (fields < 3 || fields > 64 || names.last() != u"text" || start < 0 || end < 0)
                return false;
        } else if (line.startsWith(u"Dialogue:", Qt::CaseInsensitive)) {
            const auto values = line.mid(9).split(u',');
            if (values.size() < fields)
                return false;
            const auto a = clockMs(values[start]), b = clockMs(values[end]);
            if (!a || !b)
                return false;
            auto body = values.mid(fields - 1).join(u',');
            if (body.contains(u"\\p1") || body.contains(u"\\p2"))
                return false;
            body.replace(u"\\N"_s, u"\n"_s).replace(u"\\n"_s, u"\n"_s).replace(u"\\h"_s, u" "_s);
            if (!add(out, *a, *b, plain(body)))
                return false;
        }
    }
    return !out.isEmpty();
}

bool lyrics(const QStringList &lines, Cues &out)
{
    static const QRegularExpression offsetTag(uR"(^\[offset:([+-]?\d{1,8})\]$)"_s,
                                              QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression info(uR"(^\[[a-zA-Z]{1,16}:[^\]\n]*\]$)"_s);
    qint64 offset = 0, budget = maxBytes;
    for (const auto &line : lines) {
        const auto input = line.trimmed();
        const auto off = offsetTag.match(input);
        if (off.hasMatch()) {
            offset = off.captured(1).toInt();
            continue;
        }
        if (input.isEmpty() || info.match(input).hasMatch())
            continue;
        int pos = 0;
        QList<qint64> times;
        while (pos < input.size() && input[pos] == u'[') {
            const auto stop = input.indexOf(u']', pos + 1);
            if (stop < 0)
                return false;
            const auto stamp = clockMs(input.mid(pos + 1, stop - pos - 1), true);
            if (!stamp)
                break;
            if (times.size() >= 512)
                return false;
            times.append(*stamp);
            pos = int(stop + 1);
        }
        if (times.isEmpty())
            return false;
        const auto text = input.mid(pos).trimmed();
        if (text.isEmpty())
            continue;
        for (auto t : times) {
            budget -= text.size();
            if (budget < 0 || !add(out, t, t + 3000, text))
                return false;
        }
    }
    std::stable_sort(out.begin(), out.end(),
                     [](const Cue &a, const Cue &b) { return a.begin < b.begin; });
    for (auto &c : out) {
        c.begin = qMax(0LL, c.begin - offset);
        if (c.begin >= endLimit - 3000)
            return false;
    }
    for (int i = 0; i < out.size(); ++i) {
        auto &c = out[i];
        c.end =
            i + 1 < out.size() && out[i + 1].begin > c.begin ? out[i + 1].begin : c.begin + 3000;
    }
    return !out.isEmpty();
}

bool parse(const QString &path, Cues &out)
{
    const auto type = QFileInfo(path).suffix().toLower();
    const auto text = loadText(path);
    if (text.isEmpty() || text.count(u'\n') > 500000)
        return false;
    const auto lines = text.split(u'\n');
    for (const auto &line : lines)
        if (line.size() > 65536)
            return false;
    if (type == u"vtt" || type == u"srt")
        return timedBlocks(lines, type == u"vtt", out);
    if (type == u"ass" || type == u"ssa")
        return scripts(lines, out);
    return type == u"lrc" && lyrics(lines, out);
}

QString stamp(qint64 milliseconds, bool shortTime, bool comma)
{
    const auto ms = shortTime ? milliseconds / 10 : milliseconds;
    const auto unit = shortTime ? 100 : 1000;
    const auto seconds = ms / unit;
    return u"%1:%2:%3%4%5"_s.arg(seconds / 3600, shortTime ? 1 : 2, 10, u'0')
        .arg(seconds / 60 % 60, 2, 10, u'0')
        .arg(seconds % 60, 2, 10, u'0')
        .arg(comma ? u',' : u'.')
        .arg(ms % unit, shortTime ? 2 : 3, 10, u'0');
}

int convert(const QString &path, const Cues &cues)
{
    const QFileInfo info(path);
    if (!info.isAbsolute() || info.exists() || info.isSymLink())
        return 3;
    const auto fmt = info.suffix().toLower();
    const bool ass = fmt == u"ass", script = ass || fmt == u"ssa";
    const bool lrc = fmt == u"lrc", srt = fmt == u"srt", vtt = fmt == u"vtt";
    if (!script && !lrc && !srt && !vtt)
        return 2;
    QString output;
    if (vtt)
        output = u"WEBVTT\n\n"_s;
    if (script) {
        output =
            ass ? u"[Script Info]\nScriptType: v4.00+\nPlayResX: 1280\nPlayResY: 720\n\n"
                  "[V4+ Styles]\nFormat: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, "
                  "OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, "
                  "Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, "
                  "MarginV, Encoding\n"
                  "Style: "
                  "Default,Arial,36,&H00FFFFFF,&H000000FF,&H00000000,&H80000000,0,0,0,0,100,100,0,"
                  "0,1,2,0,2,20,20,28,1\n\n"
                  "[Events]\nFormat: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n"_s
                : u"[Script Info]\nScriptType: v4.00\nPlayResX: 1280\nPlayResY: 720\n\n[V4 "
                  u"Styles]\n"
                  "Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, "
                  "TertiaryColour, BackColour, Bold, Italic, BorderStyle, Outline, Shadow, "
                  "Alignment, MarginL, MarginR, MarginV, AlphaLevel, Encoding\n"
                  "Style: Default,Arial,36,16777215,255,0,0,0,0,1,2,0,2,20,20,28,0,1\n\n"
                  "[Events]\nFormat: Marked, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n"_s;
    }
    Cues expected;
    expected.reserve(cues.size());
    int n = 0;
    for (const auto &c : cues) {
        ++n;
        auto body = c.text;
        if (lrc) {
            body.replace(u'\n', u' ');
            expected.append({ c.begin, 0, body });
            output += u"[%1:%2.%3]"_s.arg(c.begin / 60000, 2, 10, u'0')
                          .arg(c.begin / 1000 % 60, 2, 10, u'0')
                          .arg(c.begin % 1000, 3, 10, u'0')
                      + body + u'\n';
        } else if (script) {
            expected.append(
                { c.begin / 10 * 10, qMax(c.end, c.begin + 10) / 10 * 10,
                  QString(body).replace(u'{', QChar(0xff5b)).replace(u'}', QChar(0xff5d)) });
            body.replace(u'{', QChar(0xff5b))
                .replace(u'}', QChar(0xff5d))
                .replace(u"\n"_s, u"\\N"_s);
            output += (ass ? u"Dialogue: 0,"_s : u"Dialogue: Marked=0,"_s)
                      + stamp(c.begin, true, false) + u','
                      + stamp(qMax(c.end, c.begin + 10), true, false) + u",Default,,0,0,0,,"_s
                      + body + u'\n';
        } else {
            expected.append(c);
            if (srt)
                output += QString::number(n) + u'\n';
            output += stamp(c.begin, false, srt) + u" --> "_s + stamp(c.end, false, srt) + u'\n'
                      + body.toHtmlEscaped().replace(u"&quot;"_s, u"\""_s) + u"\n\n"_s;
        }
        if (output.size() > maxBytes)
            return 4;
    }
    const auto bytes = output.toUtf8();
    if (bytes.size() > maxBytes)
        return 4;
    QFile file(path);
    if (!file.open(QIODevice::NewOnly | QIODevice::WriteOnly))
        return 3;
    auto cleanup = qScopeGuard([&] { file.remove(); });
    if (file.write(bytes) != bytes.size() || !file.flush())
        return 3;
    file.close();
    Cues verified;
    if (!parse(path, verified) || verified.size() != cues.size())
        return 5;
    if (lrc)
        std::stable_sort(expected.begin(), expected.end(),
                         [](const Cue &a, const Cue &b) { return a.begin < b.begin; });
    for (qsizetype i = 0; i < verified.size(); ++i) {
        const auto &a = expected[i];
        const auto &b = verified[i];
        if (a.begin != b.begin || (!lrc && a.end != b.end) || a.text != b.text)
            return 5;
    }
    cleanup.dismiss();
    std::puts("verified");
    return 0;
}
} // namespace
int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const auto args = app.arguments();
    const bool probe = args.size() == 3 && args[1] == u"--probe";
    if (!probe && !(args.size() == 4 && args[1] == u"--convert"))
        return 2;
    Cues cues;
    if (!parse(args[2], cues))
        return 1;
    if (!probe)
        return convert(args[3], cues);
    qint64 duration = 0;
    for (const auto &c : cues)
        duration = qMax(duration, c.end);
    auto bytes =
        QJsonDocument(QJsonObject{ { u"count"_s, cues.size() }, { u"duration"_s, duration } })
            .toJson(QJsonDocument::Compact);
    std::fwrite(bytes.constData(), 1, size_t(bytes.size()), stdout);
    return 0;
}
