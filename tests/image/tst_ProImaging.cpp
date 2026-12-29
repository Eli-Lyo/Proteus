#include "ProLayerFixtures.h"
#include "TestImages.h"
#include "app/OutputManager.h"
#include "engines/FileEngine.h"
#include "engines/image/ImageReader.h"
#include "platform/ExtensionInstaller.h"

#include <QImageReader>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTest>

using namespace engineer;
using namespace Qt::StringLiterals;
using F = FileFormat;

namespace {
const auto dng = QStringLiteral(LOCAL_TEST_DATA "/pro-bayer-orientation6.dng");

bool put(const QString &path, const QByteArray &data)
{
    QFile file(path);
    return !data.isEmpty() && file.open(QIODevice::WriteOnly | QIODevice::NewOnly)
           && file.write(data) == data.size();
}

ConversionResult convert(const FileSource &source, FileFormat format, const QString &directory)
{
    const ConversionJob job{ 1, source };
    OutputManager manager({ format, directory, { job }, {} });
    std::atomic_bool stopped = false;
    return manager.convert(job, stopped);
}
} // namespace

class ProImagingTest final : public QObject {
    Q_OBJECT
    QTemporaryDir temp;
    const QString zip = qEnvironmentVariable("ENGINEER_STUDIO_TEST_ZIP");
    const QString root = temp.filePath(u"测试 extensions"_s);
    const QString folder = root + u"/studio"_s;

private slots:
    void initTestCase()
    {
        QVERIFY(temp.isValid());
        QImageReader::setAllocationLimit(512);
        QDir::setSearchPaths(u"engineerExtensions"_s, { root });
        QVERIFY(!toolAvailable(Tool::ProImaging));
        QCOMPARE(inspectSource(dng).issue, ImportIssue::MissingStudio);
        QVERIFY(!targetsFor(F::Png).contains(F::Png16));
        QVERIFY(!targetsFor(F::Dng).contains(F::Dng));
        QVERIFY(!targetsFor(F::Cr2).contains(F::Dng));
        if (zip.isEmpty())
            return;
        QCOMPARE(installExtension(ExtensionKind::Office, zip, root), InstallResult::InvalidPackage);
        bool stop = false;
        QCOMPARE(installExtension(
                     ExtensionKind::Studio, zip, root, [&] { return stop; },
                     [&](int percent) { stop = percent > 0; }),
                 InstallResult::Canceled);
        QVERIFY(!QFileInfo::exists(folder));
        QVERIFY(QDir().mkpath(root + u"/office"_s));
        QVERIFY(put(root + u"/office/keep.txt"_s, "keep"));
        QCOMPARE(installExtension(ExtensionKind::Studio, zip, root), InstallResult::Installed);
        QVERIFY(toolAvailable(Tool::ProImaging));
        QVERIFY(validInstallation(ExtensionKind::Studio, folder, true));
        QVERIFY(QFileInfo::exists(root + u"/office/keep.txt"_s));
        QCOMPARE(installExtension(ExtensionKind::Studio, zip, root),
                 InstallResult::AlreadyInstalled);
    }

    void legacyStudio_data()
    {
        QTest::addColumn<QString>("oldZip");
        QTest::addColumn<QString>("expected");
        QTest::newRow("1.0.0") << qEnvironmentVariable("ENGINEER_LEGACY_STUDIO_ZIP") << u"1.0.0"_s;
        QTest::newRow("1.0.1") << qEnvironmentVariable("ENGINEER_STUDIO_101_ZIP") << u"1.0.1"_s;
        QTest::newRow("1.0.2") << qEnvironmentVariable("ENGINEER_STUDIO_102_ZIP") << u"1.0.2"_s;
        QTest::newRow("1.0.3") << qEnvironmentVariable("ENGINEER_STUDIO_103_ZIP") << u"1.0.3"_s;
        QTest::newRow("1.0.4") << qEnvironmentVariable("ENGINEER_STUDIO_104_ZIP") << u"1.0.4"_s;
        QTest::newRow("1.0.5") << qEnvironmentVariable("ENGINEER_STUDIO_105_ZIP") << u"1.0.5"_s;
        QTest::newRow("1.1.0") << qEnvironmentVariable("ENGINEER_STUDIO_110_ZIP") << u"1.1.0"_s;
    }

    void legacyStudio()
    {
        QFETCH(QString, oldZip);
        QFETCH(QString, expected);
        if (oldZip.isEmpty() || zip.isEmpty())
            QSKIP("Supply the current and previous Studio packages for comparison.");
        const auto oldRoot = temp.filePath(u"previous-"_s + expected);
        const auto oldFolder = oldRoot + u"/studio"_s;
        QCOMPARE(installExtension(ExtensionKind::Studio, oldZip, oldRoot), InstallResult::InvalidPackage);
        QVERIFY(!QDir(oldRoot).exists());
        QCOMPARE(installExtension(ExtensionKind::Studio, zip, oldRoot), InstallResult::Installed);
        QString version;
        QVERIFY(validInstallation(ExtensionKind::Studio, oldFolder, true, &version));
        QCOMPARE(version, extensionVersion(ExtensionKind::Studio));
        QVERIFY(validStudioWorker(oldFolder, u"engineer_fonts.exe"_s));
        const auto searchPaths = QDir::searchPaths(u"engineerExtensions"_s);
        const auto restore = qScopeGuard([&] {
            QDir::setSearchPaths(u"engineerExtensions"_s, searchPaths);
        });
        QDir::setSearchPaths(u"engineerExtensions"_s, { oldRoot });
        const auto input = inspectSource(dng);
        QCOMPARE(input.issue, ImportIssue::None);
        QCOMPARE(input.source.format, F::Dng);
        const auto converted = convert(input.source, F::Jpeg, oldRoot);
        QCOMPARE(converted.state, ConversionState::Succeeded);
        QCOMPARE(QImageReader(converted.output).size(), input.source.dimensions);
        QCOMPARE(installExtension(ExtensionKind::Studio, zip, oldRoot),
                 InstallResult::AlreadyInstalled);
        QVERIFY(validInstallation(ExtensionKind::Studio, folder, true, &version));
        QCOMPARE(version, extensionVersion(ExtensionKind::Studio));
        // A retired marker cannot authorize workers from the new release.
        const auto marker = u"/engineer-studio.json"_s;
        QFile manifest(oldFolder + marker);
        QVERIFY(manifest.open(QIODevice::ReadOnly));
        auto data = manifest.readAll();
        manifest.close();
        data.replace(version.toUtf8(), expected.toUtf8());
        QVERIFY(manifest.open(QIODevice::WriteOnly | QIODevice::Truncate));
        QCOMPARE(manifest.write(data), data.size());
        manifest.close();
        QVERIFY(!validInstallation(ExtensionKind::Studio, oldFolder, true));
        QVERIFY(!validStudioWorker(oldFolder, u"ffmpeg.exe"_s));
        QCOMPARE(uninstallExtension(ExtensionKind::Studio, oldRoot), MaintenanceResult::Unsafe);
        QVERIFY(QFileInfo::exists(oldFolder + marker));
    }

    void registry()
    {
        const auto patterns = filePatterns(Category::Image, true);
        const auto standard = filePatterns(Category::Image);
        int raw = 0;
        for (const auto &pattern : patterns) {
            const auto format = formatForPath(u"Photo"_s + pattern.mid(1).toUpper());
            if (!isProInput(format))
                continue;
            QVERIFY(!standard.contains(pattern));
            const bool writable = format == F::Dng || isStudioFormat(format);
            if (writable)
                QCOMPARE(formatForSuffix(outputSuffix(format)), format);
            else
                QVERIFY(outputSuffix(format).isEmpty());
            QCOMPARE(categoryOf(format), Category::Image);
            if (isRawInput(format))
                ++raw;
            QCOMPARE(targetsFor(format).contains(format), writable && !zip.isEmpty());
            QCOMPARE(targetsFor(F::Png).contains(format), isStudioFormat(format) && !zip.isEmpty());
        }
        QCOMPARE(raw, 10);
        QCOMPARE(patterns.size(), standard.size() + 25);
        QCOMPARE(formatForSuffix(u"raw"_s), F::Unknown);
        QCOMPARE(formatForSuffix(u"psb"_s), F::Psb);
        QCOMPARE(formatForSuffix(u"png"_s), F::Png);
        QCOMPARE(formatForSuffix(u"tiff"_s), F::Tiff);
    }

    void rawTargetsAndDngCopy()
    {
        if (zip.isEmpty())
            QSKIP("Set ENGINEER_STUDIO_TEST_ZIP for integration");
        const auto input = inspectSource(dng);
        QCOMPARE(input.issue, ImportIssue::None);
        QCOMPARE(input.source.format, F::Dng);
        QCOMPARE(input.source.dimensions, QSize(80, 128));
        QCOMPARE(inspectSource(dng, Category::Video).issue, ImportIssue::OtherCategory);
        QCOMPARE(inspectSource(dng, Category::Image, {}, { input.source.identity }).issue,
                 ImportIssue::Duplicate);
        QVERIFY(allowsDng(input.source));
        const auto copy = convert(input.source, F::Dng, temp.path());
        QCOMPARE(copy.state, ConversionState::Copied);
        QCOMPARE(QFileInfo(copy.output).fileName(), input.source.name);
        const auto collision = convert(input.source, F::Dng, temp.path());
        QCOMPARE(collision.state, ConversionState::Copied);
        QVERIFY(copy.output != collision.output);
        QFile original(dng);
        QVERIFY(original.open(QIODevice::ReadOnly));
        const auto bytes = original.readAll();
        for (const auto &file : { copy.output, collision.output }) {
            QFile saved(file);
            QVERIFY(saved.open(QIODevice::ReadOnly));
            QCOMPARE(saved.readAll(), bytes);
        }
        QCOMPARE(convert(inspectSource(copy.output).source, F::Dng, temp.path()).state,
                 ConversionState::AlreadyInFolder);
        QCOMPARE(convert(input.source, F::Arw, temp.path()).error,
                 ConversionError::UnsupportedTarget);
        QVERIFY(commonTargets({ F::Cr3, F::Nef, F::Dng }).contains(F::Dng));
        QVERIFY(commonTargets({ F::Cr3, F::Nef, F::Dng }).contains(F::Jpeg));
        QVERIFY(!commonTargets({ F::Arw, F::Png }).contains(F::Dng));
        QVERIFY(!commonTargets({ F::Dng, F::Psd }).contains(F::Dng));
        auto unsupported = input.source;
        unsupported.format = F::Cr2;
        unsupported.dngExport = false;
        const ConversionJob first{ 1, input.source };
        OutputManager mixed({ F::Dng, temp.path(), { first, { 2, unsupported } }, {} });
        std::atomic_bool stopped = false;
        QCOMPARE(mixed.convert(first, stopped).error, ConversionError::UnsupportedTarget);
        QVERIFY(commonTargets({ F::Dng, F::Psd, F::Png }).contains(F::Tiff16));
        auto targets = targetsFor(F::Dng);
        QVERIFY(targets.removeOne(F::Dng));
        for (const auto type : { F::Exr, F::Hdr, F::Pfm, F::Jp2, F::J2k, F::Icns, F::Tga, F::BigTiff,
                                 F::Tiff32, F::TiffPages, F::Pdf, F::PdfMerge })
            QVERIFY(targets.removeOne(type));
        QCOMPARE(targets.size(), 8);
        for (auto target : targets) {
            const auto result = convert(input.source, target, temp.path());
            QCOMPARE(result.error, ConversionError::None);
            QCOMPARE(result.state, ConversionState::Succeeded);
            if (target == F::Ico)
                continue;
            QImage image(result.output);
            QCOMPARE(image.size(), input.source.dimensions);
            if (isPrecisionTarget(target) || target == F::Png || target == F::Tiff) {
                QCOMPARE(image.depth(), 64);
                QVERIFY(image.colorSpace().isValid());
                QSet<quint16> values;
                for (int y = 0; y < image.height(); ++y) {
                    const auto *row = reinterpret_cast<const QRgba64 *>(image.constScanLine(y));
                    for (int x = 0; x < image.width(); ++x)
                        values.insert(row[x].red());
                }
                QVERIFY(values.size() > 256);
            }
        }
        const auto fakeTiff = temp.filePath(u"disguised-as-tiff.tif"_s);
        QVERIFY(QFile::copy(dng, fakeTiff));
        QVERIFY(inspectSource(fakeTiff).issue != ImportIssue::None);
        const auto other = temp.filePath(u"disguised.nef"_s);
        QVERIFY(QFile::copy(dng, other));
        QVERIFY(inspectSource(other).issue != ImportIssue::None);
        QVERIFY(!QFileInfo::exists(temp.filePath(u"disguised.tif"_s)));
    }

    void artwork()
    {
        if (zip.isEmpty())
            QSKIP("Set ENGINEER_STUDIO_TEST_ZIP for integration");
        for (int i = 0; i < 6; ++i) {
            const auto path = temp.filePath(u"分层 %1."_s.arg(i)
                                            + (i < 4    ? u"psd"_s
                                               : i == 4 ? u"kra"_s
                                                        : u"ora"_s));
            const auto data =
                i < 4 ? proFixtures::psd(16, true, false, i) : proFixtures::drawing(i == 4);
            QVERIFY(put(path, data));
            const auto input = inspectSource(path);
            QCOMPARE(input.issue, ImportIssue::None);
            QCOMPARE(convert(input.source, F::Dng, temp.path()).error,
                     ConversionError::UnsupportedTarget);
            QVERIFY(input.source.hasAlphaChannel.value_or(false));
            QCOMPARE(input.source.dimensions, QSize(3, 2));
            for (auto target : { F::Png16, F::Tiff16, F::Jpeg }) {
                const auto result = convert(input.source, target, temp.path());
                QCOMPARE(result.error, ConversionError::None);
                const QImage image(result.output);
                QCOMPARE(image.size(), input.source.dimensions);
                if (target == F::Jpeg) {
                    QVERIFY(!image.hasAlphaChannel());
                    continue;
                }
                QCOMPARE(image.depth(), 64);
                QCOMPARE(image.pixelColor(0, 0), QColor(Qt::red));
                QCOMPARE(image.pixelColor(2, 0).alpha(), 0);
                QVERIFY(qAbs(image.pixelColor(1, 0).alpha() - 128) <= 1);
                if (i < 4)
                    QCOMPARE(image.pixelColor(0, 1).rgba64().red(), 513);
            }
        }
        const auto missing = temp.filePath(u"no.psd"_s);
        QVERIFY(put(missing, proFixtures::psd(8, true, false, 1, false)));
        QCOMPARE(inspectSource(missing).issue, ImportIssue::MissingComposite);
        const auto tiny = temp.filePath(u"thumbnail.kra"_s);
        QVERIFY(put(tiny, proFixtures::drawing(true, false)));
        QCOMPARE(inspectSource(tiny).issue, ImportIssue::MissingComposite);
        const auto wrong = temp.filePath(u"wrong.ora"_s);
        QVERIFY(put(wrong, proFixtures::drawing(false, true, true)));
        QVERIFY(inspectSource(wrong).issue != ImportIssue::None);
    }

    void standardInputs()
    {
        if (zip.isEmpty())
            QSKIP("Set ENGINEER_STUDIO_TEST_ZIP for integration");
        QTemporaryDir inputs;
        QVERIFY(inputs.isValid());
        for (const auto *codec : { "jpeg", "png", "bmp", "webp", "tiff", "ico" })
            QVERIFY(put(inputs.filePath(u"test."_s + QString::fromLatin1(codec)),
                        fixtures::encoded(codec)));
        QVERIFY(put(inputs.filePath(u"test.gif"_s), fixtures::gif()));
        QVERIFY(
            QFile::copy(fixtures::heif(u"clap_cropped.avif"_s), inputs.filePath(u"test.avif"_s)));
        QVERIFY(QFile::copy(fixtures::heif(u"uncompressed_pix_RGB.heif"_s),
                            inputs.filePath(u"test.heif"_s)));
        QVERIFY(QFile::copy(fixtures::jxl(u"stripes.jxl"_s), inputs.filePath(u"test.jxl"_s)));
        QVERIFY(put(inputs.filePath(u"mismatch.jpg"_s), fixtures::encoded("png")));
        for (const auto &file : QDir(inputs.path()).entryList(QDir::Files)) {
            const auto input = inspectSource(inputs.filePath(file));
            QCOMPARE(input.issue, ImportIssue::None);
            for (auto target : { F::Png16, F::Tiff16 }) {
                const auto result = convert(input.source, target, temp.path());
                QVERIFY2(result.error == ConversionError::None,
                         qPrintable(file + u" -> "_s + formatName(target)));
                QImage image(result.output);
                QCOMPARE(image.size(), input.source.dimensions);
                QVERIFY(image.depth() == 64 || image.format() == QImage::Format_Grayscale16);
                QVERIFY(image.colorSpace().isValid());
            }
        }
    }

    void precision()
    {
        if (zip.isEmpty())
            QSKIP("Set ENGINEER_STUDIO_TEST_ZIP for integration");
        QImage original(256, 256, QImage::Format_RGBA64);
        original.setColorSpace(QColorSpace::DisplayP3);
        for (int y = 0; y < 256; ++y) {
            auto *row = reinterpret_cast<QRgba64 *>(original.scanLine(y));
            for (int x = 0; x < 256; ++x) {
                const auto n = quint16(256 * y + x);
                row[x] = QRgba64::fromRgba64(n, quint16(65535 - n), 12345, n);
            }
        }
        auto path = temp.filePath(u"渐变.png"_s);
        QVERIFY(original.save(path));
        for (auto target : { F::Tiff16, F::Png16, F::Png16 }) {
            const auto input = inspectSource(path);
            QCOMPARE(input.issue, ImportIssue::None);
            const auto result = convert(input.source, target, temp.path());
            QCOMPARE(result.error, ConversionError::None);
            QCOMPARE(result.state, ConversionState::Succeeded);
            QVERIFY(result.output != path);
            QImage actual(result.output);
            QCOMPARE(actual.depth(), 64);
            QCOMPARE(actual.colorSpace(), original.colorSpace());
            QVERIFY(actual.convertToFormat(QImage::Format_RGBA64) == original);
            path = result.output;
        }
        QCOMPARE(convert(inspectSource(path).source, F::Png, temp.path()).state,
                 ConversionState::AlreadyInFolder);
    }

    void studioRoundTrips()
    {
        if (zip.isEmpty())
            QSKIP("Set ENGINEER_STUDIO_TEST_ZIP for integration");
        QTemporaryDir scratch;
        QVERIFY(scratch.isValid());
        QImage original(57, 31, QImage::Format_RGBA64);
        original.setColorSpace(QColorSpace::SRgb);
        for (int y = 0; y < original.height(); ++y)
            for (int x = 0; x < original.width(); ++x)
                original.setPixelColor(x, y,
                                       QColor::fromRgba64(quint16(x * 1031), quint16(y * 1731), 321,
                                                          quint16(60000 + x)));
        const auto png = scratch.filePath(u"渐变.png"_s);
        QVERIFY(original.save(png));
        const auto input = inspectSource(png);
        QCOMPARE(input.issue, ImportIssue::None);
        for (const auto target :
             { F::Exr, F::Hdr, F::Jp2, F::J2k, F::Tga, F::Icns, F::BigTiff, F::Tiff32 }) {
            const auto name = formatName(target);
            const auto result = convert(input.source, target, scratch.path());
            qInfo() << name << int(result.error);
            QVERIFY2(result.state == ConversionState::Succeeded, qPrintable(name));
            const auto reopen = inspectSource(result.output);
            QCOMPARE(reopen.issue, ImportIssue::None);
            QCOMPARE(reopen.source.format, target == F::Tiff32 ? F::Tiff : target);
            if (target != F::Icns)
                QCOMPARE(reopen.source.dimensions, original.size());
            else
                QCOMPARE(reopen.source.dimensions, QSize(1024, 1024));
            const auto restored = convert(reopen.source, F::Png16, scratch.path());
            QCOMPARE(restored.error, ConversionError::None);
            QImage actual(restored.output);
            QCOMPARE(actual.depth(), 64);
            if (target == F::Jp2 || target == F::J2k)
                QCOMPARE(actual.convertToFormat(QImage::Format_RGBA64), original);
        }
        for (const auto &profile : { u"srgb"_s, u"linear"_s, u"p3"_s, u"adobe-rgb"_s }) {
            const ConversionJob job{ 1, input.source };
            ConversionBatch batch{ F::Png16, scratch.path(), { job }, {} };
            batch.options.profile = profile;
            std::atomic_bool stop = false;
            const auto result = OutputManager(batch).convert(job, stop);
            QCOMPARE(result.error, ConversionError::None);
            const auto actual = QImage(result.output);
            QCOMPARE(actual.depth(), 64);
            const auto expected = profile == u"linear"      ? QColorSpace::SRgbLinear
                                  : profile == u"p3"        ? QColorSpace::DisplayP3
                                  : profile == u"adobe-rgb" ? QColorSpace::AdobeRgb
                                                            : QColorSpace::SRgb;
            QCOMPARE(actual.colorSpace(), QColorSpace(expected));
        }
        for (int compression = 0; compression < 4; ++compression) {
            const auto path = scratch.filePath(u"layer-%1.psb"_s.arg(compression));
            QVERIFY(put(path, proFixtures::psd(16, true, false, compression, true, true)));
            const auto psb = inspectSource(path);
            QCOMPARE(psb.issue, ImportIssue::None);
            const auto result = convert(psb.source, F::Png16, scratch.path());
            QCOMPARE(result.error, ConversionError::None);
            QCOMPARE(QImage(result.output).pixelColor(0, 1).rgba64().red(), 513);
        }
    }

    void tiffPages()
    {
        if (zip.isEmpty())
            QSKIP("Set ENGINEER_STUDIO_TEST_ZIP for integration");
        QTemporaryDir scratch;
        ConversionBatch batch{ F::TiffPages, scratch.path(), {}, {} };
        for (int i = 0; i < 3; ++i) {
            QImage page(36 + i, 24 + i, QImage::Format_RGB32);
            page.fill(i == 1 ? Qt::green : Qt::red);
            auto file = scratch.filePath(u"page-%1.png"_s.arg(i));
            QVERIFY(page.save(file));
            batch.jobs.append({ quint64(i + 1), inspectSource(file).source });
        }
        std::atomic_bool stop = false;
        OutputManager manager(batch);
        const auto merged = manager.convert(batch.jobs.first(), stop);
        QCOMPARE(merged.error, ConversionError::None);
        QCOMPARE(manager.convert(batch.jobs.last(), stop).output, merged.output);
        const auto input = inspectSource(merged.output);
        QCOMPARE(input.issue, ImportIssue::None);
        QCOMPARE(input.source.pages, 3);
        QCOMPARE(convert(input.source, F::Tiff, scratch.path()).state,
                 ConversionState::AlreadyInFolder);
        ConversionBatch selected{ F::Png16, scratch.path(), { { 1, input.source } }, {} };
        selected.options.tiffPage = 2;
        const auto output = OutputManager(selected).convert(selected.jobs.first(), stop);
        QCOMPARE(output.error, ConversionError::None);
        const QImage green(output.output);
        QCOMPARE(green.size(), QSize(37, 25));
        QCOMPARE(green.pixelColor(0, 0), QColor(Qt::green));
        const auto split = convert(input.source, F::TiffSplit, scratch.path());
        QCOMPARE(split.error, ConversionError::None);
        const QDir dir(split.output);
        QCOMPARE(dir.entryList(QDir::Files).size(), 3);
        QCOMPARE(QImage(dir.filePath(u"page-0003.png"_s)).size(), QSize(38, 26));
        selected.options.tiffPage = 4;
        QCOMPARE(OutputManager(selected).convert(selected.jobs.first(), stop).state,
                 ConversionState::Failed);
    }

    void dngBatch()
    {
        const auto paths =
            qEnvironmentVariable("ENGINEER_PRO_SAMPLES").split(u';', Qt::SkipEmptyParts);
        if (zip.isEmpty() || paths.isEmpty())
            QSKIP("Optional external RAW samples");
        QTemporaryDir output;
        QVERIFY(output.isValid());
        ConversionBatch batch{ F::Dng, output.path(), {}, {} };
        for (const auto &path : paths) {
            if (!isRawInput(formatForPath(path)))
                continue;
            const auto input = inspectSource(path);
            QVERIFY2(input.issue == ImportIssue::None, qPrintable(path));
            QVERIFY2(allowsDng(input.source), qPrintable(path));
            batch.jobs.append({ quint64(batch.jobs.size() + 1), input.source });
        }
        if (batch.jobs.isEmpty())
            QSKIP("No camera files supplied");
        OutputManager manager(batch);
        std::atomic_bool stop = false;
        for (const auto &job : batch.jobs) {
            const auto &source = job.source;
            const auto result = manager.convert(job, stop);
            QCOMPARE(result.error, ConversionError::None);
            QCOMPARE(result.state, source.format == F::Dng ? ConversionState::Copied
                                                           : ConversionState::Succeeded);
            QCOMPARE(QFileInfo(source.path).size(), source.bytes);
            const auto check = inspectSource(result.output);
            QCOMPARE(check.issue, ImportIssue::None);
            QCOMPARE(check.source.format, F::Dng);
            QCOMPARE(check.source.dimensions, source.dimensions);
            const auto rendered = convert(check.source, F::Jpeg, output.path());
            QCOMPARE(rendered.state, ConversionState::Succeeded);
            QCOMPARE(QImageReader(rendered.output).size(), source.dimensions);
            qInfo() << source.name << "DNG" << result.bytes;
        }
    }

    void samples()
    {
        const auto paths =
            qEnvironmentVariable("ENGINEER_PRO_SAMPLES").split(u';', Qt::SkipEmptyParts);
        if (zip.isEmpty() || paths.isEmpty())
            QSKIP("Optional external samples");
        for (const auto &path : paths) {
            const auto input = inspectSource(path);
            QVERIFY2(input.issue == ImportIssue::None, qPrintable(path));
            for (auto target : { F::Jpeg, F::Tiff16 }) {
                auto result = convert(input.source, target, temp.path());
                QVERIFY2(result.state == ConversionState::Succeeded, qPrintable(path));
                QCOMPARE(QImageReader(result.output).size(), input.source.dimensions);
                if (target == F::Tiff16) {
                    const QImage img(result.output);
                    QVERIFY(img.depth() == 64 || img.format() == QImage::Format_Grayscale16);
                    QVERIFY(img.colorSpace().isValid());
                }
                QVERIFY(QFile::remove(result.output));
            }
            qInfo() << QFileInfo(path).fileName() << input.source.dimensions;
        }
    }

    void damagedModule()
    {
        if (zip.isEmpty())
            QSKIP("Set ENGINEER_STUDIO_TEST_ZIP for integration");
        QFile dll(folder + u"/libraw.dll"_s);
        QVERIFY(dll.open(QIODevice::ReadWrite));
        QVERIFY(dll.write("bad", 3) == 3);
        dll.close();
        QVERIFY(!validInstallation(ExtensionKind::Studio, folder, true));
        QCOMPARE(inspectSource(dng).issue, ImportIssue::MissingStudio);
        QVERIFY(dll.remove());
        QVERIFY(!toolAvailable(Tool::ProImaging));
        QVERIFY(!targetsFor(F::Tiff).contains(F::Png16));
        QVERIFY(targetsFor(F::Tiff).contains(F::Jpeg));
    }
};

QTEST_GUILESS_MAIN(ProImagingTest)
#include "tst_ProImaging.moc"
