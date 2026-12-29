// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#include "DocumentEngine.h"

#include "OfficePackage.h"
#include "platform/OfficeTools.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStringDecoder>
#include <QTemporaryDir>
#include <QUrl>

using namespace Qt::StringLiterals;

namespace engineer {
namespace {
using F = FileFormat;
using I = ImportIssue;
using E = ConversionError;

constexpr qint64 documentLimit = 256 * 1024 * 1024;
constexpr qint64 textLimit = 32 * 1024 * 1024;

I readTextBytes(QFile &file, QByteArray &bytes)
{
    const auto size = file.size();
    if (size <= 0)
        return I::Corrupt;
    if (size > textLimit)
        return I::TooLarge;
    bytes = file.read(size + 1);
    if (file.error() != QFileDevice::NoError || bytes.size() != size || file.size() != size)
        return I::Corrupt;
    return I::None;
}

I readText(QFile &file, QByteArray *utf8 = nullptr)
{
    QByteArray bytes;
    if (const auto issue = readTextBytes(file, bytes); issue != I::None)
        return issue;
    const bool utf16 = bytes.startsWith("\xff\xfe") || bytes.startsWith("\xfe\xff");
    QStringDecoder decoder(utf16 ? QStringDecoder::Utf16 : QStringDecoder::Utf8,
                           QStringConverter::Flag::Stateless);
    const QString text = decoder(bytes);
    if (decoder.hasError() || text.isEmpty())
        return I::InvalidText;
    for (const auto c : text)
        if (c.unicode() < 32 && c != u'\n' && c != u'\r' && c != u'\t' && c != u'\f')
            return I::InvalidText;
    if (utf8)
        *utf8 = text.toUtf8();
    return I::None;
}

I inspectRtf(QFile &file)
{
    QByteArray data;
    if (const auto issue = readTextBytes(file, data); issue != I::None)
        return issue;
    data = std::move(data).toLower();
    if (!data.startsWith("{\\rtf") || !data.trimmed().endsWith('}'))
        return I::ContentMismatch;
    if (data.contains("\\object") || data.contains("\\objdata") || data.contains("includepicture")
        || data.contains("includetext") || data.contains("ddeauto"))
        return I::UnsupportedDocument;
    return I::None;
}

QString csvFilter()
{
    return u"Text - txt - csv (StarCalc):44,34,76,1,,0,true,false,true,false,false,0,false,true,false"_s;
}

QString inputFilter(F input)
{
    switch (input) {
    case F::Txt:
        return u"Text (encoded):UTF8"_s;
    case F::Csv:
        return csvFilter();
    case F::Rtf:
        return u"Rich Text Format"_s;
    default:
        return {};
    }
}

QString outputFilter(F input, F target)
{
    switch (target) {
    case F::Docx:
        return u"Office Open XML Text"_s;
    case F::Doc:
        return u"MS Word 97"_s;
    case F::Odt:
        return u"writer8"_s;
    case F::Rtf:
        return u"Rich Text Format"_s;
    case F::Txt:
        return u"Text (encoded):UTF8"_s;
    case F::Xlsx:
        return u"Calc Office Open XML"_s;
    case F::Xls:
        return u"MS Excel 97"_s;
    case F::Ods:
        return u"calc8"_s;
    case F::Csv:
        return csvFilter();
    case F::Pptx:
        return u"Impress Office Open XML"_s;
    case F::Ppt:
        return u"MS PowerPoint 97"_s;
    case F::Odp:
        return u"impress8"_s;
    case F::Pdf:
        switch (documentKind(input)) {
        case DocumentKind::Text:
            return u"writer_pdf_Export"_s;
        case DocumentKind::Spreadsheet:
            return u"calc_pdf_Export"_s;
        case DocumentKind::Presentation:
            return u"impress_pdf_Export"_s;
        default:
            return {};
        }
    default:
        return {};
    }
}

bool writeFile(const QString &path, const QByteArray &data)
{
    QFile f(path);
    return f.open(QIODevice::WriteOnly | QIODevice::NewOnly) && f.write(data) == data.size()
           && f.flush();
}

bool prepareProfile(const QDir &profile)
{
    const auto settings = R"xml(<?xml version="1.0" encoding="UTF-8"?>
<oor:items xmlns:oor="http://openoffice.org/2001/registry">
 <item oor:path="/org.openoffice.Office.Common/Security/Scripting">
  <prop oor:name="DisableMacrosExecution" oor:op="fuse"><value>true</value></prop>
  <prop oor:name="MacroSecurityLevel" oor:op="fuse"><value>3</value></prop>
  <prop oor:name="BlockUntrustedRefererLinks" oor:op="fuse"><value>true</value></prop>
 </item>
 <item oor:path="/org.openoffice.Office.Common/Misc">
  <prop oor:name="UseOpenCL" oor:op="fuse"><value>false</value></prop>
 </item>
</oor:items>)xml";
    return profile.mkpath(u"user"_s)
           && writeFile(profile.filePath(u"user/registrymodifications.xcu"_s), settings);
}

E savePrivateInput(const FileSource &source, const QString &path, const CancelCheck &canceled)
{
    // Keep the original file and its directory out of the office process. The
    // isolated copy is checked again, including when the source changed mid-job.
    QFile input(source.path);
    if (!input.open(QIODevice::ReadOnly) || input.size() != source.bytes)
        return E::SourceChanged;
    if (source.format == F::Txt || source.format == F::Csv) {
        QByteArray utf8;
        if (readText(input, &utf8) != I::None)
            return E::UnsupportedSource;
        return writeFile(path, utf8) ? E::None : E::Write;
    }
    QFile copy(path);
    if (!copy.open(QIODevice::WriteOnly | QIODevice::NewOnly))
        return E::Write;
    qint64 size = 0;
    while (!input.atEnd()) {
        if (canceled && canceled())
            return E::None;
        const auto block = input.read(1024 * 1024);
        if (block.isEmpty() || (size += block.size()) > source.bytes)
            return E::SourceChanged;
        if (copy.write(block) != block.size())
            return E::Write;
    }
    if (size != source.bytes || !copy.flush())
        return E::Write;
    copy.close();
    if (!copy.open(QIODevice::ReadOnly))
        return E::Write;
    auto local = source;
    local.path = path;
    const auto issue = inspectDocument(copy, local, canceled);
    if (issue == I::ProtectedDocument)
        return E::ProtectedDocument;
    return issue == I::None ? E::None : E::UnsupportedSource;
}

} // namespace

ImportIssue inspectDocument(QFile &file, FileSource &source, const CancelCheck &canceled)
{
    if (file.size() > documentLimit)
        return I::TooLarge;
    if (file.size() <= 0 || !file.seek(0))
        return I::Corrupt;
    switch (source.format) {
    case F::Txt:
    case F::Csv:
        return readText(file);
    case F::Rtf:
        return inspectRtf(file);
    case F::Pdf: {
        if (!file.peek(8).startsWith("%PDF-"))
            return I::ContentMismatch;
        const auto result = runTool(Tool::Pdf, { source.path }, 20000, canceled);
        if (result.exitCode == 3)
            return I::ProtectedDocument;
        if (result.status != ToolStatus::Ok)
            return result.exitCode == 1 ? I::Corrupt : probeFailure(result.status);
        source.pages = result.output.trimmed().toInt();
        return source.pages > 0 ? I::None : I::Corrupt;
    }
    default:
        return inspectOfficeContainer(file, source.format, canceled);
    }
}

ConversionError convertDocument(const FileSource &source, F target, const QString &output,
                                const CancelCheck &canceled, OfficeProvider *used)
{
    if (used)
        *used = OfficeProvider::None;
    if (categoryOf(source.format) != Category::Document
        || formatForPath(source.path) != source.format)
        return E::UnsupportedSource;
    if (!documentTargets(source.format).contains(target) || source.format == target)
        return E::UnsupportedTarget;
    const QFileInfo file(output);
    if (file.exists() || file.suffix() != outputSuffix(target))
        return E::Destination;
    if (source.format == F::Pdf) {
        const auto result = runTool(Tool::Pdf, { source.path, output }, 120000, canceled);
        switch (result.exitCode) {
        case 3:
            return E::ProtectedDocument;
        case 4:
            return E::NoText;
        case 5:
            return E::Write;
        default:
            return toolFailure(result.status);
        }
    }
    QTemporaryDir working(QDir::temp().filePath(u"engineer-office-XXXXXX"_s));
    if (!working.isValid())
        return E::Destination;
    const auto tools = officeTools(documentKind(source.format));
    if (tools.isEmpty())
        return E::OfficeUnavailable;
    const auto input = working.filePath(u"payload."_s + outputSuffix(source.format));
    const auto saved = savePrivateInput(source, input, canceled);
    if (saved != E::None || (canceled && canceled()))
        return saved;

    E failure = E::OfficeUnavailable;
    for (const auto tool : tools) {
        if (canceled && canceled())
            return E::None;
        // A failed converter may leave a partial output. Each retry gets its own
        // output and user profile so the next converter cannot publish that file.
        QTemporaryDir attempt(working.filePath(u"attempt-XXXXXX"_s));
        if (!attempt.isValid())
            return E::Destination;
        const auto generated = attempt.filePath(u"payload."_s + outputSuffix(target));
        ToolResult result;
        const bool microsoft = tool == Tool::MicrosoftOffice;
        if (microsoft) {
            result = runTool(tool, { input, generated }, 60000, canceled);
            if (result.exitCode == 3)
                return E::ProtectedDocument;
        } else {
            const auto filter = outputFilter(source.format, target);
            if (filter.isEmpty())
                return E::UnsupportedTarget;
            const QDir profile(attempt.filePath(u"profile"_s));
            if (!prepareProfile(profile))
                return E::Write;
            const auto profileUrl =
                QUrl::fromLocalFile(profile.absolutePath()).toString(QUrl::FullyEncoded);
            QStringList args{ u"-env:UserInstallation="_s + profileUrl,
                              u"--headless"_s,
                              u"--nologo"_s,
                              u"--nodefault"_s,
                              u"--norestore"_s,
                              u"--nofirststartwizard"_s };
            const auto load = inputFilter(source.format);
            if (!load.isEmpty())
                args << u"--infilter="_s + load;
            args << u"--convert-to"_s << outputSuffix(target) + u':' + filter << u"--outdir"_s
                 << attempt.path() << input;
            result = runTool(tool, args, 180000, canceled);
        }
        if (result.status == ToolStatus::Canceled || (canceled && canceled()))
            return E::None;
        if (result.status != ToolStatus::Ok) {
            failure = toolFailure(result.status);
            if (microsoft && result.exitCode == 4)
                failure = E::OfficeUnavailable;
            if (microsoft && (result.exitCode == 5 || result.exitCode == 6))
                failure = E::OfficeIncompatible;
            continue;
        }
        const QFileInfo ready(generated);
        QFile candidate(generated);
        FileSource converted;
        converted.path = generated;
        converted.format = target;
        if (!ready.isFile() || ready.isSymLink() || ready.size() <= 0
            || !candidate.open(QIODevice::ReadOnly)
            || inspectDocument(candidate, converted, canceled) != I::None) {
            failure = E::Validation;
            continue;
        }
        candidate.close();
        if (canceled && canceled())
            return E::None;
        if (!QFile::copy(generated, output))
            return E::Write;
        if (used)
            *used = microsoft ? OfficeProvider::Microsoft : OfficeProvider::LibreOffice;
        return E::None;
    }
    return canceled && canceled() ? E::None : failure;
}

} // namespace engineer
