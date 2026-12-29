#include "engines/document/DocumentEngine.h"
#include "platform/OfficeTools.h"
#include "platform/ExtensionInstaller.h"

#include <QFile>
#include <QFileInfo>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>

#include <miniz.h>

using namespace engineer;
using namespace Qt::StringLiterals;
using F = FileFormat;
using I = ImportIssue;
using E = ConversionError;

namespace {

bool writeFile(const QString &path, const QByteArray &data)
{
    QFile f(path);
    return f.open(QIODevice::WriteOnly | QIODevice::NewOnly) && f.write(data) == data.size();
}

QByteArray contents(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    return f.readAll();
}

I read(const QString &path, FileSource &source)
{
    source = {};
    source.path = path;
    source.format = formatForPath(path);
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return I::Unreadable;
    source.bytes = file.size();
    return inspectDocument(file, source, {});
}

bool presentation(const QString &path, bool macro = false, bool encrypted = false)
{
    mz_zip_archive archive{};
    if (!mz_zip_writer_init_heap(&archive, 0, 4096))
        return false;
    const auto cleanup = qScopeGuard([&] { mz_zip_writer_end(&archive); });
    // ODF requires the length of its first, uncompressed mimetype entry in the local header.
    auto add = [&](const char *name, QByteArray data) {
        auto readBuffer = [](void *opaque, mz_uint64 offset, void *out, size_t count) -> size_t {
            const auto &value = *static_cast<const QByteArray *>(opaque);
            if (offset >= mz_uint64(value.size()))
                return 0;
            const auto size = qMin(count, size_t(value.size()) - size_t(offset));
            std::memcpy(out, value.constData() + offset, size);
            return size;
        };
        return mz_zip_writer_add_read_buf_callback(
            &archive, name, readBuffer, &data, mz_uint64(data.size()), nullptr, nullptr, 0,
            MZ_ZIP_FLAG_WRITE_HEADER_SET_SIZE, nullptr, 0, nullptr, 0);
    };
    const QByteArray type = "application/vnd.oasis.opendocument.presentation";
    const auto manifest = QByteArray(R"(<?xml version="1.0" encoding="UTF-8"?>
<manifest:manifest xmlns:manifest="urn:oasis:names:tc:opendocument:xmlns:manifest:1.0" manifest:version="1.2">
 <manifest:file-entry manifest:full-path="/" manifest:media-type="application/vnd.oasis.opendocument.presentation"/>
 <manifest:file-entry manifest:full-path="content.xml" manifest:media-type="text/xml">)")
                          + (encrypted ? QByteArray("<manifest:encryption-data/>") : QByteArray{})
                          + "</manifest:file-entry></manifest:manifest>";
    const QByteArray data = R"(<?xml version="1.0" encoding="UTF-8"?>
<office:document-content xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0"
 xmlns:draw="urn:oasis:names:tc:opendocument:xmlns:drawing:1.0"
 xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0"
 xmlns:svg="urn:oasis:names:tc:opendocument:xmlns:svg-compatible:1.0" office:version="1.2">
 <office:body><office:presentation><draw:page draw:name="Test">
 <draw:frame svg:x="1cm" svg:y="2cm" svg:width="16cm" svg:height="3cm">
 <draw:text-box><text:p>Slide content</text:p></draw:text-box></draw:frame>
 </draw:page></office:presentation></office:body>
</office:document-content>)";
    if (!add("mimetype", type) || !add("content.xml", data)
        || !add("META-INF/manifest.xml", manifest)
        || (macro && !add("Basic/Standard/Module.xml", "macro")))
        return false;
    void *buffer = nullptr;
    size_t size = 0;
    if (!mz_zip_writer_finalize_heap_archive(&archive, &buffer, &size))
        return false;
    const auto result = writeFile(
        path, QByteArray::fromRawData(static_cast<const char *>(buffer), qsizetype(size)));
    mz_free(buffer);
    return result;
}

QByteArray blankPdf()
{
    QByteArray pdf = "%PDF-1.4\n";
    QByteArray table = "xref\n0 4\n0000000000 65535 f \n";
    int index = 1;
    for (const auto obj :
         { "<< /Type /Catalog /Pages 2 0 R >>", "<< /Type /Pages /Count 1 /Kids [3 0 R] >>",
           "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 600 800] >>" }) {
        table += QByteArray::number(pdf.size()).rightJustified(10, '0') + " 00000 n \n";
        pdf += QByteArray::number(index++) + " 0 obj\n" + obj + "\nendobj\n";
    }
    return pdf + table + "trailer\n<< /Size 4 /Root 1 0 R >>\nstartxref\n"
           + QByteArray::number(pdf.size()) + "\n%%EOF\n";
}

} // namespace

class DocumentTest final : public QObject {
    Q_OBJECT
private slots:
    void tools();
    void providerOrder();
    void retiredRuntime();
    void writer();
    void spreadsheet();
    void slides();
    void customShape();
    void pdf();
    void badInput();
};

void DocumentTest::tools()
{
    QVERIFY(toolAvailable(Tool::Pdf));
    QVERIFY(toolAvailable(Tool::MicrosoftOffice));
    QVERIFY(toolPath(Tool::MicrosoftOffice).endsWith(u"/tools/office/engineer_office.exe"_s));
    {
        const auto old = QDir::searchPaths(u"engineerTools"_s);
        const auto reset = qScopeGuard([&] { QDir::setSearchPaths(u"engineerTools"_s, old); });
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QDir::setSearchPaths(u"engineerTools"_s, { dir.path() });
        QVERIFY(!toolAvailable(Tool::MicrosoftOffice));
        QVERIFY(QDir(dir.path()).mkdir(u"office"_s));
        QVERIFY(writeFile(toolPath(Tool::MicrosoftOffice), "untrusted worker"));
        QVERIFY(!toolAvailable(Tool::MicrosoftOffice));
    }
    QTemporaryDir profile;
    QVERIFY(profile.isValid());
    const auto arg = u"-env:UserInstallation="_s
                     + QUrl::fromLocalFile(profile.path()).toString(QUrl::FullyEncoded);
    if (toolAvailable(Tool::LibreOffice))
        QCOMPARE(runTool(Tool::LibreOffice, { arg, u"--version"_s }, 10000).status, ToolStatus::Ok);
}

void DocumentTest::providerOrder()
{
    const auto host = QDir::searchPaths(u"engineerOfficeRoots"_s);
    const auto extensions = QDir::searchPaths(u"engineerExtensions"_s);
    const auto reset = qScopeGuard([&] {
        QDir::setSearchPaths(u"engineerOfficeRoots"_s, host);
        QDir::setSearchPaths(u"engineerExtensions"_s, extensions);
    });
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QDir::setSearchPaths(u"engineerOfficeRoots"_s, { dir.filePath(u"local"_s) });
    QDir::setSearchPaths(u"engineerExtensions"_s, { dir.path() });
    QVERIFY(officeTools(DocumentKind::Text).isEmpty());
    const auto path = dir.filePath(u"sample.txt"_s);
    QVERIFY(writeFile(path, "Hello"));
    FileSource source;
    QCOMPARE(read(path, source), I::None);
    const auto pdf = dir.filePath(u"result.pdf"_s);
    QCOMPARE(convertDocument(source, F::Pdf, pdf, {}), E::OfficeUnavailable);
    QVERIFY(!QFile::exists(pdf));
    // A missing expansion directory must have no bearing on local provider discovery.
    const auto root = dir.filePath(u"extensions"_s);
    QDir::setSearchPaths(u"engineerExtensions"_s, { root });
    for (auto kind : { DocumentKind::Text, DocumentKind::Spreadsheet, DocumentKind::Presentation })
        QVERIFY(officeTools(kind).isEmpty());
    const QDir local(dir.filePath(u"local"_s));
    QVERIFY(local.mkpath(u"."_s));
    for (const auto &name : { u"soffice.com"_s, u"soffice.bin"_s })
        QVERIFY(writeFile(local.filePath(name), "fixture"));
    QCOMPARE(officeTools(DocumentKind::Presentation), QList<Tool>{ Tool::LibreOffice });
    QVERIFY(officeTools(DocumentKind::Pdf).isEmpty());
    QCOMPARE(convertDocument(source, F::Pdf, pdf, [] { return true; }), E::None);
    QVERIFY(!QDir(root).exists());
    QCOMPARE(officeTools(DocumentKind::Spreadsheet), QList<Tool>{ Tool::LibreOffice });
    QVERIFY(QFile::remove(local.filePath(u"soffice.bin"_s)));
    QVERIFY(officeTools(DocumentKind::Spreadsheet).isEmpty());
    QVERIFY(!QFile::exists(pdf));
}

void DocumentTest::retiredRuntime()
{
    const auto old = QDir::searchPaths(u"engineerOfficeRoots"_s);
    const auto previous = QDir::searchPaths(u"engineerExtensions"_s);
    const auto restore = qScopeGuard([&] {
        QDir::setSearchPaths(u"engineerOfficeRoots"_s, old);
        QDir::setSearchPaths(u"engineerExtensions"_s, previous);
    });
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QDir legacy(dir.filePath(u"office/program"_s));
    QVERIFY(legacy.mkpath(u"."_s));
    for (const auto &name : { u"soffice.com"_s, u"soffice.bin"_s, u"mergedlo.dll"_s })
        QVERIFY(writeFile(legacy.filePath(name), "fixture"));
    QVERIFY(writeFile(dir.filePath(u"office/engineer-office.json"_s),
                      R"({"id":"engineer-office","version":"26.8.4","api":1,"arch":"x64"})"));
    QDir::setSearchPaths(u"engineerExtensions"_s, { dir.path() });
    QDir::setSearchPaths(u"engineerOfficeRoots"_s, { legacy.absolutePath() });
    QCOMPARE(extensionState(ExtensionKind::Office, dir.path()), ExtensionState::Legacy);
    QVERIFY(installedLibreOffice().isEmpty());
    QVERIFY(officeTools(DocumentKind::Text).isEmpty());
    QCOMPARE(setExtensionEnabled(ExtensionKind::Office, dir.path(), true), MaintenanceResult::Unsafe);
    QCOMPARE(uninstallExtension(ExtensionKind::Office, dir.path()), MaintenanceResult::Unsafe);
    QVERIFY(legacy.exists());
}

void DocumentTest::writer()
{
    if (officeTools(DocumentKind::Text).isEmpty())
        QSKIP("Enable local Office tests to test Writer.");
    QTemporaryDir dir;
    const auto text = u"Hello world\r\n简体中文测试"_s.toUtf8();
    const auto input = dir.filePath(u"文字 输入.TXT"_s);
    QVERIFY(writeFile(input, text));
    FileSource source;
    QCOMPARE(read(input, source), I::None);
    for (const auto target : { F::Docx, F::Odt, F::Rtf, F::Doc, F::Pdf }) {
        const auto doc = dir.filePath(u"result."_s + outputSuffix(target));
        QCOMPARE(convertDocument(source, target, doc, {}), E::None);
        FileSource intermediate;
        QCOMPARE(read(doc, intermediate), I::None);
        const auto out = doc + u".txt"_s;
        QCOMPARE(convertDocument(intermediate, F::Txt, out, {}), E::None);
        const auto body = contents(out);
        QVERIFY2(body.contains("Hello world"), qPrintable(doc));
        QVERIFY2(body.contains(u"简体中文测试"_s.toUtf8()), qPrintable(doc));
        if (target == F::Pdf)
            QCOMPARE(intermediate.pages, 1);
        if (target == F::Docx) {
            const auto fake = dir.filePath(u"fake.xlsx"_s);
            QVERIFY(QFile::copy(doc, fake));
            QCOMPARE(read(fake, intermediate), I::ContentMismatch);
        }
        if (target == F::Odt) {
            const auto docx = dir.filePath(u"from-odt.docx"_s);
            QCOMPARE(convertDocument(intermediate, F::Docx, docx, {}), E::None);
            QCOMPARE(read(docx, intermediate), I::None);
        }
    }
    QCOMPARE(contents(input), text);
    const auto utf16 = dir.filePath(u"utf16.txt"_s);
    QVERIFY(writeFile(utf16, QByteArray::fromHex("fffe610062006300")));
    QCOMPARE(read(utf16, source), I::None);
    const auto pdf = dir.filePath(u"utf16.pdf"_s);
    QCOMPARE(convertDocument(source, F::Pdf, pdf, {}), E::None);
    QCOMPARE(read(pdf, source), I::None);
    QCOMPARE(source.pages, 1);
}

void DocumentTest::spreadsheet()
{
    if (officeTools(DocumentKind::Spreadsheet).isEmpty())
        QSKIP("Enable local Office tests to test spreadsheets.");
    QTemporaryDir dir;
    const auto path = dir.filePath(u"测试 表格.csv"_s);
    QVERIFY(writeFile(path, u"Name,Value\r\n中文,42\r\nText,=1+2\r\n"_s.toUtf8()));
    FileSource source;
    QCOMPARE(read(path, source), I::None);
    for (const auto target : { F::Xlsx, F::Xls, F::Ods, F::Pdf }) {
        const auto doc = dir.filePath(u"table."_s + outputSuffix(target));
        QCOMPARE(convertDocument(source, target, doc, {}), E::None);
        FileSource intermediate;
        QCOMPARE(read(doc, intermediate), I::None);
        if (target == F::Pdf) {
            QVERIFY(intermediate.pages > 0);
            continue;
        }
        const auto csv = doc + u".csv"_s;
        QCOMPARE(convertDocument(intermediate, F::Csv, csv, {}), E::None);
        const auto data = contents(csv);
        QVERIFY2(data.contains(u"中文"_s.toUtf8()), qPrintable(doc));
        QVERIFY(data.contains("42"));
        QVERIFY2(data.contains("=1+2"), qPrintable(doc));
    }
}

void DocumentTest::slides()
{
    if (officeTools(DocumentKind::Presentation).isEmpty())
        QSKIP("Enable local Office tests to test slides.");
    QTemporaryDir dir;
    const auto path = dir.filePath(u"演示文稿.odp"_s);
    // A full ODP presentation exercises real master pages and layout.
    // The minimal hand-written packages above are for structural rejection tests.
    const auto fixture = QFINDTESTDATA("../fixtures/slide-rect.odp");
    QVERIFY(!fixture.isEmpty());
    QVERIFY(QFile::copy(fixture, path));
    FileSource source;
    QCOMPARE(read(path, source), I::None);
    for (const auto target : { F::Pptx, F::Ppt, F::Pdf }) {
        const auto doc = dir.filePath(u"slide."_s + outputSuffix(target));
        QCOMPARE(convertDocument(source, target, doc, {}), E::None);
        FileSource intermediate;
        QCOMPARE(read(doc, intermediate), I::None);
        if (target == F::Pdf) {
            QCOMPARE(intermediate.pages, 1);
            const auto txt = doc + u".txt"_s;
            QCOMPARE(convertDocument(intermediate, F::Txt, txt, {}), E::None);
            QVERIFY(contents(txt).contains("Slide content"));
        } else {
            const auto odp = doc + u".odp"_s;
            QCOMPARE(convertDocument(intermediate, F::Odp, odp, {}), E::None);
            QCOMPARE(read(odp, intermediate), I::None);
        }
    }
}

void DocumentTest::customShape()
{
    if (officeTools(DocumentKind::Presentation).isEmpty())
        QSKIP("Enable local Office tests.");
    // The same text inside a custom rectangle can make PowerPoint report a
    // successful open while exporting a blank slide. Never accept a blank PDF.
    QTemporaryDir dir;
    const auto original = QFINDTESTDATA("../fixtures/slide.odp");
    QVERIFY(!original.isEmpty());
    FileSource source;
    QCOMPARE(read(original, source), I::None);
    const auto output = dir.filePath(u"shape.pdf"_s);
    const auto error = convertDocument(source, F::Pdf, output, {});
    if (error == E::OfficeIncompatible) {
        QVERIFY(!toolAvailable(Tool::LibreOffice));
        QVERIFY(!QFile::exists(output));
        return;
    }
    QCOMPARE(error, E::None);
    QCOMPARE(read(output, source), I::None);
    const auto txt = dir.filePath(u"shape.txt"_s);
    QCOMPARE(convertDocument(source, F::Txt, txt, {}), E::None);
    QVERIFY(contents(txt).contains("Slide content"));
}

void DocumentTest::pdf()
{
    QTemporaryDir dir;
    const auto path = dir.filePath(u"blank.pdf"_s);
    QVERIFY(writeFile(path, blankPdf()));
    FileSource source;
    QCOMPARE(read(path, source), I::None);
    QCOMPARE(source.pages, 1);
    const auto output = dir.filePath(u"output.txt"_s);
    QCOMPARE(convertDocument(source, F::Txt, output, {}), E::NoText);
    QVERIFY(!QFileInfo::exists(output));
    QCOMPARE(convertDocument(source, F::Docx, output, {}), E::UnsupportedTarget);
}

void DocumentTest::badInput()
{
    QTemporaryDir dir;
    FileSource source;
    for (const auto &name :
         { "bad.rtf", "bad.xlsx", "bad.doc", "bad.pdf", "bad.pptx", "bad.ods" }) {
        const auto path = dir.filePath(QString::fromLatin1(name));
        QVERIFY(writeFile(path, "not a document"));
        QCOMPARE(read(path, source), I::ContentMismatch);
    }
    const auto binary = dir.filePath(u"binary.txt"_s);
    QVERIFY(writeFile(binary, QByteArray::fromHex("4d5a000005060768")));
    QCOMPARE(read(binary, source), I::InvalidText);
    const auto csv = dir.filePath(u"broken.csv"_s);
    QVERIFY(writeFile(csv, QByteArray::fromHex("616263c2")));
    QCOMPARE(read(csv, source), I::InvalidText);
    const auto macro = dir.filePath(u"macro.odp"_s);
    QVERIFY(presentation(macro, true));
    QCOMPARE(read(macro, source), I::UnsupportedDocument);
    const auto locked = dir.filePath(u"locked.odp"_s);
    QVERIFY(presentation(locked, false, true));
    QCOMPARE(read(locked, source), I::ProtectedDocument);
    const auto active = dir.filePath(u"active.rtf"_s);
    QVERIFY(writeFile(active, "{\\rtf1 {\\object embedded}}"));
    QCOMPARE(read(active, source), I::UnsupportedDocument);
}

QTEST_GUILESS_MAIN(DocumentTest)
#include "tst_Documents.moc"
