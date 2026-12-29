#include "../../tools/StudioRead.h"
#include "app/OutputManager.h"
#include "engines/FileEngine.h"
#include "platform/ExtensionInstaller.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

using namespace engineer;
using namespace Qt::StringLiterals;
using F = FileFormat;

namespace {
// Simulate file-size changes during the read without filesystem races.
class ReportedFile final : public QFile {
public:
    using QFile::QFile;
    qint64 declared = 0;
    qint64 requested = 0;

    qint64 size() const override
    {
        return declared;
    }

protected:
    qint64 readData(char *data, qint64 maxSize) override
    {
        requested = qMax(requested, maxSize);
        return QFile::readData(data, maxSize);
    }
};

ConversionResult save(const FileSource &source, F target, const QString &destination)
{
    ConversionBatch batch{ target, destination, { { 1, source } }, { source.path } };
    std::atomic_bool stop = false;
    return OutputManager(batch).convert(batch.jobs.first(), stop);
}
} // namespace

class SubtitleTest final : public QObject {
    Q_OBJECT
    QTemporaryDir temp;
    const QString zip = qEnvironmentVariable("ENGINEER_STUDIO_TEST_ZIP");
    const QString root = temp.filePath(u"扩展"_s);
    const QString input = temp.filePath(u"测试.SRT"_s);
    const QByteArray sample =
        u"1\r\n00:00:01,120 --> 00:00:02,540\r\n<i>你好</i>, A &amp; B\r\n2nd line\r\n\r\n2\r\n00:00:04,200 --> 00:00:07,200\r\nGoodbye\r\n"_s
            .toUtf8();

    static bool write(const QString &path, const QByteArray &bytes)
    {
        QFile f(path);
        return f.open(QFile::WriteOnly | QFile::NewOnly) && f.write(bytes) == bytes.size();
    }

private slots:
    void initTestCase()
    {
        QVERIFY(temp.isValid());
        QDir::setSearchPaths(u"engineerExtensions"_s, { root });
        QVERIFY(write(input, sample));
        QCOMPARE(inspectSource(input).issue, ImportIssue::MissingStudio);
        QVERIFY(targetsFor(F::Srt).isEmpty());
        if (zip.isEmpty())
            QSKIP("Set ENGINEER_STUDIO_TEST_ZIP for integration");
        QCOMPARE(installExtension(ExtensionKind::Studio, zip, root), InstallResult::Installed);
        QVERIFY(toolAvailable(Tool::Subtitle));
        QCOMPARE(categoryOf(F::Srt), Category::Subtitle);
        QCOMPARE(targetsFor(F::Srt).size(), 5);
    }
    void boundedWorkerInput()
    {
        using studio::ReadStatus;
        ReportedFile file(input);
        QVERIFY(file.open(QIODevice::ReadOnly | QIODevice::Unbuffered));
        QByteArray bytes;
        file.declared = sample.size();
        QCOMPARE(studio::readFile(file, sample.size() - 1, bytes), ReadStatus::TooLarge);
        QCOMPARE(file.requested, 0);
        QCOMPARE(studio::readFile(file, 16 * 1024 * 1024, bytes), ReadStatus::Ok);
        QCOMPARE(bytes, sample);
        QVERIFY(file.requested > 0 && file.requested < 64 * 1024);
        QVERIFY(file.seek(0));
        QCOMPARE(studio::readFile(file, sample.size(), bytes), ReadStatus::Ok);
        for (const auto delta : { -1, 1 }) {
            QVERIFY(file.seek(0));
            file.declared = sample.size() + delta;
            QCOMPARE(studio::readFile(file, 16 * 1024 * 1024, bytes), ReadStatus::Failed);
        }
    }
    void roundTrip()
    {
        QTemporaryDir intermediate, finalDir;
        QVERIFY(intermediate.isValid() && finalDir.isValid());
        const auto first = inspectSource(input);
        QCOMPARE(first.issue, ImportIssue::None);
        QCOMPARE(first.source.cueCount, 2);
        QCOMPARE(first.source.durationMs, 7200);
        for (F middle : targetsFor(F::Srt)) {
            const auto result = save(first.source, middle, intermediate.path());
            QCOMPARE(result.state,
                     middle == F::Srt ? ConversionState::Copied : ConversionState::Succeeded);
            const auto read = inspectSource(result.output);
            QCOMPARE(read.issue, ImportIssue::None);
            QCOMPARE(read.source.format, middle);
            QCOMPARE(read.source.cueCount, 2);
            QCOMPARE(read.source.durationMs, 7200);
            for (F target : targetsFor(middle)) {
                const auto converted = save(read.source, target, finalDir.path());
                QCOMPARE(converted.state,
                         middle == target ? ConversionState::Copied : ConversionState::Succeeded);
                const auto back = inspectSource(converted.output);
                QCOMPARE(back.issue, ImportIssue::None);
                QCOMPARE(back.source.format, target);
                QCOMPARE(back.source.cueCount, 2);
                QCOMPARE(back.source.durationMs, 7200);
                QFile file(converted.output);
                QVERIFY(file.open(QFile::ReadOnly));
                const auto bytes = file.readAll();
                QVERIFY(bytes.contains(u"你好"_s.toUtf8()));
                if (target == F::Srt && middle == F::Srt)
                    QCOMPARE(bytes, sample);
            }
        }
    }
    void validation()
    {
        const auto vtt = temp.filePath(u"note.vtt"_s);
        QString text =
            u"\ufeffWEBVTT\n\nNOTE About this clip\n\nTitle\n00:01.010 --> 00:03.444 align:start\nHello\n"_s;
        QVERIFY(
            write(vtt, QByteArray(reinterpret_cast<const char *>(text.utf16()), text.size() * 2)));
        const auto source = inspectSource(vtt);
        QCOMPARE(source.issue, ImportIssue::None);
        QCOMPARE(source.source.durationMs, 3444);
        const auto lrc = temp.filePath(u"test.lrc"_s);
        QVERIFY(write(lrc, "[offset:+200]\n[00:01.50][00:02.50]A short caption\n"));
        const auto times = inspectSource(lrc);
        QCOMPARE(times.issue, ImportIssue::None);
        QCOMPARE(times.source.cueCount, 2);
        QCOMPARE(times.source.durationMs, 5300);
        for (auto ext : { u"srt"_s, u"vtt"_s, u"ssa"_s, u"ass"_s, u"lrc"_s }) {
            const auto bad = temp.filePath(u"bad."_s + ext);
            QVERIFY(write(bad, "00:00:03,000 --> 00:00:01,000\nbroken\n"));
            QCOMPARE(inspectSource(bad).issue, ImportIssue::UnsupportedSubtitle);
        }
        QCOMPARE(save(source.source, F::Mp4, temp.path()).error,
                 ConversionError::UnsupportedTarget);
    }
};
QTEST_GUILESS_MAIN(SubtitleTest)
#include "tst_Subtitle.moc"
