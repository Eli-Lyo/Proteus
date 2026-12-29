#include "app/OutputManager.h"
#include "engines/FileEngine.h"
#include "engines/proaudio/ProAudio.h"
#include "platform/ExtensionInstaller.h"

#include <QDataStream>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

using namespace Qt::StringLiterals;
using namespace engineer;

namespace {
using F = FileFormat;

QByteArray silentAiff()
{
    // Stereo, 44,100 frames of signed 16-bit PCM at 44.1 kHz.
    return QByteArray::fromHex("464f524d0002b13e41494646434f4d4d0000001200020000ac440010"
                               "400eac4400000000000053534e440002b1180000000000000000")
           + QByteArray(44100 * 4, 0);
}

bool createFile(const QString &path, const QByteArray &bytes)
{
    QFile file(path);
    return file.open(QFile::WriteOnly | QFile::NewOnly) && file.write(bytes) == bytes.size();
}

ConversionResult convert(const FileSource &source, F target, const QString &folder, int bits = 0,
                         int rate = 0, bool canceled = false)
{
    ConversionBatch batch{ target, folder, { { 1, source } }, {} };
    batch.options.audioBits = bits;
    batch.options.audioRate = rate;
    std::atomic_bool stop{ canceled };
    return OutputManager(batch).convert(batch.jobs.first(), stop);
}
} // namespace

class ProAudioTest final : public QObject {
    Q_OBJECT
    QTemporaryDir temp;
    const QString zip = qEnvironmentVariable("ENGINEER_STUDIO_TEST_ZIP");
    const QString root = temp.filePath(u"扩展"_s);
    const QString input = temp.filePath(u"静音.aiff"_s);
    FileSource aiff;
private slots:
    void initTestCase()
    {
        QVERIFY(temp.isValid());
        QDir::setSearchPaths(u"engineerExtensions"_s, { root });
        QVERIFY(createFile(input, silentAiff()));
        QCOMPARE(inspectSource(input).issue, ImportIssue::MissingStudio);
        QVERIFY(targetsFor(F::Aiff).isEmpty());
        QVERIFY(!targetsFor(F::Wav).contains(F::Aiff));
        QCOMPARE(formatForSuffix(u"aif"_s), F::Aiff);
        QCOMPARE(formatForSuffix(u"aifc"_s), F::Aiff);
        QCOMPARE(formatForSuffix(u"wv"_s), F::WavPack);
        QCOMPARE(formatForSuffix(u"ape"_s), F::Unknown);
        QCOMPARE(outputSuffix(F::Alac), u"m4a"_s);
        if (zip.isEmpty())
            return;
        QCOMPARE(installExtension(ExtensionKind::Studio, zip, root), InstallResult::Installed);
        QVERIFY(toolAvailable(Tool::ProAudio));
        QVERIFY(toolAvailable(Tool::ProAudioProbe));
        const auto probe = inspectSource(input);
        QCOMPARE(probe.issue, ImportIssue::None);
        aiff = probe.source;
        QCOMPARE(aiff.format, F::Aiff);
        QCOMPARE(aiff.codec, u"pcm_s16be"_s);
        QCOMPARE(aiff.sampleRate, 44100);
        QCOMPARE(aiff.channels, 2);
        QCOMPARE(aiff.audioBits, 16);
        QCOMPARE(aiff.durationMs, 1000);
    }

    void formats()
    {
        if (zip.isEmpty())
            QSKIP("Set ENGINEER_STUDIO_TEST_ZIP for integration");
        const auto targets = commonTargets({ F::Wav, F::Aiff, F::WavPack });
        QCOMPARE(targets.size(), 8);
        for (auto target : targets) {
            if (target == F::Aiff) {
                QCOMPARE(convert(aiff, target, temp.path()).state, ConversionState::AlreadyInFolder);
                continue;
            }
            const auto result = convert(aiff, target, temp.path());
            QVERIFY2(result.state == ConversionState::Succeeded, qPrintable(formatName(target)));
            const auto read = inspectSource(result.output);
            QCOMPARE(read.issue, ImportIssue::None);
            QCOMPARE(read.source.format, target == F::Alac ? F::M4a : target);
            QCOMPARE(read.source.channels, 2);
            if (target == F::Alac) {
                QCOMPARE(read.source.codec, u"alac"_s);
                const auto alias = temp.filePath(u"alias.alac"_s);
                QVERIFY(QFile::copy(result.output, alias));
                QCOMPARE(inspectSource(alias).issue, ImportIssue::None);
            }
            if (target != F::Wav) {
                const auto restored = convert(read.source, F::Wav, temp.path());
                QCOMPARE(restored.state, ConversionState::Succeeded);
                QVERIFY(restored.bytes > 4096);
            }
        }
    }

    void lossless()
    {
        if (zip.isEmpty())
            QSKIP("Set ENGINEER_STUDIO_TEST_ZIP for integration");
        const auto inputWav = convert(aiff, F::Wav, temp.path());
        const auto src = inspectSource(inputWav.output).source;
        QCOMPARE(convert(src, F::Wav, temp.path()).state, ConversionState::AlreadyInFolder);
        for (auto target : { F::Wav, F::Aiff, F::Alac, F::Flac, F::WavPack }) {
            for (int depth : { 16, 24, 32 }) {
                const auto result = convert(src, target, temp.path(), depth, 96000);
                if ((target == F::Alac || target == F::Flac) && depth == 32) {
                    QCOMPARE(result.error, ConversionError::UnsupportedTarget);
                    continue;
                }
                QVERIFY2(result.state == ConversionState::Succeeded,
                         qPrintable(formatName(target)));
                QVERIFY(result.output != inputWav.output);
                const auto restored = inspectSource(result.output);
                QCOMPARE(restored.issue, ImportIssue::None);
                QCOMPARE(restored.source.audioBits, depth);
                QCOMPARE(restored.source.sampleRate, 96000);
                QCOMPARE(restored.source.channels, 2);
                if (target == F::Aiff) {
                    const auto automatic = convert(restored.source, F::Wav, temp.path());
                    const auto check = inspectSource(automatic.output);
                    QCOMPARE(check.source.audioBits, depth);
                    QCOMPARE(check.source.sampleRate, 96000);
                }
            }
        }
        QCOMPARE(inspectSource(inputWav.output).source.sampleRate, 44100);
    }

    void preservesLowBits()
    {
        if (zip.isEmpty())
            QSKIP("Set ENGINEER_STUDIO_TEST_ZIP for integration");
        // Synthetic interleaved 24-bit samples. The low byte varies between
        // samples and between channels to detect truncation or channel swaps.
        QByteArray samples;
        for (quint32 i = 0; i < 9600; ++i) {
            const quint32 value = (i * 1439) & 0xffffff;
            samples.append(char(value)).append(char(value >> 8)).append(char(value >> 16));
        }
        QByteArray wav;
        QDataStream stream(&wav, QIODevice::WriteOnly);
        stream.setByteOrder(QDataStream::LittleEndian);
        stream.writeRawData("RIFF", 4);
        stream << quint32(36 + samples.size());
        stream.writeRawData("WAVEfmt ", 8);
        stream << quint32(16) << quint16(1) << quint16(2) << quint32(96000) << quint32(576000)
               << quint16(6) << quint16(24);
        stream.writeRawData("data", 4);
        stream << quint32(samples.size());
        const auto path = temp.filePath(u"24-bit.wav"_s);
        QVERIFY(createFile(path, wav + samples));
        const auto src = inspectSource(path);
        QCOMPARE(src.issue, ImportIssue::None);
        for (auto target : { F::Aiff, F::Alac, F::Flac, F::WavPack }) {
            const auto encoded = convert(src.source, target, temp.path());
            QCOMPARE(encoded.state, ConversionState::Succeeded);
            const auto intermediate = inspectSource(encoded.output);
            QCOMPARE(intermediate.issue, ImportIssue::None);
            QCOMPARE(intermediate.source.audioBits, 24);
            const auto restored = convert(intermediate.source, F::Wav, temp.path());
            QCOMPARE(restored.state, ConversionState::Succeeded);
            QFile file(restored.output);
            QVERIFY(file.open(QIODevice::ReadOnly));
            const auto result = file.readAll();
            const auto data = result.indexOf("data");
            QVERIFY(data > 0);
            QCOMPARE(result.mid(data + 8, samples.size()), samples);
        }
    }

    void rejected()
    {
        if (zip.isEmpty())
            QSKIP("Set ENGINEER_STUDIO_TEST_ZIP for integration");
        const auto invalid = temp.filePath(u"bad.wv"_s);
        QVERIFY(createFile(invalid, silentAiff()));
        QCOMPARE(inspectSource(invalid).issue, ImportIssue::ContentMismatch);
        QCOMPARE(convert(aiff, F::Unknown, temp.path()).state, ConversionState::Failed);
        QCOMPARE(convert(aiff, F::Flac, temp.path(), 7).state, ConversionState::Failed);
        QCOMPARE(convert(aiff, F::Flac, temp.path(), 0, 9999999).state, ConversionState::Failed);
        QCOMPARE(convert(aiff, F::Flac, temp.path(), 0, 0, true).state, ConversionState::Canceled);
        const auto fake = temp.filePath(u"not-alac.alac"_s);
        QVERIFY(QFile::copy(input, fake));
        QCOMPARE(inspectSource(fake).issue, ImportIssue::ContentMismatch);
    }

    void ordinaryAudioUsesCore()
    {
        if (zip.isEmpty())
            QSKIP("Set ENGINEER_STUDIO_TEST_ZIP for integration");
        const auto wav = convert(aiff, F::Wav, temp.path());
        QCOMPARE(wav.state, ConversionState::Succeeded);
        // Corrupt only this test's private Studio deployment without changing file sizes.
        // A common task must still work, while every Studio launch must reject it.
        QFile dll(root + u"/studio/avcodec-63.dll"_s);
        QVERIFY(dll.open(QIODevice::ReadWrite));
        QCOMPARE(dll.write("xx", 2), 2);
        dll.close();
        QVERIFY(toolAvailable(Tool::ProAudio));
        QVERIFY(!validStudioWorker(root + u"/studio"_s, u"ffprobe.exe"_s));
        const auto inspected = inspectSource(wav.output);
        QCOMPARE(inspected.issue, ImportIssue::None);
        QCOMPARE(inspected.source.audioBits, 16);
        const auto mp3 = convert(inspected.source, F::Mp3, temp.path());
        QCOMPARE(mp3.state, ConversionState::Succeeded);
        QCOMPARE(inspectSource(mp3.output).source.codec, u"mp3"_s);
        QCOMPARE(inspectSource(input).issue, ImportIssue::MissingStudio);
        QCOMPARE(convert(inspected.source, F::Aiff, temp.path()).state, ConversionState::Failed);
        QCOMPARE(convert(inspected.source, F::Wav, temp.path(), 24).state, ConversionState::Failed);
    }
};

QTEST_GUILESS_MAIN(ProAudioTest)
#include "tst_ProAudio.moc"
