#include "app/OutputManager.h"
#include "engines/FileEngine.h"
#include "platform/ExtensionInstaller.h"

#include <QColorSpace>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QTemporaryDir>
#include <QTest>
#include <QtEndian>

#include <bit>
#include <cmath>
#include <limits>

using namespace engineer;
using namespace Qt::StringLiterals;
using F = FileFormat;

namespace {
bool put(const QString &path, const QByteArray &bytes)
{
    QFile file(path);
    return file.open(QIODevice::NewOnly | QIODevice::WriteOnly)
           && file.write(bytes) == bytes.size();
}

void appendFloat(QByteArray &data, float value, bool little = true)
{
    char word[4];
    const auto bits = std::bit_cast<quint32>(value);
    if (little)
        qToLittleEndian(bits, word);
    else
        qToBigEndian(bits, word);
    data.append(word, 4);
}

QByteArray rgbFixture(float gain = 1.f)
{
    QByteArray data("PF\n2 2\n-1.0\n");
    // First scanline on disk is the bottom row. Values exceed display range.
    for (float v : { -0.125f, 0.5f, 8.f, 0.f, 0.f, 0.f, 0.25f, 0.25f, 0.25f, 2.f, 2.f, 2.f })
        appendFloat(data, v * gain);
    return data;
}

ConversionResult save(const FileSource &source, F target, const QString &folder, double ev = 0,
                      int tone = 0)
{
    const ConversionJob job{ 1, source };
    ConversionBatch batch{ target, folder, { job }, { source.path } };
    batch.options.exposure = ev;
    batch.options.toneMap = tone;
    std::atomic_bool stop{ false };
    return OutputManager(batch).convert(job, stop);
}
} // namespace

class StudioHdrTest final : public QObject {
    Q_OBJECT
    QTemporaryDir temp;
    const QString input = temp.filePath(u"浮点.PFM"_s);
    FileSource source;

private slots:
    void initTestCase()
    {
        QVERIFY(temp.isValid());
        const auto root = temp.filePath(u"测试扩展"_s);
        QDir::setSearchPaths(u"engineerExtensions"_s, { root });
        QVERIFY(put(input, rgbFixture()));
        QCOMPARE(formatForPath(input), F::Pfm);
        QCOMPARE(inspectSource(input).issue, ImportIssue::MissingStudio);
        QVERIFY(!targetsFor(F::Png).contains(F::Pfm));
        const auto zip = qEnvironmentVariable("ENGINEER_STUDIO_TEST_ZIP");
        if (zip.isEmpty())
            QSKIP("Set ENGINEER_STUDIO_TEST_ZIP for HDR integration");
        QCOMPARE(installExtension(ExtensionKind::Studio, zip, root), InstallResult::Installed);
        QVERIFY(targetsFor(F::Png).contains(F::Pfm));
        const auto probe = inspectSource(input);
        QCOMPARE(probe.issue, ImportIssue::None);
        source = probe.source;
        QCOMPARE(source.format, F::Pfm);
        QCOMPARE(source.dimensions, QSize(2, 2));
        QVERIFY(source.hdrImage);
    }

    void linearRoundTrips()
    {
        for (const auto target : { F::Exr, F::Tiff32, F::BigTiff, F::Hdr }) {
            const auto converted = save(source, target, temp.path());
            QCOMPARE(converted.error, ConversionError::None);
            const auto probe = inspectSource(converted.output);
            QCOMPARE(probe.issue, ImportIssue::None);
            QVERIFY(probe.source.hdrImage);
            const auto result = save(probe.source, F::Pfm, temp.path());
            QCOMPARE(result.error, ConversionError::None);
            QFile file(result.output);
            QVERIFY(file.open(QFile::ReadOnly));
            auto expected = rgbFixture();
            if (target == F::Hdr)
                expected.replace(expected.indexOf("-1.0\n") + 5, 4,
                                 QByteArray(4, '\0')); // RGBE has no negative values.
            QCOMPARE(file.readAll(), expected);
        }
    }

    void exposure()
    {
        const auto ev = save(source, F::Pfm, temp.path(), 1.0);
        QCOMPARE(ev.state, ConversionState::Succeeded);
        QVERIFY(ev.output != source.path);
        QFile file(ev.output);
        QVERIFY(file.open(QFile::ReadOnly));
        QCOMPARE(file.readAll(), rgbFixture(2.f));
        QFile original(input);
        QVERIFY(original.open(QFile::ReadOnly));
        QCOMPARE(original.readAll(), rgbFixture());
        QCOMPARE(save(source, F::Png, temp.path(), 11).error, ConversionError::UnsupportedTarget);
        QCOMPARE(save(source, F::Png, temp.path(), 0, 4).error, ConversionError::UnsupportedTarget);
    }

    void toneMapping_data()
    {
        QTest::addColumn<double>("exposure");
        QTest::addColumn<int>("tone");
        QTest::addColumn<double>("gray");
        QTest::addColumn<double>("white");
        QTest::newRow("clip") << 0.0 << 1 << .25 << 1.0;
        QTest::newRow("clip +1 EV") << 1.0 << 1 << .5 << 1.0;
        QTest::newRow("Reinhard") << 0.0 << 2 << .2 << (2.0 / 3);
        QTest::newRow("ACES fit") << 0.0 << 3 << .37411 << .91486;
    }

    void toneMapping()
    {
        QFETCH(double, exposure);
        QFETCH(int, tone);
        QFETCH(double, gray);
        QFETCH(double, white);
        const auto result = save(source, F::Png16, temp.path(), exposure, tone);
        QCOMPARE(result.error, ConversionError::None);
        QImage image(result.output);
        QCOMPARE(image.size(), source.dimensions);
        QCOMPARE(image.depth(), 64);
        QVERIFY(image.colorSpace().isValid());
        image.convertToColorSpace(QColorSpace::SRgbLinear, QImage::Format_RGBX32FPx4);
        QVERIFY(!image.isNull());
        const auto *line = reinterpret_cast<const float *>(image.constScanLine(0));
        // Allow the encoder and profile transforms their respective rounding.
        for (int c = 0; c < 3; ++c) {
            QVERIFY(std::abs(line[c] - gray) < .002);
            QVERIFY(std::abs(line[4 + c] - white) < .002);
        }
    }

    void grayAndBigEndian()
    {
        QByteArray data("Pf\r\n# gray image\r\n1 2\r\n2.0\r\n");
        appendFloat(data, .25f, false);
        appendFloat(data, .125f, false);
        const auto path = temp.filePath(u"灰度.pfm"_s);
        QVERIFY(put(path, data));
        const auto probe = inspectSource(path);
        QCOMPARE(probe.issue, ImportIssue::None);
        const auto result = save(probe.source, F::Png16, temp.path());
        QCOMPARE(result.error, ConversionError::None);
        QImage image(result.output);
        QCOMPARE(image.size(), QSize(1, 2));
        image.convertToColorSpace(QColorSpace::SRgbLinear, QImage::Format_RGBX32FPx4);
        QVERIFY(!image.isNull());
        for (int y = 0; y < 2; ++y) {
            auto *p = reinterpret_cast<const float *>(image.constScanLine(y));
            for (int c = 0; c < 3; ++c)
                QVERIFY(std::abs(p[c] - (y + 1) * .25f) < .002);
        }
    }

    void malformed()
    {
        int counter = 0;
        auto bad = [&](const QByteArray &bytes) {
            const auto path = temp.filePath(u"bad-%1.pfm"_s.arg(++counter));
            QVERIFY(put(path, bytes));
            QVERIFY(inspectSource(path).issue != ImportIssue::None);
        };
        bad("PF\n1 1\n0.0\nxxxxxxxxxxxx");
        bad("Pf\n999999 999999\n-1.0\n");
        bad("PF\n1 1\n-1.0\nxxx");
        bad(rgbFixture() + "garbage");
        bad("unknown\n1 1\n-1.0\nxxxx");
        QByteArray nan("Pf\n1 1\n-1.0\n");
        appendFloat(nan, std::numeric_limits<float>::quiet_NaN());
        const auto path = temp.filePath(u"invalid.pfm"_s);
        QVERIFY(put(path, nan));
        const auto probe = inspectSource(path);
        QCOMPARE(probe.issue, ImportIssue::None);
        QCOMPARE(save(probe.source, F::Png, temp.path()).state, ConversionState::Failed);
    }
};

QTEST_GUILESS_MAIN(StudioHdrTest)
#include "tst_StudioHdr.moc"
