#include "app/OutputManager.h"
#include "engines/FileEngine.h"
#include "engines/fonts/Fonts.h"
#include "platform/ExtensionInstaller.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

using namespace engineer;
using namespace Qt::StringLiterals;
using F = FileFormat;
namespace {
// Self-authored FontBuilder fixtures. The only visible glyph is a rectangle
// (20,0) to (400,500) under U+0041. FontTools encoded these independently,
// exercising transformed glyf/loca in addition to the worker's null transform.
const auto ttf = QByteArray::fromHex("774f4632000100000000015c000a000000000324000001120001000000000"
                                     "000000000000000000000000000000000000660"
                                     "00340a1c360136022403060b0600042005821407261b8302001e05ee9e93d"
                                     "02c8606e38092369cf1f0df7eedbe99c17c2d62"
                                     "1a8a58a8d6dd1ba71337645a223538fd9317717053cc3ca6c852b8bfbf6c9"
                                     "bbfad3bfebe0b9f3e3f051e625f6b8b3891b02d"
                                     "cd3c8193071459409aded00ecda314edf1cb8d7254d1d6a5080ec0ce167bf"
                                     "6f26467c8c00f80933a21a3e60dd41493288ac0"
                                     "5ea776705f0048a02050d005288028037928d5aacf0081e0bb9791cdffde9"
                                     "cffe0f7c8a3af46b423c8120876f840546acea3"
                                     "2d000011156a024911200100a0d7a500611001921e830214351302749bb02"
                                     "08bd227b4acf7920cdb9762d171eb36efebaec6"
                                     "4ee0f29fa96e3c4eba81d6ded081771fcedd7832e9c0937b37ceedbb70e5c"
                                     "3bd13cad94916c4ac2d242569ea2c000000");
const auto otf =
    QByteArray::fromHex("774f46324f54544f00000180000900000000034c0000013c00010000000000000000000000"
                        "00000000000000000000000d79"
                        "06600034013602240306040605821407201ba602002e0ee2b1a3d10354345b85d1c64577bf"
                        "8987ffdf1ffd3eefde01fc460a"
                        "050acdf94308495a7d5afda9010c80c6290cb595881b0805fcbfeef870c20325d2426d2d68"
                        "6d09b68093760d13c9bc2d908b"
                        "06d29658764b06b12822eaebd64f1d728888f6834df66b559c3f602421227a7e5cfce84f3f"
                        "baf3dedd1f633f54bc69bafbbd"
                        "a1f57d4b11d131bc194ac1b2e9171819cfb9f987c694f63ae5cd1fcd7f54354af1251ea990"
                        "991e60f50eebd653f91fa9f40c"
                        "c9955020a13d09b46725591658ffdf95027683f34fbdb9af69e96b29bd80e7bba76bede251"
                        "7c415280e035c7c417ed87e391"
                        "0000447c41bb0d0a543b2a40a8478042957a01b2f6b60095da2693c83542f7424d85465b94"
                        "4ded9f2a4ddc42c281c302c642"
                        "ff85db2ebbe2b013ce29b79d73da09876d39e2982b4e3b60b2b754cf26f3e3490000");
bool write(const QString &path, const QByteArray &data)
{
    QFile f(path);
    return f.open(QIODevice::WriteOnly | QIODevice::NewOnly) && f.write(data) == data.size();
}
QByteArray read(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray{};
}
ConversionResult save(const FileSource &input, F target, const QString &directory)
{
    ConversionBatch batch{ target, directory, { { 1, input } }, { input.path } };
    std::atomic_bool stop = false;
    return OutputManager(batch).convert(batch.jobs.first(), stop);
}
} // namespace

class FontsTest final : public QObject {
    Q_OBJECT
    QTemporaryDir temp;
    const QString root = temp.filePath(u"扩展"_s);
    const QString a = temp.filePath(u"无衬线.WOFF2"_s), b = temp.filePath(u"衬线.woff2"_s);
    const QString zip = qEnvironmentVariable("ENGINEER_STUDIO_TEST_ZIP");
private slots:
    void initTestCase()
    {
        QVERIFY(temp.isValid());
        QVERIFY(write(a, ttf));
        QVERIFY(write(b, otf));
        QDir::setSearchPaths(u"engineerExtensions"_s, { root });
        QCOMPARE(inspectSource(a).issue, ImportIssue::MissingStudio);
        QVERIFY(targetsFor(F::Woff2).isEmpty());
        if (zip.isEmpty())
            QSKIP("Set ENGINEER_STUDIO_TEST_ZIP for integration");
        QCOMPARE(installExtension(ExtensionKind::Studio, zip, root), InstallResult::Installed);
        QVERIFY(toolAvailable(Tool::Fonts));
        QCOMPARE(categoryOf(F::Otf), Category::Font);
    }
    void roundTrips_data()
    {
        QTest::addColumn<bool>("truetype");
        QTest::newRow("TrueType glyf") << true;
        QTest::newRow("OpenType CFF") << false;
    }
    void roundTrips()
    {
        QFETCH(bool, truetype);
        const auto input = truetype ? a : b;
        const auto outline = truetype ? F::Ttf : F::Otf;
        const auto other = truetype ? F::Otf : F::Ttf;
        const auto probe = inspectSource(input);
        QCOMPARE(probe.issue, ImportIssue::None);
        QCOMPARE(probe.source.fontOutline, outline);
        QCOMPARE(probe.source.fontFamily, u"Studio Solid"_s);
        const auto choices = specificTargets(probe.source);
        QCOMPARE(choices.size(), 3);
        QVERIFY(choices.contains(outline));
        QVERIFY(!choices.contains(other));
        QTemporaryDir out;
        QVERIFY(out.isValid());
        QCOMPARE(save(probe.source, other, out.path()).error, ConversionError::UnsupportedTarget);
        QVERIFY(QDir(out.path()).isEmpty());
        const auto copy = save(probe.source, F::Woff2, out.path());
        QCOMPARE(copy.state, ConversionState::Copied);
        QCOMPARE(read(copy.output), read(input));
        FileSource current = probe.source;
        QByteArray original;
        for (auto target : { outline, F::Woff, F::Woff2, outline, F::Woff2, F::Woff, outline }) {
            const auto result = save(current, target, out.path());
            QCOMPARE(result.state, ConversionState::Succeeded);
            const auto back = inspectSource(result.output);
            QCOMPARE(back.issue, ImportIssue::None);
            current = back.source;
            QCOMPARE(current.format, target);
            QCOMPARE(current.fontOutline, outline);
            QCOMPARE(current.fontFamily, probe.source.fontFamily);
            QVERIFY(!specificTargets(current).contains(other));
            const auto bytes = read(result.output);
            if (target == outline) {
                if (original.isEmpty())
                    original = bytes;
                QCOMPARE(bytes, original);
            } else
                QVERIFY(bytes.startsWith(target == F::Woff2 ? "wOF2" : "wOFF"));
        }
    }
    void rejectInvalid()
    {
        const auto wrong = temp.filePath(u"wrong.ttf"_s);
        QVERIFY(write(wrong, otf));
        QCOMPARE(inspectSource(wrong).issue, ImportIssue::ContentMismatch);
        const auto broken = temp.filePath(u"truncated.woff2"_s);
        QVERIFY(write(broken, ttf.chopped(3)));
        QCOMPARE(inspectSource(broken).issue, ImportIssue::Corrupt);
        const auto large = temp.filePath(u"too-big.woff2"_s);
        auto bytes = ttf;
        bytes[16] = 0x7f;
        QVERIFY(write(large, bytes));
        QCOMPARE(inspectSource(large).issue, ImportIssue::TooLarge);
        const auto bad = temp.filePath(u"invalid.woff"_s);
        QVERIFY(write(bad, QByteArray("wOFF") + QByteArray(42, '\0')));
        QVERIFY(inspectSource(bad).issue != ImportIssue::None);
    }
};
QTEST_GUILESS_MAIN(FontsTest)
#include "tst_Fonts.moc"
