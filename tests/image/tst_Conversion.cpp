#include "TestImages.h"
#include "app/OutputManager.h"
#include "engines/image/ImageReader.h"
#include "platform/FilePublish.h"

#include <QBuffer>
#include <QColorSpace>
#include <QImageReader>
#include <QImageWriter>
#include <QRandomGenerator>
#include <QTemporaryDir>
#include <QTest>

#include <filesystem>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <sddl.h>
#endif

using namespace engineer;
using namespace Qt::StringLiterals;

namespace {

QByteArray contents(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return file.readAll();
}

QStringList files(const QDir &dir)
{
    return dir.entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot);
}

ConversionBatch request(const QString &path, const QString &directory,
                        FileFormat target = FileFormat::Jpeg)
{
    return { target, directory, { { 42, inspectImage(path).source } }, { path } };
}

const std::atomic_bool keepGoing = false;

} // namespace

class ConversionTest final : public QObject {
    Q_OBJECT
private slots:
    void pngToJpeg();
    void pngCompression();
    void pngCancellation();
    void targets_data();
    void targets();
    void failures();
    void protectedPaths();
    void orientation();
    void tiffPixels();
    void inputFormats();
    void copyWithoutReencoding();
    void raceAtPublish();
    void unwritableDirectory();
    void largestIcon();
};

void ConversionTest::pngToJpeg()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    QDir dir(root.filePath(u"\u8f93\u51fa folder"_s));
    QVERIFY(QDir().mkpath(dir.path()));
    const auto input = root.filePath(u"photo.png"_s);
    QVERIFY(fixtures::transparentPng(input));
    const auto source = contents(input);
    const auto existing = dir.filePath(u"photo.jpg"_s);
    QVERIFY(fixtures::write(existing, "existing"));
    const auto batch = request(input, dir.path());
    OutputManager manager(batch);
    QList<int> stages;
    const auto result = manager.convert(batch.jobs.first(), keepGoing,
                                        [&](int value) { stages.append(value); });
    QCOMPARE(stages, QList<int>({ 33, 66 }));
    QCOMPARE(result.error, ConversionError::None);
    QCOMPARE(result.state, ConversionState::Succeeded);
    QCOMPARE(result.output, dir.filePath(u"photo (1).jpg"_s));
    QCOMPARE(result.id, 42);
    QVERIFY(result.bytes > 0);
    QCOMPARE(result.bytes, QFileInfo(result.output).size());
    QCOMPARE(contents(input), source);
    QCOMPARE(contents(existing), "existing");
    QImageReader reader(result.output);
    reader.setDecideFormatFromContent(true);
    QVERIFY(reader.canRead());
    QCOMPARE(reader.format(), "jpeg");
    const auto pixels = reader.read();
    QCOMPARE(pixels.size(), QSize(64, 32));
    const auto red = pixels.pixelColor(16, 16);
    QVERIFY(red.red() > 235 && red.green() < 20 && red.blue() < 20);
    const auto white = pixels.pixelColor(48, 16);
    QVERIFY(white.red() > 235 && white.green() > 235 && white.blue() > 235);
    QCOMPARE(files(dir).size(), 2);
}

void ConversionTest::pngCompression()
{
    // Exercise both the flat and textured paths, with non-opaque pixels and an ICC profile.
    QImage image(640, 512, QImage::Format_ARGB32);
    image.setColorSpace(QColorSpace::DisplayP3);
    image.setDotsPerMeterX(3780);
    image.setDotsPerMeterY(3780);
    image.fill(qRgba(12, 64, 128, 211));
    QRandomGenerator random(37);
    for (const bool textured : { false, true }) {
        if (textured) {
            for (int y = 0; y < image.height(); ++y) {
                auto *row = reinterpret_cast<QRgb *>(image.scanLine(y));
                random.generate(row, row + image.width());
            }
        }
        QBuffer output;
        QVERIFY(output.open(QIODevice::WriteOnly));
        QVERIFY(encodeImageCancelable(output, image, FileFormat::Png, keepGoing));
        const auto decoded = QImage::fromData(output.data(), "png");
        QCOMPARE(decoded.convertToFormat(image.format()), image);
        QCOMPARE(decoded.colorSpace(), image.colorSpace());
        QCOMPARE(decoded.dotsPerMeterX(), image.dotsPerMeterX());
        QCOMPARE(decoded.dotsPerMeterY(), image.dotsPerMeterY());
        if (!textured) {
            QBuffer reference;
            QVERIFY(reference.open(QIODevice::WriteOnly));
            QVERIFY(QImageWriter(&reference, "png").write(image));
            QVERIFY(output.size() <= reference.size());
        }
    }
}

void ConversionTest::pngCancellation()
{
    class StopDuringWrite final : public QBuffer {
    public:
        std::atomic_bool stop = false;
        int writesAfterStop = 0;

    private:
        qint64 writeData(const char *data, qint64 size) override
        {
            if (stop)
                ++writesAfterStop;
            const auto written = QBuffer::writeData(data, size);
            if (this->size() >= 16384)
                stop = true;
            return written;
        }
    } output;

    QImage image(640, 512, QImage::Format_ARGB32);
    QRandomGenerator random(19);
    for (int y = 0; y < image.height(); ++y) {
        auto *row = reinterpret_cast<QRgb *>(image.scanLine(y));
        random.generate(row, row + image.width());
    }
    QVERIFY(output.open(QIODevice::WriteOnly));
    QVERIFY(!encodeImageCancelable(output, image, FileFormat::Png, output.stop));
    QVERIFY(output.stop.load());
    QCOMPARE(output.writesAfterStop, 0);
    const auto partial = output.size();
    QVERIFY(!encodeImageCancelable(output, image, FileFormat::Png, output.stop));
    QCOMPARE(output.size(), partial);
}

void ConversionTest::targets_data()
{
    QTest::addColumn<FileFormat>("format");
    for (const auto format : { FileFormat::Jpeg, FileFormat::Png, FileFormat::Bmp, FileFormat::WebP,
                               FileFormat::Tiff, FileFormat::Ico })
        QTest::newRow(qPrintable(formatName(format))) << format;
}

void ConversionTest::targets()
{
    QFETCH(FileFormat, format);
    QTemporaryDir root;
    QVERIFY(root.isValid());
    QVERIFY(imageTargets().contains(format));
    auto input = root.filePath(u"image.png"_s);
    QVERIFY(fixtures::transparentPng(input));
    if (format == FileFormat::Png) {
        input = root.filePath(u"image.tiff"_s);
        QVERIFY(QImage(root.filePath(u"image.png"_s)).save(input, "tiff"));
    }
    auto batch = request(input, root.path(), format);
    OutputManager manager(batch);
    const auto result = manager.convert(batch.jobs.first(), keepGoing);
    QCOMPARE(result.error, ConversionError::None);
    QCOMPARE(result.state, ConversionState::Succeeded);
    QImage pixels;
    const auto decoded = inspectImage(result.output, &pixels);
    QCOMPARE(decoded.issue, ImportIssue::None);
    QCOMPARE(decoded.source.format, format);
    QVERIFY(!decoded.source.mismatchedSuffix);
    if (format == FileFormat::Ico) {
        QCOMPARE(decoded.source.iconCount, 4);
        QCOMPARE(pixels.size(), QSize(256, 256));
        QCOMPARE(pixels.pixelColor(64, 16).alpha(), 0);
        QCOMPARE(pixels.pixelColor(64, 128), QColor(Qt::red));
        QCOMPARE(pixels.pixelColor(192, 128).alpha(), 0);
        QImageReader reader(result.output);
        int i = 0;
        for (const int side : { 256, 48, 32, 16 }) {
            QVERIFY(reader.jumpToImage(i++));
            QCOMPARE(reader.read().size(), QSize(side, side));
#ifdef Q_OS_WIN
            const auto handle = static_cast<HICON>(
                LoadImageW(nullptr, QDir::toNativeSeparators(result.output).toStdWString().c_str(),
                           IMAGE_ICON, side, side, LR_LOADFROMFILE));
            QVERIFY(handle);
            DestroyIcon(handle);
#endif
        }
    } else {
        QCOMPARE(pixels.size(), QSize(64, 32));
        if (format == FileFormat::Bmp || format == FileFormat::Jpeg)
            QVERIFY(pixels.pixelColor(48, 16).red() > 235);
        else
            QCOMPARE(pixels.pixelColor(48, 16).alpha(), 0);
    }
}

void ConversionTest::failures()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    const auto input = root.filePath(u"source.png"_s);
    QVERIFY(fixtures::transparentPng(input));
    const auto original = contents(input);
    auto batch = request(input, root.path());
    const auto &job = batch.jobs.first();

    OutputManager writeFailure(batch, [](QIODevice &file, const QImage &, FileFormat) {
        file.write("partial bytes");
        return false;
    });
    const auto failure = writeFailure.convert(job, keepGoing);
    QCOMPARE(failure.error, ConversionError::Encode);
    QCOMPARE(failure.state, ConversionState::Failed);
    QVERIFY(failure.output.isEmpty());
    OutputManager invalid(batch, [](QIODevice &file, const QImage &, FileFormat) {
        return file.write("broken") == 6;
    });
    QCOMPARE(invalid.convert(job, keepGoing).error, ConversionError::Validation);
    OutputManager wrongFormat(batch, [](QIODevice &file, const QImage &image, FileFormat) {
        return image.save(&file, "png");
    });
    QCOMPARE(wrongFormat.convert(job, keepGoing).error, ConversionError::Validation);
    std::atomic_bool stop = true;
    QCOMPARE(OutputManager(batch).convert(job, stop).state, ConversionState::Canceled);
    for (const auto &directory : { QString{}, u"relative"_s, input, root.filePath(u"missing"_s) }) {
        batch.directory = directory;
        QCOMPARE(OutputManager(batch).convert(job, keepGoing).error, ConversionError::Destination);
    }
    batch.directory = root.path();
    batch.target = FileFormat::Avif;
    QCOMPARE(OutputManager(batch).convert(job, keepGoing).error,
             ConversionError::UnsupportedTarget);
    batch.target = FileFormat::Png;
    const auto already = OutputManager(batch).convert(job, keepGoing);
    QCOMPARE(already.state, ConversionState::AlreadyInFolder);
    QCOMPARE(already.output, input);
    QCOMPARE(already.bytes, original.size());
    QCOMPARE(contents(input), original);
    QCOMPARE(files(root.path()).size(), 1);
    QVERIFY(fixtures::write(input, fixtures::encoded("png", { 100, 200 })));
    QCOMPARE(OutputManager(batch).convert(job, keepGoing).error, ConversionError::SourceChanged);
    batch.target = FileFormat::Jpeg;
    QCOMPARE(OutputManager(batch).convert(job, keepGoing).error, ConversionError::SourceChanged);
    QVERIFY(QFile::remove(input));
    QCOMPARE(OutputManager(batch).convert(job, keepGoing).error, ConversionError::Unreadable);
    QVERIFY(files(root.path()).isEmpty());
}

void ConversionTest::protectedPaths()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    const auto first = root.filePath(u"same.jpg"_s);
    const auto second = root.filePath(u"same.bmp"_s);
    const auto original = fixtures::encoded("png");
    QVERIFY(fixtures::write(first, original));
    QVERIFY(fixtures::write(second, fixtures::encoded("bmp")));
    auto batch = request(first, root.path());
    batch.jobs.append({ 43, inspectImage(second).source });
    batch.inputPaths.insert(root.filePath(u"SAME (1).JPG"_s));
    const auto link = root.filePath(u"same (2).jpg"_s);
    std::error_code ec;
    std::filesystem::create_hard_link(first.toStdWString(), link.toStdWString(), ec);
    QVERIFY(!ec);
    OutputManager output(batch);
    const auto a = output.convert(batch.jobs.first(), keepGoing);
    const auto b = output.convert(batch.jobs.last(), keepGoing);
    QCOMPARE(a.output, root.filePath(u"same (3).jpg"_s));
    QCOMPARE(b.output, root.filePath(u"same (4).jpg"_s));
    QCOMPARE(publishNewFile(a.output, b.output), PublishResult::Conflict);
    QCOMPARE(contents(first), original);
    QCOMPARE(contents(link), original);
    QCOMPARE(files(root.path()).size(), 5);
}

void ConversionTest::orientation()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    auto input = fixtures::encoded("jpeg");
    input.insert(2,
                 QByteArray::fromHex(
                     "ffe1002245786966000049492a0008000000010012010300010000000600000000000000"));
    const auto path = root.filePath(u"rotate.jpg"_s);
    QVERIFY(fixtures::write(path, input));
    const auto batch = request(path, root.path(), FileFormat::Png);
    const auto result = OutputManager(batch).convert(batch.jobs.first(), keepGoing);
    QCOMPARE(result.error, ConversionError::None);
    const auto decoded = inspectImage(result.output);
    QCOMPARE(decoded.source.dimensions, QSize(24, 48));
    QCOMPARE(decoded.source.storedDimensions, QSize(24, 48));
    QVERIFY(!decoded.source.hasTransform);
}

void ConversionTest::tiffPixels()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    const auto path = root.filePath(u"gray.tif"_s);
    QImage gray(23, 12, QImage::Format_Grayscale16);
    for (int y = 0; y < gray.height(); ++y) {
        auto *line = reinterpret_cast<quint16 *>(gray.scanLine(y));
        for (int x = 0; x < gray.width(); ++x)
            line[x] = quint16((y * gray.width() + x) * 233);
    }
    QVERIFY(gray.save(path, "tiff"));
    auto batch = request(path, root.path(), FileFormat::Png);
    auto result = OutputManager(batch).convert(batch.jobs.first(), keepGoing);
    QCOMPARE(result.error, ConversionError::None);
    QCOMPARE(QImage(result.output).convertToFormat(QImage::Format_Grayscale16), gray);

    const auto rotated = root.filePath(u"rotated.tiff"_s);
    QVERIFY(fixtures::write(rotated, fixtures::grayTiff(1, 6)));
    batch = request(rotated, root.path(), FileFormat::Png);
    QCOMPARE(batch.jobs.first().source.storedDimensions, QSize(8, 4));
    QCOMPARE(batch.jobs.first().source.dimensions, QSize(4, 8));
    result = OutputManager(batch).convert(batch.jobs.first(), keepGoing);
    QCOMPARE(result.error, ConversionError::None);
    const QImage image(result.output);
    QCOMPARE(image.size(), QSize(4, 8));
    QCOMPARE(image.pixelColor(3, 0).red(), 255);
    QCOMPARE(image.pixelColor(0, 0).red(), 37);
}

void ConversionTest::inputFormats()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    for (const auto *codec : { "jpeg", "png", "bmp", "webp", "tiff", "ico" })
        QVERIFY(fixtures::write(root.filePath(u"test."_s + QString::fromLatin1(codec)),
                                fixtures::encoded(codec)));
    QVERIFY(fixtures::write(root.filePath(u"test.gif"_s), fixtures::gif()));
    QVERIFY(QFile::copy(fixtures::heif(u"clap_cropped.avif"_s), root.filePath(u"test.avif"_s)));
    QVERIFY(QFile::copy(fixtures::heif(u"uncompressed_pix_RGB.heif"_s), root.filePath(u"test.heif"_s)));
    QVERIFY(QFile::copy(fixtures::jxl(u"stripes.jxl"_s), root.filePath(u"test.jxl"_s)));
    const auto inputs = files(root.path());
    QCOMPARE(inputs.size(), 10);
    const auto targets = imageTargets();
    QCOMPARE(targets.size(), 6);
    const auto out = root.filePath(u"output"_s);
    QVERIFY(QDir().mkpath(out));
    int converted = 0, copied = 0;
    for (const auto &file : inputs) {
        const auto path = root.filePath(file);
        const auto original = contents(path);
        for (const auto target : targets) {
            const auto batch = request(path, out, target);
            const auto &job = batch.jobs.first();
            const auto result = OutputManager(batch).convert(job, keepGoing);
            QVERIFY2(result.error == ConversionError::None,
                     qPrintable(file + u" -> "_s + formatName(target)));
            if (job.source.format == target) {
                QCOMPARE(result.state, ConversionState::Copied);
                QCOMPARE(result.bytes, original.size());
                QCOMPARE(contents(result.output), original);
                QCOMPARE(QFileInfo(result.output).absolutePath(), out);
                QCOMPARE(formatForSuffix(QFileInfo(result.output).suffix()), target);
                ++copied;
                continue;
            }
            ++converted;
            QCOMPARE(result.state, ConversionState::Succeeded);
            const auto probe = inspectImage(result.output);
            QCOMPARE(probe.issue, ImportIssue::None);
            QCOMPARE(probe.source.format, target);
            QCOMPARE(probe.source.dimensions,
                     target == FileFormat::Ico ? QSize(256, 256) : job.source.dimensions);
        }
        QCOMPARE(contents(path), original);
    }
    QCOMPARE(converted, 54);
    QCOMPARE(copied, 6);
    QCOMPARE(files(out).size(), 60);
}

void ConversionTest::copyWithoutReencoding()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    QDir out(root.filePath(u"\u56fe\u7247 folder"_s));
    QVERIFY(QDir().mkpath(out.path()));
    const auto path = root.filePath(u"photo.JPEG"_s);
    auto original = fixtures::encoded("jpeg");
    // Preserve the orientation tag, pixels, and metadata, including a multi-block trailer.
    original.insert(
        2, QByteArray::fromHex(
               "ffe1002245786966000049492a0008000000010012010300010000000600000000000000"));
    for (int i = 0; i < 18; ++i)
        original.insert(2, QByteArray::fromHex("fffeffff") + QByteArray(65533, 'x'));
    QVERIFY(fixtures::write(path, original));
    const auto existing = out.filePath(u"photo.JPEG"_s);
    QVERIFY(fixtures::write(existing, "pre-existing"));
    auto batch = request(path, out.path());
    QCOMPARE(batch.jobs.first().source.dimensions, QSize(24, 48));
    OutputManager manager(batch, [](QIODevice &, const QImage &, FileFormat) { return false; });
    const auto result = manager.convert(batch.jobs.first(), keepGoing);
    QCOMPARE(result.state, ConversionState::Copied);
    QCOMPARE(result.output, out.filePath(u"photo (1).JPEG"_s));
    QCOMPARE(contents(result.output), original);
    QCOMPARE(contents(path), original);
    QCOMPARE(contents(existing), "pre-existing");
    QCOMPARE(files(out).size(), 2);
    QVERIFY(fixtures::write(path, fixtures::encoded("jpeg")));
    QCOMPARE(manager.convert(batch.jobs.first(), keepGoing).error, ConversionError::SourceChanged);
    QVERIFY(QFile::remove(path));
    QCOMPARE(manager.convert(batch.jobs.first(), keepGoing).error, ConversionError::Unreadable);
    QCOMPARE(files(out).size(), 2);

    const auto other = root.filePath(u"mislabeled.jpg"_s);
    const auto png = fixtures::encoded("png");
    QVERIFY(fixtures::write(other, png));
    batch = request(other, out.path(), FileFormat::Png);
    const auto corrected = OutputManager(batch).convert(batch.jobs.first(), keepGoing);
    QCOMPARE(corrected.state, ConversionState::Copied);
    QCOMPARE(corrected.output, out.filePath(u"mislabeled.png"_s));
    QCOMPARE(contents(corrected.output), png);
    QCOMPARE(contents(other), png);
}

void ConversionTest::raceAtPublish()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    const auto path = root.filePath(u"race.png"_s);
    QVERIFY(fixtures::transparentPng(path));
    auto batch = request(path, root.path());
    OutputManager output(batch, [](QIODevice &file, const QImage &pixels, FileFormat target) {
        // Simulate another process publishing after we have already reserved this name.
        const QDir dir = QFileInfo(static_cast<QFile &>(file)).absoluteDir();
        return fixtures::write(dir.filePath(u"race.jpg"_s), "concurrent")
               && encodeImage(file, pixels, target);
    });
    const auto result = output.convert(batch.jobs.first(), keepGoing);
    QCOMPARE(result.error, ConversionError::None);
    QCOMPARE(result.output, root.filePath(u"race (1).jpg"_s));
    QCOMPARE(contents(root.filePath(u"race.jpg"_s)), "concurrent");
    QCOMPARE(files(root.path()).size(), 3);
}

void ConversionTest::unwritableDirectory()
{
#ifdef Q_OS_WIN
    QTemporaryDir root;
    QVERIFY(root.isValid());
    const auto path = root.filePath(u"input.png"_s);
    QVERIFY(fixtures::transparentPng(path));
    const auto original = contents(path);
    const auto locked = root.filePath(u"read-only"_s);
    // Deny FILE_ADD_FILE only in a disposable subdirectory, even for an elevated test process.
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    QVERIFY(ConvertStringSecurityDescriptorToSecurityDescriptorW(
        L"D:P(D;;0x00000002;;;WD)(A;;FA;;;OW)", SDDL_REVISION_1, &descriptor, nullptr));
    SECURITY_ATTRIBUTES attributes{ sizeof(SECURITY_ATTRIBUTES), descriptor, FALSE };
    const bool created =
        CreateDirectoryW(QDir::toNativeSeparators(locked).toStdWString().c_str(), &attributes);
    LocalFree(descriptor);
    QVERIFY(created);
    QVERIFY(QFileInfo(locked).isDir());
    const auto batch = request(path, locked);
    const auto result = OutputManager(batch).convert(batch.jobs.first(), keepGoing);
    QCOMPARE(result.state, ConversionState::Failed);
    QCOMPARE(result.error, ConversionError::Destination);
    QVERIFY(result.output.isEmpty());
    QCOMPARE(contents(path), original);
    const auto copyBatch = request(path, locked, FileFormat::Png);
    const auto failedCopy = OutputManager(copyBatch).convert(copyBatch.jobs.first(), keepGoing);
    QCOMPARE(failedCopy.state, ConversionState::Failed);
    QCOMPARE(failedCopy.error, ConversionError::Destination);
    QVERIFY(files(locked).isEmpty());
    QVERIFY(QDir().rmdir(locked));
#else
    QSKIP("Requires Windows directory permissions");
#endif
}

void ConversionTest::largestIcon()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    const auto smallIcon = fixtures::encoded("ico", { 16, 16 });
    const auto large = fixtures::encoded("ico", { 64, 64 });
    QVERIFY(smallIcon.size() > 22 && large.size() > 22);
    auto bytes = QByteArray::fromHex("000001000200") + smallIcon.mid(6, 16) + large.mid(6, 16)
                 + smallIcon.mid(22) + large.mid(22);
    qToLittleEndian<quint32>(38, bytes.data() + 18);
    qToLittleEndian<quint32>(quint32(38 + smallIcon.size() - 22), bytes.data() + 34);
    const auto path = root.filePath(u"multiple.ico"_s);
    QVERIFY(fixtures::write(path, bytes));
    const auto probe = inspectImage(path);
    QCOMPARE(probe.issue, ImportIssue::None);
    QCOMPARE(probe.source.iconIndex, 1);
    QCOMPARE(probe.source.iconCount, 2);
    QCOMPARE(probe.source.dimensions, QSize(64, 64));
    const auto batch = request(path, root.path(), FileFormat::Png);
    const auto result = OutputManager(batch).convert(batch.jobs.first(), keepGoing);
    QCOMPARE(result.error, ConversionError::None);
    QCOMPARE(QImage(result.output).size(), QSize(64, 64));
    const auto out = root.filePath(u"icons"_s);
    QVERIFY(QDir().mkpath(out));
    const auto copyBatch = request(path, out, FileFormat::Ico);
    const auto copied = OutputManager(copyBatch).convert(copyBatch.jobs.first(), keepGoing);
    QCOMPARE(copied.state, ConversionState::Copied);
    QCOMPARE(contents(copied.output), bytes);
    QCOMPARE(inspectImage(copied.output).source.iconCount, 2);
}

QTEST_GUILESS_MAIN(ConversionTest)
#include "tst_Conversion.moc"
