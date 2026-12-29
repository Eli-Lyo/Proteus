#include "TestImages.h"
#include "engines/image/ImageReader.h"

#include <QDir>
#include <QFileInfo>
#include <QImageReader>
#include <QTemporaryDir>
#include <QTest>

using namespace engineer;
using namespace Qt::StringLiterals;

class ImageReaderTest final : public QObject {
    Q_OBJECT

private slots:
    void read_data();
    void read();
    void rejected_data();
    void rejected();
    void renamedAndExtensionless();
    void missingAndDirectory();
    void orientation();
    void oversized();
};

void ImageReaderTest::read_data()
{
    QTest::addColumn<QString>("name");
    QTest::addColumn<FileFormat>("format");
    QTest::addColumn<QSize>("size");
    QTest::addColumn<QString>("fixture");
    const QSize normal(48, 24);
    QTest::newRow("JPEG") << u"image.jpeg"_s << FileFormat::Jpeg << normal << QString();
    QTest::newRow("JPG") << u"photo.JPG"_s << FileFormat::Jpeg << normal << QString();
    QTest::newRow("PNG") << u"image.png"_s << FileFormat::Png << normal << QString();
    QTest::newRow("GIF") << u"image.gif"_s << FileFormat::Gif << QSize(2, 1) << QString();
    QTest::newRow("BMP") << u"image.bmp"_s << FileFormat::Bmp << normal << QString();
    QTest::newRow("TIFF") << u"image.TIFF"_s << FileFormat::Tiff << normal << QString();
    QTest::newRow("TIF") << u"image.tif"_s << FileFormat::Tiff << normal << QString();
    QTest::newRow("ICO") << u"image.ico"_s << FileFormat::Ico << normal << QString();
    QTest::newRow("WebP") << u"image.webp"_s << FileFormat::WebP << normal << QString();
    QTest::newRow("AVIF") << u"image.avif"_s << FileFormat::Avif << QSize(64, 64)
                          << fixtures::heif(u"clap_cropped.avif"_s);
    QTest::newRow("AVIF-alpha") << u"alpha.avif"_s << FileFormat::Avif << QSize(256, 256)
                                << fixtures::heif(u"simple_osm_tile_alpha.avif"_s);
    QTest::newRow("AVIF-transformed") << u"photo.AVIF"_s << FileFormat::Avif << QSize(64, 64)
                                      << fixtures::heif(u"clap_cropped_irot_imir.avif"_s);
    QTest::newRow("HEIF-uncompressed") << u"rgb.heif"_s << FileFormat::Heif << QSize(30, 20)
                                       << fixtures::heif(u"uncompressed_pix_RGB.heif"_s);
    QTest::newRow("HEIF-grid") << u"grid.heif"_s << FileFormat::Heif << QSize(64, 128)
                               << QStringLiteral(LOCAL_TEST_DATA "/tile-grid.heif");
    QTest::newRow("JPEG-XL") << u"image.jxl"_s << FileFormat::JpegXL << normal
                             << fixtures::jxl(u"stripes.jxl"_s);
    QTest::newRow("JPEG-XL-container")
        << u"image.JXL"_s << FileFormat::JpegXL << QSize(24, 48) << fixtures::jxl(u"rotated.jxl"_s);
}

void ImageReaderTest::read()
{
    QFETCH(QString, name);
    QFETCH(FileFormat, format);
    QFETCH(QSize, size);
    QFETCH(QString, fixture);
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto path = dir.filePath(u"\u56fe\u7247 data "_s + name);
    if (!fixture.isEmpty()) {
        QVERIFY2(QFile::copy(fixture, path), qPrintable(fixture));
    } else {
        const auto input = format == FileFormat::Gif
                               ? fixtures::gif()
                               : fixtures::encoded(formatName(format).toLatin1().constData());
        QVERIFY(!input.isEmpty());
        QVERIFY(fixtures::write(path, input));
    }
    QFile file(path);
    QVERIFY(file.open(QIODevice::ReadOnly));
    const auto original = file.readAll();
    file.close();
    const auto probe = inspectImage(path);
    QCOMPARE(probe.issue, ImportIssue::None);
    QCOMPARE(probe.source.format, format);
    QCOMPARE(probe.source.dimensions, size);
    QCOMPARE(probe.source.bytes, original.size());
    QVERIFY(!probe.source.mismatchedSuffix);
    QVERIFY(!probe.source.identity.isEmpty());

    QImage pixels;
    const auto decoded = inspectImage(path, &pixels);
    QCOMPARE(decoded.issue, ImportIssue::None);
    QCOMPARE(pixels.size(), size);
    QCOMPARE(probe.source.identity, decoded.source.identity);
    if (fixture.isEmpty() || format == FileFormat::JpegXL)
        QVERIFY(pixels.pixelColor(0, 0).red() > 220);
    if (name == u"grid.heif"_s) {
        QCOMPARE(pixels.pixelColor(4, 4), QColor(Qt::red));
        QCOMPARE(pixels.pixelColor(4, 100), QColor(Qt::blue));
    }
    if (name.startsWith(u"alpha."_s)) {
        QVERIFY(probe.source.hasAlphaChannel.value_or(false));
        QVERIFY(pixels.hasAlphaChannel());
    }
    if (name == u"image.JXL"_s) {
        QCOMPARE(probe.source.storedDimensions, QSize(48, 24));
        QVERIFY(probe.source.hasTransform);
        QCOMPARE(decoded.source.storedDimensions, probe.source.storedDimensions);
    }
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), original);
}

void ImageReaderTest::rejected_data()
{
    QTest::addColumn<QByteArray>("data");
    QTest::addColumn<ImportIssue>("issue");
    QTest::newRow("empty") << QByteArray() << ImportIssue::Corrupt;
    QTest::newRow("text") << QByteArray("unrelated content") << ImportIssue::Unsupported;
    QTest::newRow("bad-gif") << QByteArray("GIF89a") << ImportIssue::Corrupt;
    QTest::newRow("truncated-gif") << fixtures::gif().chopped(1) << ImportIssue::Corrupt;
    QTest::newRow("truncated-bmp") << fixtures::encoded("bmp").chopped(1) << ImportIssue::Corrupt;
    QTest::newRow("truncated-jpeg") << fixtures::encoded("jpg").chopped(2) << ImportIssue::Corrupt;
    QTest::newRow("multipage") << fixtures::grayTiff(2) << ImportIssue::MultipleImages;
    auto raw = fixtures::grayTiff(1);
    qToLittleEndian<quint16>(50706, raw.data() + 10 + 12 * 8);
    QTest::newRow("DNG-tag") << raw << ImportIssue::Unsupported;
    QTest::newRow("truncated-ico") << fixtures::encoded("ico").chopped(1) << ImportIssue::Corrupt;
    QTest::newRow("truncated-tiff")
        << QByteArray::fromHex("49492a0008000000ffff") << ImportIssue::Corrupt;
    QTest::newRow("truncated-webp") << fixtures::encoded("webp").chopped(3) << ImportIssue::Corrupt;
    QTest::newRow("bad-jpeg") << QByteArray::fromHex("ffd8ff0000ffd9") << ImportIssue::Corrupt;
    QTest::newRow("bad-png") << fixtures::encoded("png").first(40) << ImportIssue::Corrupt;
    QTest::newRow("bad-avif") << QByteArray::fromHex(
        "00000018667479706176696600000000617669666d696631")
                              << ImportIssue::Corrupt;
    QTest::newRow("bad-jxl") << QByteArray::fromHex("ff0a0000") << ImportIssue::Corrupt;
    QTest::newRow("animated-gif") << fixtures::gif(true) << ImportIssue::MultipleImages;
    QTest::newRow("animated-png") << fixtures::animatedPng() << ImportIssue::MultipleImages;
    const auto webp = fixtures::animatedWebP();
    QBuffer webpReader;
    webpReader.setData(webp);
    QVERIFY(webpReader.open(QIODevice::ReadOnly));
    QCOMPARE(QImageReader(&webpReader, "webp").imageCount(), 2);
    QTest::newRow("animated-webp") << webp << ImportIssue::MultipleImages;
    auto mpf = fixtures::encoded("jpg");
    mpf.insert(2, QByteArray::fromHex("ffe200084d5046004949"));
    QTest::newRow("multi-picture-jpeg") << mpf << ImportIssue::MultipleImages;
    // Reject HEVC even if the file has a supported suffix and valid HEIF metadata.
    for (const auto *name : { "lightning_mini.heif", "rainbow-451x461.heic",
                              "clap_cropped.heic", "with-alpha-512x512.heic" }) {
        QFile hevc(fixtures::heif(QString::fromLatin1(name)));
        QVERIFY(hevc.open(QIODevice::ReadOnly));
        QTest::newRow(name) << hevc.readAll() << ImportIssue::Unsupported;
    }
    QFile collection(fixtures::heif(u"../../examples/example.heic"_s));
    QVERIFY(collection.open(QIODevice::ReadOnly));
    QTest::newRow("collection-heic") << collection.readAll() << ImportIssue::MultipleImages;
    QFile still(fixtures::heif(u"clap_cropped.avif"_s));
    QVERIFY(still.open(QIODevice::ReadOnly));
    auto sequence = still.readAll();
    sequence.replace("avif", "avis");
    QTest::newRow("sequence-brand-avif") << sequence << ImportIssue::MultipleImages;
    QFile animated(fixtures::jxl(u"animated.jxl"_s));
    QVERIFY(animated.open(QIODevice::ReadOnly));
    QTest::newRow("animated-jxl") << animated.readAll() << ImportIssue::MultipleImages;
}

void ImageReaderTest::rejected()
{
    QFETCH(QByteArray, data);
    QFETCH(ImportIssue, issue);
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto path = dir.filePath(u"broken.png"_s);
    QVERIFY(fixtures::write(path, data));
    QCOMPARE(inspectImage(path).issue, issue);
    QImage output(1, 1, QImage::Format_RGB32);
    QCOMPARE(inspectImage(path, &output).issue, issue);
    QVERIFY(output.isNull());
}

void ImageReaderTest::renamedAndExtensionless()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    for (const auto &name : { u"photo.jpg"_s, u"photo"_s, u"photo.dat"_s }) {
        const auto path = dir.filePath(name);
        QVERIFY(fixtures::write(path, fixtures::encoded("png")));
        const auto result = inspectImage(path);
        QCOMPARE(result.issue, ImportIssue::None);
        QCOMPARE(result.source.format, FileFormat::Png);
        QCOMPARE(result.source.name, name);
        QCOMPARE(result.source.mismatchedSuffix, name.contains('.'));
    }
}

void ImageReaderTest::missingAndDirectory()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QCOMPARE(inspectImage(dir.path()).issue, ImportIssue::Directory);
    QCOMPARE(inspectImage(dir.filePath(u"missing.jpg"_s)).issue, ImportIssue::Unreadable);
}

void ImageReaderTest::orientation()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    auto input = fixtures::encoded("jpeg");
    // EXIF orientation 6, rotate 90 degrees clockwise.
    input.insert(2,
                 QByteArray::fromHex(
                     "ffe1002245786966000049492a0008000000010012010300010000000600000000000000"));
    const auto path = dir.filePath(u"rotated.jpg"_s);
    QVERIFY(fixtures::write(path, input));
    const auto metadata = inspectImage(path).source;
    QCOMPARE(metadata.dimensions, QSize(24, 48));
    QCOMPARE(metadata.storedDimensions, QSize(48, 24));
    QVERIFY(metadata.hasTransform);
    QVERIFY(!metadata.hasAlphaChannel.value_or(true));
    QImage pixels;
    QCOMPARE(inspectImage(path, &pixels).issue, ImportIssue::None);
    QCOMPARE(pixels.size(), QSize(24, 48));
}

void ImageReaderTest::oversized()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto path = dir.filePath(u"oversized.gif"_s);
    auto large = fixtures::gif();
    // The logical canvas and first frame both claim 16384 by 16384 pixels.
    large.replace(6, 4, QByteArray::fromHex("00400040"));
    large.replace(24, 4, QByteArray::fromHex("00400040"));
    QVERIFY(fixtures::write(path, large));
    QCOMPARE(inspectImage(path).issue, ImportIssue::TooLarge);
}

QTEST_GUILESS_MAIN(ImageReaderTest)
#include "tst_ImageReader.moc"
