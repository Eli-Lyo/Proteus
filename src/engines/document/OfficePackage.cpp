// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#include "OfficePackage.h"

#include <QDir>
#include <QFile>
#include <QScopeGuard>
#include <QXmlStreamReader>
#include <QtEndian>

#include <qt_windows.h>

#include <miniz.h>
#include <objbase.h>

using namespace Qt::StringLiterals;

namespace engineer {
namespace {

using F = FileFormat;
using I = ImportIssue;

struct Package {
    QByteArray part;
    QString type;
    QString root;
    bool odf = false;
};

Package expectedPackage(F format)
{
    switch (format) {
    case F::Docx:
        return {
            "word/document.xml",
            u"application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml"_s,
            u"document"_s
        };
    case F::Xlsx:
        return { "xl/workbook.xml",
                 u"application/vnd.openxmlformats-officedocument.spreadsheetml.sheet.main+xml"_s,
                 u"workbook"_s };
    case F::Pptx:
        return {
            "ppt/presentation.xml",
            u"application/vnd.openxmlformats-officedocument.presentationml.presentation.main+xml"_s,
            u"presentation"_s
        };
    case F::Odt:
        return { "content.xml", u"application/vnd.oasis.opendocument.text"_s, u"text"_s, true };
    case F::Ods:
        return { "content.xml", u"application/vnd.oasis.opendocument.spreadsheet"_s,
                 u"spreadsheet"_s, true };
    case F::Odp:
        return { "content.xml", u"application/vnd.oasis.opendocument.presentation"_s,
                 u"presentation"_s, true };
    default:
        return {};
    }
}

size_t readAt(void *opaque, mz_uint64 offset, void *dest, size_t count)
{
    auto *file = static_cast<QFile *>(opaque);
    if (offset > mz_uint64(file->size()) || count > mz_uint64(file->size()) - offset
        || !file->seek(qint64(offset)))
        return 0;
    return size_t(qMax<qint64>(0, file->read(static_cast<char *>(dest), qint64(count))));
}

// Read the central directory size before miniz allocates its index. Normal office
// packages do not need multi-disk archives or a ZIP64 central directory.
I checkDirectory(QFile &file)
{
    if (!file.seek(qMax<qint64>(0, file.size() - 65557)))
        return I::Unreadable;
    const auto tail = file.read(65557);
    const auto i = tail.lastIndexOf("PK\005\006");
    if (i < 0 || tail.size() - i < 22)
        return I::Corrupt;
    const char *p = tail.constData() + i;
    if (qFromLittleEndian<quint32>(p + 4) != 0)
        return I::UnsupportedDocument;
    if (qFromLittleEndian<quint16>(p + 10) > 10000
        || qFromLittleEndian<quint32>(p + 12) > 8 * 1024 * 1024)
        return I::TooLarge;
    return I::None;
}

I checkXml(const QByteArray &name, const QByteArray &data, const Package &expected,
           const CancelCheck &canceled)
{
    QXmlStreamReader xml(data);
    xml.setEntityExpansionLimit(1024);
    bool found = false;
    int depth = 0, tokens = 0;
    while (!xml.atEnd()) {
        const auto token = xml.readNext();
        if (++tokens % 4096 == 0 && canceled && canceled())
            return I::Canceled;
        if (token == QXmlStreamReader::DTD || token == QXmlStreamReader::EntityReference)
            return I::UnsupportedDocument;
        if (token == QXmlStreamReader::EndElement)
            --depth;
        if (token != QXmlStreamReader::StartElement)
            continue;
        if (++depth > 256)
            return I::TooLarge;
        const auto tag = xml.name();
        if (name == "[Content_Types].xml" && tag == u"Override") {
            const auto attributes = xml.attributes();
            const auto type = attributes.value(u"ContentType"_s);
            if (type.contains(u"macroEnabled", Qt::CaseInsensitive))
                return I::UnsupportedDocument;
            if (attributes.value(u"PartName"_s) == u"/"_s + QString::fromLatin1(expected.part)
                && type == expected.type)
                found = true;
        } else if (name.endsWith(".rels") && tag == u"Relationship") {
            const auto a = xml.attributes();
            // A clickable link is not a linked document, template, or image.
            if (a.value(u"TargetMode"_s).compare(u"External", Qt::CaseInsensitive) == 0
                && !a.value(u"Type"_s).endsWith(u"/hyperlink"))
                return I::UnsupportedDocument;
        } else if (name == "META-INF/manifest.xml" && tag == u"encryption-data") {
            return I::ProtectedDocument;
        } else if (name == expected.part) {
            if (expected.odf) {
                if (depth == 1 && tag != u"document-content")
                    return I::ContentMismatch;
                if (depth == 3 && tag == expected.root)
                    found = true;
                if (tag == u"event-listener" || tag == u"script" || tag == u"dde-source")
                    return I::UnsupportedDocument;
                if (tag == u"image" || tag == u"object" || tag == u"section-source") {
                    for (const auto &a : xml.attributes())
                        if (a.name() == u"href"
                            && (a.value().contains(u':') || a.value().startsWith(u"/")
                                || a.value().startsWith(u"../")))
                            return I::UnsupportedDocument;
                }
            } else if (depth == 1 && tag == expected.root) {
                found = true;
            }
        }
    }
    if (xml.hasError())
        return I::Corrupt;
    if ((name == expected.part || name == "[Content_Types].xml") && !found)
        return I::ContentMismatch;
    return I::None;
}

I inspectPackage(QFile &file, F format, const CancelCheck &canceled)
{
    const auto expected = expectedPackage(format);
    if (expected.part.isEmpty() || !file.peek(4).startsWith("PK\003\004"))
        return I::ContentMismatch;
    const auto valid = checkDirectory(file);
    if (valid != I::None)
        return valid;

    mz_zip_archive archive{};
    archive.m_pRead = readAt;
    archive.m_pIO_opaque = &file;
    if (!mz_zip_reader_init(&archive, mz_uint64(file.size()),
                            MZ_ZIP_FLAG_DO_NOT_SORT_CENTRAL_DIRECTORY))
        return I::Corrupt;
    const auto cleanup = qScopeGuard([&] { mz_zip_reader_end(&archive); });
    const auto count = mz_zip_reader_get_num_files(&archive);
    if (count > 10000)
        return I::TooLarge;

    mz_uint64 total = 0;
    QSet<QByteArray> names;
    for (mz_uint i = 0; i < count; ++i) {
        if (canceled && canceled())
            return I::Canceled;
        mz_zip_archive_file_stat entry{};
        if (!mz_zip_reader_file_stat(&archive, i, &entry))
            return I::Corrupt;
        if (entry.m_is_encrypted)
            return I::ProtectedDocument;
        if (!entry.m_is_supported)
            return I::UnsupportedDocument;
        if (entry.m_uncomp_size > 256 * 1024 * 1024
            || (total += entry.m_uncomp_size) > 512 * 1024 * 1024)
            return I::TooLarge;
        const QByteArray name(entry.m_filename);
        const auto lower = name.toLower();
        if (name.isEmpty()
            || mz_zip_reader_get_filename(&archive, i, nullptr, 0) != mz_uint(name.size() + 1)
            || name.startsWith('/') || name.contains('\\') || name.contains(':')
            || name.split('/').contains("..") || names.contains(name))
            return I::Corrupt;
        names.insert(name);
        if (lower.endsWith("vbaproject.bin") || lower.startsWith("scripts/")
            || lower.startsWith("basic/") || lower.contains("/activex/")
            || lower.startsWith("xl/externallinks/"))
            return I::UnsupportedDocument;
        if (name != expected.part && name != "[Content_Types].xml" && !name.endsWith(".rels")
            && name != "mimetype" && name != "META-INF/manifest.xml")
            continue;
        if (entry.m_uncomp_size > 64 * 1024 * 1024)
            return I::TooLarge;
        QByteArray data(qsizetype(entry.m_uncomp_size), Qt::Uninitialized);
        if (!mz_zip_reader_extract_to_mem(&archive, i, data.data(), size_t(data.size()), 0))
            return I::Corrupt;
        if (name == "mimetype") {
            if (!expected.odf || data.trimmed() != expected.type.toUtf8())
                return I::ContentMismatch;
            continue;
        }
        const I issue = checkXml(name, data, expected, canceled);
        if (issue != I::None)
            return issue;
    }
    if (!names.contains(expected.part)
        || (expected.odf ? (!names.contains("mimetype") || !names.contains("META-INF/manifest.xml"))
                         : !names.contains("[Content_Types].xml")))
        return I::ContentMismatch;
    return I::None;
}

I inspectLegacy(QFile &file, F format)
{
    // Read only the structured storage directory. No Office automation or OLE activation.
    IStorage *storage = nullptr;
    const auto path = QDir::toNativeSeparators(file.fileName());
    if (FAILED(StgOpenStorage(reinterpret_cast<const wchar_t *>(path.utf16()), nullptr,
                              STGM_READ | STGM_SHARE_DENY_WRITE, nullptr, 0, &storage)))
        return I::Corrupt;
    const auto close = qScopeGuard([&] { storage->Release(); });
    IEnumSTATSTG *entries = nullptr;
    if (FAILED(storage->EnumElements(0, nullptr, 0, &entries)))
        return I::Corrupt;
    const auto freeEntries = qScopeGuard([&] { entries->Release(); });
    bool matched = false;
    for (int i = 0; i < 4096; ++i) {
        STATSTG entry{};
        const auto status = entries->Next(1, &entry, nullptr);
        if (status == S_FALSE)
            return matched ? I::None : I::ContentMismatch;
        if (status != S_OK)
            return I::Corrupt;
        const auto name = QString::fromWCharArray(entry.pwcsName).toLower();
        CoTaskMemFree(entry.pwcsName);
        if (name == u"encryptedpackage" || name == u"encryptioninfo")
            return I::ProtectedDocument;
        if (name.contains(u"vba") || name == u"macros")
            return I::UnsupportedDocument;
        if (entry.type == STGTY_STREAM && entry.cbSize.QuadPart > 0)
            matched |= (format == F::Doc && name == u"worddocument")
                       || (format == F::Xls && (name == u"workbook" || name == u"book"))
                       || (format == F::Ppt && name == u"powerpoint document");
    }
    return I::TooLarge;
}

} // namespace

ImportIssue inspectOfficeContainer(QFile &file, FileFormat format, const CancelCheck &canceled)
{
    if (file.peek(8) == QByteArray::fromHex("d0cf11e0a1b11ae1"))
        return inspectLegacy(file, format);
    return inspectPackage(file, format, canceled);
}

} // namespace engineer
