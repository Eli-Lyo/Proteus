#include "engines/media/MediaEngine.h"

#include <QDir>
#include <QFile>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTest>

using namespace engineer;
using namespace Qt::StringLiterals;
using F = FileFormat;

namespace {

ToolResult generate(const QString &file, const QStringList &options, bool video, bool sound = true)
{
    QStringList args{ u"-nostdin"_s, u"-hide_banner"_s, u"-v"_s, u"error"_s, u"-n"_s };
    if (video)
        args << u"-f"_s << u"lavfi"_s << u"-i"_s << u"testsrc2=size=160x120:rate=15:duration=1.2"_s;
    if (sound)
        args << u"-f"_s << u"lavfi"_s << u"-i"_s
             << u"sine=frequency=440:sample_rate=44100:duration=1.2"_s;
    args += options;
    args << file;
    return runTool(Tool::Transcode, args, 30000);
}

ImportIssue read(const QString &path, FileSource &source)
{
    source = {};
    source.path = path;
    source.format = formatForPath(path);
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return ImportIssue::Unreadable;
    return inspectMedia(f, source, {});
}

} // namespace

class MediaTest final : public QObject {
    Q_OBJECT
private slots:
    void tools();
    void missingSharedLibrary();
    void restrictedCodecs()
    {
        for (const auto *suffix : { u"aac", u"heic", u"hevc", u"h265", u"3gp" })
            QCOMPARE(formatForSuffix(QString::fromUtf16(suffix)), F::Unknown);
        for (bool studio : { false, true }) {
            QVERIFY(!readableTrack(u"h264", true, studio));
            QVERIFY(!readableTrack(u"hevc", true, studio));
            QVERIFY(!readableTrack(u"aac", false, studio));
            QVERIFY(readableTrack(u"av1", true, studio));
            QVERIFY(readableTrack(u"alac", false, studio));
        }
    }
    void audio();
    void video();
    void additionalInputs_data();
    void additionalInputs();
    void badInput();
    void cancellation();
};

void MediaTest::tools()
{
    for (const auto tool : { Tool::Probe, Tool::Transcode }) {
        QVERIFY2(toolAvailable(tool), qPrintable(toolPath(tool)));
        const auto result = runTool(tool, { u"-version"_s }, 5000);
        QCOMPARE(result.status, ToolStatus::Ok);
        QVERIFY(result.output.contains("--enable-shared"));
        QVERIFY(result.output.contains("--disable-static"));
        QVERIFY(result.output.contains("--disable-network"));
    }
}

void MediaTest::missingSharedLibrary()
{
    const auto original = QDir::searchPaths(u"engineerTools"_s);
    const QDir deployed = QFileInfo(toolPath(Tool::Transcode)).dir();
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir isolated(temp.filePath(u"ffmpeg"_s));
    QVERIFY(isolated.mkpath(u"."_s));
    const auto files = deployed.entryList({ u"*.exe"_s, u"*.dll"_s }, QDir::Files);
    for (const auto &name : files)
        QVERIFY(QFile::copy(deployed.filePath(name), isolated.filePath(name)));

    const auto restore = qScopeGuard([&] { QDir::setSearchPaths(u"engineerTools"_s, original); });
    QDir::setSearchPaths(u"engineerTools"_s, { temp.path() });
    QVERIFY(toolAvailable(Tool::Probe));
    QVERIFY(toolAvailable(Tool::Transcode));
    const auto codecs = isolated.entryList({ u"avcodec-*.dll"_s }, QDir::Files);
    QCOMPARE(codecs.size(), 1);
    QVERIFY(QFile::remove(isolated.filePath(codecs.first())));
    for (const auto tool : { Tool::Probe, Tool::Transcode }) {
        QVERIFY(!toolAvailable(tool));
        QCOMPARE(runTool(tool, { u"-version"_s }, 5000).status, ToolStatus::Missing);
    }
    QVERIFY(mediaTargets(Category::Audio).isEmpty());
    QVERIFY(mediaTargets(Category::Video).isEmpty());
}

void MediaTest::audio()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto path = dir.filePath(u"\u97f3\u9891 fixture.WAV"_s);
    QCOMPARE(generate(path, {}, false).status, ToolStatus::Ok);
    FileSource source;
    QCOMPARE(read(path, source), ImportIssue::None);
    QCOMPARE(source.sampleRate, 44100);
    QCOMPARE(source.audioStreams, 1);
    QCOMPARE(source.videoStreams, 0);
    QVERIFY(source.durationMs > 1000);
    const auto targets = mediaTargets(Category::Audio);
    QCOMPARE(targets.size(), 6);
    for (const auto target : targets) {
        const auto output = dir.filePath(u"sample."_s + outputSuffix(target));
        QVERIFY2(convertMedia(source, target, output, {}) == ConversionError::None,
                 qPrintable(output));
        QVERIFY2(validateMedia(source, target, output, {}), qPrintable(output));
        FileSource decoded;
        QCOMPARE(read(output, decoded), ImportIssue::None);
        QCOMPARE(decoded.audioStreams, 1);
        if (target == F::M4a)
            QCOMPARE(decoded.codec, u"alac"_s);
        QVERIFY(decoded.durationMs >= 900 && decoded.durationMs < 1800);
    }
}

void MediaTest::video()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto path = dir.filePath(u"视频 fixture.webm"_s);
    QCOMPARE(generate(path, { u"-c:v"_s, u"libvpx-vp9"_s, u"-c:a"_s, u"libopus"_s }, true).status,
             ToolStatus::Ok);
    FileSource source;
    QCOMPARE(read(path, source), ImportIssue::None);
    QCOMPARE(source.dimensions, QSize(160, 120));
    QCOMPARE(source.audioStreams, 1);
    QCOMPARE(source.videoStreams, 1);
    const auto targets = mediaTargets(Category::Video);
    QCOMPARE(targets.size(), 5);
    QVERIFY(targets.contains(F::WebM));
    QVERIFY(targets.contains(F::Mkv));
    QVERIFY(targets.contains(F::Mp4));
    QVERIFY(targets.contains(F::Mov));
    for (const auto target : targets) {
        const auto output = dir.filePath(u"test."_s + outputSuffix(target));
        QVERIFY2(convertMedia(source, target, output, {}) == ConversionError::None,
                 qPrintable(output));
        QVERIFY2(validateMedia(source, target, output, {}), qPrintable(output));
        FileSource decoded;
        QCOMPARE(read(output, decoded), ImportIssue::None);
        QCOMPARE(decoded.videoStreams, 1);
        QCOMPARE(decoded.audioStreams, 1);
        QCOMPARE(decoded.dimensions, source.dimensions);
        QCOMPARE(decoded.codec, target == F::Mov || target == F::Avi ? u"mjpeg"_s : u"vp9"_s);
    }
    const auto silent = dir.filePath(u"silent.mkv"_s);
    QCOMPARE(generate(silent, { u"-c:v"_s, u"libvpx-vp9"_s }, true, false).status, ToolStatus::Ok);
    QCOMPARE(read(silent, source), ImportIssue::None);
    QCOMPARE(source.audioStreams, 0);
    const auto out = dir.filePath(u"silent.webm"_s);
    QList<int> measured;
    QCOMPARE(convertMedia(source, F::WebM, out, {}, [&](int percent) { measured.append(percent); }),
             ConversionError::None);
    QVERIFY(!measured.isEmpty());
    QVERIFY(measured.first() > 0 && measured.last() < 100);
    QVERIFY(std::is_sorted(measured.cbegin(), measured.cend()));
    QVERIFY(validateMedia(source, F::WebM, out, {}));
}

void MediaTest::additionalInputs_data()
{
    QTest::addColumn<QString>("name");
    QTest::addColumn<QString>("codec");
    QTest::newRow("m4v") << u"in.m4v"_s << u"libvpx-vp9"_s;
}

void MediaTest::additionalInputs()
{
    QFETCH(QString, name);
    QFETCH(QString, codec);
    QTemporaryDir dir;
    const auto path = dir.filePath(name);
    QCOMPARE(generate(path, { u"-c:v"_s, codec, u"-r"_s, u"25"_s, u"-f"_s, u"mp4"_s }, true, false).status,
             ToolStatus::Ok);
    FileSource source;
    QCOMPARE(read(path, source), ImportIssue::None);
    const auto out = dir.filePath(u"out.mkv"_s);
    QCOMPARE(convertMedia(source, F::Mkv, out, {}), ConversionError::None);
    QVERIFY(validateMedia(source, F::Mkv, out, {}));
}

void MediaTest::badInput()
{
    for (const auto *suffix : { u"wmv", u"wma", u"mpeg", u"mpg", u"mxf", u"ape", u"dts", u"ac3" })
        QCOMPARE(formatForSuffix(QString::fromUtf16(suffix)), F::Unknown);
    for (const auto *codec : { u"prores", u"dnxhd", u"mpeg4", u"wmv2", u"mpeg2video" })
        QVERIFY(!readableTrack(codec, true, true));
    for (const auto *codec : { u"ac3", u"dts", u"ape", u"wmav2" })
        QVERIFY(!readableTrack(codec, false, true));
    QTemporaryDir dir;
    QFile file(dir.filePath(u"bad.mp3"_s));
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("not really audio");
    file.close();
    FileSource source;
    QCOMPARE(read(file.fileName(), source), ImportIssue::ContentMismatch);
    // A recognized container with an unsupported first audio track must not produce silent video.
    QFile mixed(dir.filePath(u"mixed.mkv"_s));
    QCOMPARE(generate(mixed.fileName(), { u"-c:v"_s, u"libvpx-vp9"_s, u"-c:a"_s, u"libopus"_s },
                      true).status, ToolStatus::Ok);
    QCOMPARE(read(mixed.fileName(), source), ImportIssue::None);
    QVERIFY(mixed.open(QFile::ReadWrite));
    const auto tag = mixed.readAll().indexOf("A_OPUS");
    QVERIFY(tag >= 0 && mixed.seek(tag));
    QCOMPARE(mixed.write("A_EAC3", 6), 6);
    mixed.close();
    QCOMPARE(read(mixed.fileName(), source), ImportIssue::MissingDecoder);

    const auto audio = dir.filePath(u"sound.m4a"_s);
    QCOMPARE(generate(audio, { u"-c:a"_s, u"libopus"_s, u"-f"_s, u"mp4"_s }, false).status,
             ToolStatus::Ok);
    const auto fake = dir.filePath(u"fake.mp4"_s);
    QVERIFY(QFile::copy(audio, fake));
    QCOMPARE(read(fake, source), ImportIssue::ContentMismatch);
}

void MediaTest::cancellation()
{
    const QStringList args{ u"-nostdin"_s,      u"-re"_s, u"-f"_s,   u"lavfi"_s, u"-i"_s,
                            u"anullsrc=d=30"_s, u"-f"_s,  u"null"_s, u"-"_s };
    int checks = 0;
    QCOMPARE(runTool(Tool::Transcode, args, 5000, [&] { return ++checks > 2; }).status,
             ToolStatus::Canceled);
    QCOMPARE(runTool(Tool::Transcode, args, 120).status, ToolStatus::TimedOut);
}

QTEST_GUILESS_MAIN(MediaTest)
#include "tst_Media.moc"
