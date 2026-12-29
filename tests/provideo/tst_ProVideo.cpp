#include "app/OutputManager.h"
#include "engines/FileEngine.h"
#include "engines/provideo/ProVideo.h"
#include "platform/ExtensionInstaller.h"

#include <QFile>
#include <QTemporaryDir>
#include <QTest>

using namespace engineer;
using namespace Qt::StringLiterals;
using F = FileFormat;

namespace {
ConversionResult convert(const FileSource &source, F target, const QString &dir,
                         ConversionOptions options = {})
{
    const ConversionJob job{ 1, source };
    OutputManager manager({ target, dir, { job }, {}, options });
    const std::atomic_bool stop = false;
    return manager.convert(job, stop);
}
} // namespace

class ProVideoTest final : public QObject {
    Q_OBJECT
    QTemporaryDir temp;
    const QString sample = temp.filePath(u"测试 video.webm"_s);
    FileSource input;

private slots:
    void initTestCase()
    {
        QVERIFY(temp.isValid());
        const auto root = temp.filePath(u"测试 extensions"_s);
        QDir::setSearchPaths(u"engineerExtensions"_s, { root });
        QVERIFY(!toolAvailable(Tool::ProVideo));
        QVERIFY(!targetsFor(F::Mp4).contains(F::Av1Mp4));
        const auto zip = qEnvironmentVariable("ENGINEER_STUDIO_TEST_ZIP");
        if (zip.isEmpty())
            QSKIP("Set ENGINEER_STUDIO_TEST_ZIP to run Pro Video integration");
        QCOMPARE(installExtension(ExtensionKind::Studio, zip, root), InstallResult::Installed);
        QVERIFY(toolAvailable(Tool::ProVideo));
        QVERIFY(toolAvailable(Tool::VideoProbe));
        QVERIFY(toolAvailable(Tool::Subtitle));
        QCOMPARE(runTool(Tool::Transcode,
                         { u"-nostdin"_s, u"-v"_s, u"error"_s, u"-n"_s, u"-f"_s, u"lavfi"_s,
                           u"-i"_s, u"testsrc2=size=320x180:rate=12:duration=1.2"_s, u"-f"_s,
                           u"lavfi"_s, u"-i"_s, u"anullsrc=r=48000:cl=stereo:d=1.2"_s, u"-c:v"_s,
                           u"libvpx-vp9"_s, u"-c:a"_s, u"libopus"_s, sample },
                         30000)
                     .status,
                 ToolStatus::Ok);
        const auto inspected = inspectSource(sample);
        QCOMPARE(inspected.issue, ImportIssue::None);
        input = inspected.source;
        QCOMPARE(input.audioStreams, 1);
        QCOMPARE(input.videoStreams, 1);
        QVERIFY(input.subtitleStreams.isEmpty());
    }

    void roundTrips_data()
    {
        QTest::addColumn<int>("format");
        QTest::addColumn<QString>("codec");
        QTest::newRow("AV1") << int(F::Av1) << u"av1"_s;
        QTest::newRow("AV1 MP4") << int(F::Av1Mp4) << u"av1"_s;
        QTest::newRow("GIF") << int(F::AnimGif) << u"gif"_s;
        QTest::newRow("APNG") << int(F::Apng) << u"apng"_s;
        QTest::newRow("WebP") << int(F::AnimWebP) << u"webp_anim"_s;
    }

    void roundTrips()
    {
        QFETCH(int, format);
        QFETCH(QString, codec);
        const F target = F(format);
        QVERIFY(targetsFor(input.format).contains(target));
        const auto result = convert(input, target, temp.path());
        QCOMPARE(result.error, ConversionError::None);
        QCOMPARE(result.state, ConversionState::Succeeded);
        QVERIFY(result.bytes > 0);
        const auto reopened = inspectSource(result.output);
        QCOMPARE(reopened.issue, ImportIssue::None);
        const auto &src = reopened.source;
        QCOMPARE(src.codec, codec);
        QCOMPARE(src.dimensions, input.dimensions);
        QCOMPARE(categoryOf(src.format), Category::Video);
        const bool silent = isAnimation(target) || target == F::Av1;
        QCOMPARE(src.audioStreams, silent ? 0 : 1);
        if (isAnimation(target)) {
            QCOMPARE(src.format, target);
            QVERIFY(qAbs(src.durationMs - input.durationMs) < 100);
            QCOMPARE(inspectSource(src.path, Category::Image).issue, ImportIssue::OtherCategory);
            if (target == F::Apng) {
                const auto png = temp.filePath(u"animated.png"_s);
                QVERIFY(QFile::copy(src.path, png));
                QCOMPARE(importFormat(png, true), F::Apng);
                QCOMPARE(importFormat(png, false), F::Png);
            }
        }
        const F regular = F::Mkv;
        const auto back = convert(src, regular, temp.path());
        QCOMPARE(back.error, ConversionError::None);
        QCOMPARE(back.state, ConversionState::Succeeded);
        const auto normal = inspectSource(back.output);
        QCOMPARE(normal.issue, ImportIssue::None);
        QCOMPARE(normal.source.codec, u"vp9"_s);
        QCOMPARE(normal.source.audioStreams, src.audioStreams);
        QVERIFY(normal.source.durationMs > 800 && normal.source.durationMs < 1800);
    }

    void extractSelectedSubtitle()
    {
        const auto path = temp.filePath(u"two tracks.mkv"_s);
        QStringList args{ u"-nostdin"_s, u"-v"_s, u"error"_s, u"-n"_s, u"-i"_s, sample };
        for (int i = 1; i <= 2; ++i) {
            QFile track(temp.filePath(QString::number(i) + u".srt"_s));
            QVERIFY(track.open(QIODevice::WriteOnly));
            const auto data =
                u"1\n00:00:00,100 --> 00:00:00,700\n测试字幕 %1\n\n"_s.arg(i).toUtf8();
            QCOMPARE(track.write(data), data.size());
            args << u"-i"_s << track.fileName();
        }
        args << u"-map"_s << u"0"_s << u"-map"_s << u"1"_s << u"-map"_s << u"2"_s << u"-c"_s
             << u"copy"_s << path;
        QCOMPARE(runTool(Tool::ProVideo, args, 30000).status, ToolStatus::Ok);
        const auto inspected = inspectSource(path);
        QCOMPARE(inspected.issue, ImportIssue::None);
        QCOMPARE(inspected.source.subtitleStreams, QList<int>({ 2, 3 }));
        const auto invalid = temp.filePath(u"invalid.srt"_s);
        QCOMPARE(extractSubtitle(inspected.source, 0, invalid), ConversionError::UnsupportedSource);
        QVERIFY(!QFileInfo::exists(invalid));
        ConversionOptions options;
        options.subtitleTrack = 1;
        const auto result = convert(inspected.source, F::Vtt, temp.path(), options);
        QCOMPARE(result.error, ConversionError::None);
        QCOMPARE(result.state, ConversionState::Succeeded);
        QFile vtt(result.output);
        QVERIFY(vtt.open(QIODevice::ReadOnly));
        const auto content = QString::fromUtf8(vtt.readAll());
        QVERIFY(content.contains(u"WEBVTT"_s));
        QVERIFY(content.contains(u"测试字幕 2"_s));
        QVERIFY(!content.contains(u"测试字幕 1"_s));
    }

    void finitePlayback()
    {
        const auto path = temp.filePath(u"four plays.gif"_s);
        QCOMPARE(runTool(Tool::ProVideo,
                         { u"-nostdin"_s, u"-v"_s, u"error"_s, u"-n"_s, u"-i"_s, sample, u"-an"_s,
                           u"-c:v"_s, u"gif"_s, u"-loop"_s, u"3"_s, path },
                         30000)
                     .status,
                 ToolStatus::Ok);
        const auto gif = inspectSource(path);
        QCOMPARE(gif.issue, ImportIssue::None);
        QCOMPARE(gif.source.format, F::AnimGif);
        // GIF encodes repeats after the first play. PNG and WebP store total plays.
        for (const auto target : { F::Apng, F::AnimWebP }) {
            const auto result = convert(gif.source, target, temp.path());
            QCOMPARE(result.error, ConversionError::None);
            QCOMPARE(result.state, ConversionState::Succeeded);
            const auto reopened = inspectSource(result.output);
            QCOMPARE(reopened.issue, ImportIssue::None);
            QVERIFY(qAbs(reopened.source.durationMs - gif.source.durationMs) < 100);
            QFile file(result.output);
            QVERIFY(file.open(QIODevice::ReadOnly));
            const auto header = file.read(512);
            if (target == F::Apng) {
                const auto chunk = header.indexOf("acTL");
                QVERIFY(chunk > 0);
                QCOMPARE(header.mid(chunk + 8, 4), QByteArray::fromHex("00000004"));
            } else {
                const auto chunk = header.indexOf("ANIM");
                QVERIFY(chunk > 0);
                QCOMPARE(header.mid(chunk + 12, 2), QByteArray::fromHex("0400"));
            }
        }
    }

    void staticGif()
    {
        const auto name = temp.filePath(u"single.gif"_s);
        QFile gif(name);
        QVERIFY(gif.open(QIODevice::WriteOnly));
        QVERIFY(
            gif.write(QByteArray::fromBase64("R0lGODlhAQABAIAAAAAAAP///ywAAAAAAQABAAACAUwAOw=="))
            > 0);
        gif.close();
        QCOMPARE(importFormat(name, true), F::Gif);
    }

    void ordinaryVideoUsesCore()
    {
        const auto folder = temp.filePath(u"测试 extensions/studio"_s);
        QFile dll(folder + u"/avcodec-63.dll"_s);
        QVERIFY(dll.open(QIODevice::ReadWrite));
        QCOMPARE(dll.write("xx", 2), 2);
        dll.close();
        QVERIFY(toolAvailable(Tool::ProVideo));
        QVERIFY(!validStudioWorker(folder, u"ffmpeg.exe"_s));
        const auto result = convert(input, F::Mkv, temp.path());
        QCOMPARE(result.state, ConversionState::Succeeded);
        const auto encoded = inspectSource(result.output);
        QCOMPARE(encoded.issue, ImportIssue::None);
        QCOMPARE(encoded.source.videoStreams, 1);
        QCOMPARE(encoded.source.audioStreams, 1);
        QCOMPARE(encoded.source.codec, u"vp9"_s);
        QCOMPARE(convert(input, F::Av1Mp4, temp.path()).state, ConversionState::Failed);
        QCOMPARE(convert(input, F::AnimGif, temp.path()).state, ConversionState::Failed);
    }
};

QTEST_GUILESS_MAIN(ProVideoTest)
#include "tst_ProVideo.moc"
