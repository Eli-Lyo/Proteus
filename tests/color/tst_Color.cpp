#include "app/OutputManager.h"
#include "engines/FileEngine.h"
#include "engines/color/Color.h"
#include "platform/ExtensionInstaller.h"

#include <QColorSpace>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QTemporaryDir>
#include <QTest>

using namespace engineer;
using namespace Qt::StringLiterals;
using F = FileFormat;

namespace {
const QByteArray swapCube =
    "TITLE \"Swap red and blue\"\r\nLUT_3D_SIZE 2\r\n# Red changes first.\r\n"
    "0 0 0\n0 0 1\n0 1 0\n0 1 1\n1 0 0\n1 0 1\n1 1 0\n1 1 1\n";
const QByteArray ramp = "Version 1\nFrom -1 2\nLength 3\nComponents 1\n{\n1\n0.5\n0\n}\n";
bool write(const QString &path, const QByteArray &bytes)
{
    QFile file(path);
    return file.open(QFile::WriteOnly | QFile::NewOnly) && file.write(bytes) == bytes.size();
}
QByteArray contents(const QString &path)
{
    QFile file(path);
    return file.open(QFile::ReadOnly) ? file.readAll() : QByteArray{};
}
ConversionResult convert(const FileSource &source, F target, const QString &directory,
                         const QString &lut = {})
{
    ConversionBatch batch{ target, directory, { { 1, source } }, { source.path } };
    batch.options.lutPath = lut;
    std::atomic_bool stop = false;
    return OutputManager(batch).convert(batch.jobs.first(), stop);
}
} // namespace

class ColorTest final : public QObject {
    Q_OBJECT
    QTemporaryDir temp;
    const QString root = temp.filePath(u"扩展"_s);
    const QString cube = temp.filePath(u"交换红蓝.cube"_s);
    const QString spi = temp.filePath(u"反向.spi1d"_s);
    const QString zip = qEnvironmentVariable("ENGINEER_STUDIO_TEST_ZIP");
private slots:
    void initTestCase()
    {
        QVERIFY(temp.isValid());
        QDir::setSearchPaths(u"engineerExtensions"_s, { root });
        QVERIFY(write(cube, swapCube));
        QVERIFY(write(spi, ramp));
        QCOMPARE(inspectSource(cube).issue, ImportIssue::MissingStudio);
        QVERIFY(targetsFor(F::Cube).isEmpty());
        if (zip.isEmpty())
            QSKIP("Set ENGINEER_STUDIO_TEST_ZIP for integration");
        QCOMPARE(installExtension(ExtensionKind::Studio, zip, root), InstallResult::Installed);
        QVERIFY(toolAvailable(Tool::Color));
    }

    void tables()
    {
        const auto entry = inspectSource(cube);
        QCOMPARE(entry.issue, ImportIssue::None);
        const auto &source = entry.source;
        QCOMPARE(source.lutDimensions, 3);
        QCOMPARE(source.lutSize, 2);
        QVERIFY(source.lutUnitDomain && source.lutNormalized);
        QVERIFY(!colorTargets(source).contains(F::Spi1d));
        for (F target : { F::Lut3dl, F::Spi3d }) {
            QVERIFY(colorTargets(source).contains(target));
            const auto out = convert(source, target, temp.path());
            QCOMPARE(out.state, ConversionState::Succeeded);
            const auto bytes = contents(out.output);
            // Both formats traverse blue first. Test actual values in addition to round trips.
            if (target == F::Spi3d)
                QVERIFY(bytes.contains("0 0 1 1 0 0\n"));
            else
                QVERIFY(bytes.contains("0 0 0\n4095 0 0\n"));
            const auto imported = inspectSource(out.output);
            QCOMPARE(imported.issue, ImportIssue::None);
            QCOMPARE(imported.source.lutDimensions, 3);
            const auto result = convert(imported.source, F::Cube, temp.path());
            QCOMPARE(result.state, ConversionState::Succeeded);
            QVERIFY(contents(result.output).endsWith(swapCube.mid(swapCube.indexOf("0 0 0\n"))));
        }
        const auto hald = convert(source, F::HaldPng, temp.path());
        QCOMPARE(hald.state, ConversionState::Succeeded);
        const QImage image(hald.output);
        QCOMPARE(image.size(), QSize(8, 8));
        QCOMPARE(image.depth(), 64);
        QCOMPARE(image.pixelColor(3, 0), QColor(Qt::blue));
        QCOMPARE(image.pixelColor(0, 6), QColor(Qt::red));
        QCOMPARE(image.pixelColor(1, 0).blue(), 85);
    }

    void ramps()
    {
        const auto entry = inspectSource(spi);
        QCOMPARE(entry.issue, ImportIssue::None);
        QCOMPARE(entry.source.lutDimensions, 1);
        QCOMPARE(entry.source.lutSize, 3);
        QVERIFY(!entry.source.lutUnitDomain);
        QVERIFY(!colorTargets(entry.source).contains(F::Spi3d));
        const auto out = convert(entry.source, F::Cube, temp.path());
        QCOMPARE(out.state, ConversionState::Succeeded);
        QVERIFY(contents(out.output).contains("DOMAIN_MIN -1 -1 -1\nDOMAIN_MAX 2 2 2"));
        const auto imported = inspectSource(out.output);
        QCOMPARE(imported.issue, ImportIssue::None);
        QCOMPARE(imported.source.lutDimensions, 1);
        const auto back = convert(imported.source, F::Spi1d, temp.path());
        QCOMPARE(back.state, ConversionState::Succeeded);
        QVERIFY(contents(back.output).contains("0.5 0.5 0.5\n"));
    }

    void applyToImage()
    {
        const auto path = temp.filePath(u"色块.png"_s);
        QImage input(2, 1, QImage::Format_RGBA64);
        input.setColorSpace(QColorSpace::SRgb);
        input.setPixelColor(0, 0, QColor::fromRgba64(1001, 25000, 52004, 32003));
        input.setPixelColor(1, 0, Qt::red);
        QVERIFY(input.save(path));
        const auto original = contents(path);
        const auto source = inspectSource(path);
        QCOMPARE(source.issue, ImportIssue::None);
        for (F target : { F::Png, F::Png16, F::Tiff16 }) {
            const auto out = convert(source.source, target, temp.path(), cube);
            QCOMPARE(out.state, ConversionState::Succeeded);
            QVERIFY(out.output != path);
            const QImage check(out.output);
            QCOMPARE(check.size(), input.size());
            QCOMPARE(check.pixelColor(1, 0), QColor(Qt::blue));
            if (target != F::Png) {
                QCOMPARE(check.depth(), 64);
                QCOMPARE(check.pixelColor(0, 0), QColor::fromRgba64(52004, 25000, 1001, 32003));
                QCOMPARE(check.colorSpace(), QColorSpace(QColorSpace::SRgb));
            }
        }
        const auto missing = convert(source.source, F::Png, temp.path(), path);
        QCOMPARE(missing.error, ConversionError::UnsupportedSource);
        QCOMPARE(contents(path), original);
    }

    void invalidAndOutOfRange()
    {
        const QStringList names = { u"missing.cube"_s,  u"nan.cube"_s,  u"duplicate.spi3d"_s,
                                    u"oversize.cube"_s, u"bad.spi1d"_s, u"shaper.3dl"_s };
        const QList<QByteArray> bad = { "LUT_3D_SIZE 3\n0 0 0",
                                        "LUT_1D_SIZE 2\nnan 0 0\n1 1 1\n",
                                        "SPILUT 1.0\n3 3\n2 2 2\n0 0 0 0 0 0\n0 0 0 1 1 1\n",
                                        "LUT_3D_SIZE 999999\n",
                                        "Version 1\nLength 2\nComponents 1\n{\n1\n0\n",
                                        "0 10 60 1023\n0 0 0\n" };
        for (qsizetype i = 0; i < names.size(); ++i) {
            const auto path = temp.filePath(names[i]);
            QVERIFY(write(path, bad[i]));
            const auto issue = inspectSource(path).issue;
            QVERIFY(issue == ImportIssue::Corrupt || issue == ImportIssue::UnsupportedColor);
        }
        const auto wide = temp.filePath(u"wide.cube"_s);
        QVERIFY(write(wide, QByteArray(swapCube).replace("1 1 1\n", "1.2 1 1\n")));
        const auto result = inspectSource(wide);
        QCOMPARE(result.issue, ImportIssue::None);
        const auto allowed = colorTargets(result.source);
        QVERIFY(!allowed.contains(F::Lut3dl));
        QVERIFY(!allowed.contains(F::HaldPng));
        QVERIFY(allowed.contains(F::Spi3d));
    }
};

QTEST_GUILESS_MAIN(ColorTest)
#include "tst_Color.moc"
