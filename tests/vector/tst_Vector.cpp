#include "app/OutputManager.h"
#include "engines/FileEngine.h"
#include "platform/ExtensionInstaller.h"

#include <QFile>
#include <QImage>
#include <QTemporaryDir>
#include <QTest>

using namespace engineer;
using namespace Qt::StringLiterals;
using F = FileFormat;

namespace {

bool write(const QString &path, const QByteArray &bytes)
{
    QFile f(path);
    return f.open(QIODevice::WriteOnly | QIODevice::NewOnly) && f.write(bytes) == bytes.size();
}

QByteArray contents(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray{};
}

ConversionResult convert(const FileSource &source, F target, const QString &dest, int dpi = 96)
{
    const ConversionJob job{ 1, source };
    ConversionBatch batch{ target, dest, { job }, {} };
    batch.options.dpi = dpi;
    std::atomic_bool stop = false;
    return OutputManager(batch).convert(job, stop);
}

// Native windows GDI rectangle in a 1 by 0.5 inch frame.
const auto emf = QByteArray::fromHex(
    "010000006c00000000000000000000005f0000002f0000000000000000000000ec090000f604000020454d46000001"
    "00"
    "bc0000000500000002000000000000000000000000000000000f000070080000550200005001000000000000000000"
    "00"
    "00000000081c09008020050027000000180000000100000000000000ff00000000000000250000000c000000010000"
    "00"
    "2b0000001800000000000000000000005f0000002f0000000e00000014000000000000001000000014000000");
// Placeable Windows metafile, same rectangle.
const auto wmf = QByteArray::fromHex("d7cdc69a00000000000060003000600000000000215701000900000328000"
                                     "0000100070000000000050000000b020000"
                                     "0000050000000c023000600007000000fc020000ff0000000000040000002"
                                     "d010000070000001b043000600000000000"
                                     "030000000000");
const auto svg = QByteArray(
    R"svg(<svg xmlns="http://www.w3.org/2000/svg" width="1in" height="0.5in" viewBox="0 0 96 48">)svg"
    R"svg(<defs><linearGradient id="g"><stop stop-color="red" offset="0"/>)svg"
    R"svg(<stop stop-color="#ff0000" offset="1"/></linearGradient></defs>)svg"
    R"svg(<rect width="96" height="48" fill="url(#g)"/></svg>)svg");
const auto eps = QByteArray("%!PS-Adobe-3.0 EPSF-3.0\n%%BoundingBox: 0 0 72 36\n"
                            "1 0 0 setrgbcolor 0 0 72 36 rectfill showpage\n%%EOF\n");
} // namespace

class VectorTest final : public QObject {
    Q_OBJECT
    QTemporaryDir temp;
    const QString root = temp.filePath(u"插件"_s);
    const QString zip = qEnvironmentVariable("ENGINEER_STUDIO_TEST_ZIP");
private slots:
    void initTestCase()
    {
        QVERIFY(temp.isValid());
        QDir::setSearchPaths(u"engineerExtensions"_s, { root });
        const auto path = temp.filePath(u"missing.svg"_s);
        QVERIFY(write(path, svg));
        QVERIFY(!toolAvailable(Tool::Vector));
        QCOMPARE(inspectSource(path).issue, ImportIssue::MissingStudio);
        QVERIFY(targetsFor(F::Svg).isEmpty());
        if (zip.isEmpty())
            return;
        QCOMPARE(installExtension(ExtensionKind::Studio, zip, root), InstallResult::Installed);
        QVERIFY(toolAvailable(Tool::Vector));
        QCOMPARE(installExtension(ExtensionKind::Studio, zip, root),
                 InstallResult::AlreadyInstalled);
        QVERIFY(commonTargets({ F::Svg, F::Emf, F::Eps, F::Wmf }).contains(F::Pdf));
        QVERIFY(commonTargets({ F::Svg, F::Png }).isEmpty());
    }

    void forms_data()
    {
        QTest::addColumn<QString>("suffix");
        QTest::addColumn<QByteArray>("source");
        QTest::newRow("svg") << u"svg"_s << svg;
        QTest::newRow("eps") << u"eps"_s << eps;
        QTest::newRow("wmf") << u"wmf"_s << wmf;
        QTest::newRow("emf") << u"emf"_s << emf;
    }
    void forms()
    {
        if (zip.isEmpty())
            QSKIP("Set ENGINEER_STUDIO_TEST_ZIP for integration");
        QFETCH(QString, suffix);
        QFETCH(QByteArray, source);
        const auto path = temp.filePath(u"矢量."_s + suffix);
        QVERIFY(write(path, source));
        const auto info = inspectSource(path);
        QCOMPARE(info.issue, ImportIssue::None);
        QCOMPARE(info.source.dimensions, QSize(96, 48));
        QCOMPARE(categoryOf(info.source.format), Category::Vector);
        QTemporaryDir out;
        QVERIFY(out.isValid());
        for (const auto target :
             { F::Jpeg, F::Png, F::Bmp, F::Tiff, F::WebP, F::Ico, F::Pdf, F::Svg }) {
            const auto result = convert(info.source, target, out.path(), 192);
            QCOMPARE(result.error, ConversionError::None);
            if (target == F::Pdf) {
                const auto check = inspectSource(result.output);
                QCOMPARE(check.issue, ImportIssue::None);
                QCOMPARE(check.source.pages, 1);
                QVERIFY(!contents(result.output).contains("/Subtype /Image"));
            } else if (target == F::Svg) {
                QVERIFY(!contents(result.output).contains("<image "));
                QCOMPARE(inspectSource(result.output).source.dimensions, info.source.dimensions);
            } else if (target == F::Ico) {
                QCOMPARE(inspectSource(result.output).source.iconCount, 4);
            } else {
                const QImage img(result.output);
                QCOMPARE(img.size(), QSize(192, 96));
                const auto center = img.pixelColor(96, 48);
                QVERIFY(center.red() > 180 && center.green() < 50 && center.blue() < 50);
            }
        }
        const auto copy = convert(info.source, info.source.format, out.path());
        QCOMPARE(copy.state, ConversionState::Copied);
        QCOMPARE(contents(copy.output), source);
        QCOMPARE(convert(info.source, info.source.format, temp.path()).state,
                 ConversionState::AlreadyInFolder);
        QCOMPARE(convert(info.source, F::Mp4, out.path()).error,
                 ConversionError::UnsupportedTarget);
        QCOMPARE(contents(path), source);
    }

    void invalid()
    {
        if (zip.isEmpty())
            QSKIP("Set ENGINEER_STUDIO_TEST_ZIP for integration");
        const QList<QPair<QString, QByteArray>> files = {
            { u"bad.emf"_s, wmf },
            { u"short.wmf"_s, wmf.chopped(5) },
            { u"foreign.svg"_s, "<svg><image href='https://example.invalid/asset'/></svg>" },
            { u"local.svg"_s, "<svg><use href='file:///other.svg#logo'/></svg>" },
            { u"script.svg"_s, "<svg><rect onload='alert(1)'/></svg>" },
            { u"doctype.svg"_s, "<!DOCTYPE svg><svg><path/></svg>" },
            { u"bad.eps"_s, eps + " (file) run" },
            { u"short.emf"_s, emf.chopped(4) },
            { u"wrong.svg"_s, eps },
            { u"wrong.wmf"_s, svg },
            { u"big.svg"_s, "<svg width='10000' height='10000'><path/></svg>" }
        };
        for (const auto &[name, data] : files) {
            const auto path = temp.filePath(name);
            QVERIFY(write(path, data));
            QVERIFY2(inspectSource(path).issue != ImportIssue::None, qPrintable(name));
        }
    }
};

QTEST_GUILESS_MAIN(VectorTest)
#include "tst_Vector.moc"
