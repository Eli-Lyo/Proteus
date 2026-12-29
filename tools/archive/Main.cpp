// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#include "engines/archive/Protocol.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QSet>
#include <qt_windows.h>

#include <archive.h>
#include <archive_entry.h>

#include <clocale>
#include <cstdio>
#include <memory>
#include <new>

using namespace Qt::StringLiterals;
using namespace engineer::archiveTool;

namespace {

using Reader = std::unique_ptr<archive, decltype(&archive_read_free)>;
using Writer = std::unique_ptr<archive, decltype(&archive_write_free)>;
using Entry = std::unique_ptr<archive_entry, decltype(&archive_entry_free)>;

bool isStream(const QString &type)
{
    return type == "gz"_L1 || type == "xz"_L1;
}

bool supported(const QString &type)
{
    return type == "zip"_L1 || type == "7z"_L1 || type == "rar"_L1 || type == "tar"_L1
           || type == "tar.gz"_L1 || type == "tar.xz"_L1 || isStream(type);
}

int filter(const QString &type)
{
    if (type == "gz"_L1 || type == "tar.gz"_L1)
        return ARCHIVE_FILTER_GZIP;
    if (type == "xz"_L1 || type == "tar.xz"_L1)
        return ARCHIVE_FILTER_XZ;
    return ARCHIVE_FILTER_NONE;
}

bool configureReader(archive *reader, const QString &type)
{
    // Register only built-in codecs for the declared type. Never ask
    // libarchive to find a decompressor executable via the environment.
    if (filter(type) == ARCHIVE_FILTER_GZIP
        && archive_read_support_filter_gzip(reader) != ARCHIVE_OK)
        return false;
    if (filter(type) == ARCHIVE_FILTER_XZ && archive_read_support_filter_xz(reader) != ARCHIVE_OK)
        return false;
    if (type == "zip"_L1)
        return archive_read_support_format_zip_seekable(reader) == ARCHIVE_OK;
    if (type == "7z"_L1)
        return archive_read_support_format_7zip(reader) == ARCHIVE_OK;
    if (type == "rar"_L1)
        return archive_read_support_format_rar(reader) == ARCHIVE_OK
               && archive_read_support_format_rar5(reader) == ARCHIVE_OK;
    if (isStream(type))
        return archive_read_support_format_raw(reader) == ARCHIVE_OK
               && archive_read_support_format_empty(reader) == ARCHIVE_OK;
    return type.startsWith("tar"_L1) && archive_read_support_format_tar(reader) == ARCHIVE_OK;
}

bool configureWriter(archive *writer, const QString &type)
{
    if (archive_write_set_bytes_per_block(writer, 0) != ARCHIVE_OK)
        return false;
    if (filter(type) == ARCHIVE_FILTER_GZIP && archive_write_add_filter_gzip(writer) != ARCHIVE_OK)
        return false;
    if (filter(type) == ARCHIVE_FILTER_XZ && archive_write_add_filter_xz(writer) != ARCHIVE_OK)
        return false;
    if (type == "zip"_L1)
        return archive_write_set_format_zip(writer) == ARCHIVE_OK
               && archive_write_set_format_option(writer, "zip", "hdrcharset", "UTF-8")
                      == ARCHIVE_OK;
    if (type == "7z"_L1)
        return archive_write_set_format_7zip(writer) == ARCHIVE_OK;
    if (isStream(type))
        return archive_write_set_format_raw(writer) == ARCHIVE_OK;
    return type.startsWith("tar"_L1)
           && archive_write_set_format_pax_restricted(writer) == ARCHIVE_OK;
}

bool componentAllowed(const QString &part)
{
    if (part.isEmpty() || part.size() > 255 || part.endsWith(u'.') || part.endsWith(u' '))
        return false;
    for (QChar c : part) {
        if (c.unicode() < 32 || u"<>:\"|?*"_s.contains(c))
            return false;
    }
    const auto base = part.section(u'.', 0, 0).trimmed().toUpper();
    if (base == "AUX"_L1 || base == "PRN"_L1 || base == "NUL"_L1 || base == "CON"_L1
        || base == "CONIN$"_L1 || base == "CONOUT$"_L1)
        return false;
    return !(base.size() == 4 && (base.startsWith("COM"_L1) || base.startsWith("LPT"_L1))
             && u"0123456789¹²³"_s.contains(base.back()));
}

struct Member {
    QString name;
    bool directory = false;
    qint64 size = 0;
    qint64 modified = 0;
    QByteArray digest;
};

struct Contents {
    QMap<QString, Member> members;
    QMap<QString, QString> folders;
    qint64 bytes = 0;
    int count = 0;

    QString single() const
    {
        if (members.size() != 1)
            return {};
        const auto &item = members.first();
        return !item.directory && !item.name.contains(u'/') ? item.name : QString();
    }

    Error add(Member &item, archive_entry *entry, const QString &streamName)
    {
        if (++count > maxEntries)
            return Error::Limit;
        const auto type = archive_entry_filetype(entry);
        if ((type != AE_IFDIR && type != AE_IFREG) || archive_entry_is_encrypted(entry)
            || archive_entry_symlink(entry) || archive_entry_hardlink(entry)
            || archive_entry_symlink_w(entry) || archive_entry_hardlink_w(entry)
            || archive_entry_sparse_count(entry))
            return Error::Unsupported;
        item.directory = type == AE_IFDIR;
        const auto *path = archive_entry_pathname_w(entry);
        if (!path)
            return Error::Unsupported;
        item.name = QString::fromWCharArray(path);
        if (!streamName.isEmpty() && item.name == "data"_L1)
            item.name = streamName;
        item.name.replace(u'\\', u'/');
        if (item.name.size() > 2048 || item.name.startsWith(u'/'))
            return Error::Unsupported;
        if (item.directory && item.name.endsWith(u'/'))
            item.name.chop(1);
        while (item.name.startsWith("./"_L1))
            item.name.remove(0, 2);
        if (item.directory && item.name == "."_L1)
            item.name.clear();
        if (item.directory && item.name.isEmpty())
            return Error::None; // A conventional "./" archive root.
        const auto parts = item.name.split(u'/');
        if (parts.size() > 64)
            return Error::Limit;
        QString name, key;
        for (int i = 0; i < parts.size(); ++i) {
            const auto &part = parts.at(i);
            if (!componentAllowed(part))
                return Error::Unsupported;
            if (i)
                name += u'/';
            name += part;
            key = name.normalized(QString::NormalizationForm_C).toCaseFolded();
            const bool folder = i + 1 < parts.size() || item.directory;
            const auto existing = members.constFind(key);
            if (existing != members.cend() && (!existing->directory || i + 1 == parts.size()))
                return Error::Unsupported;
            const auto old = folders.constFind(key);
            if (old != folders.cend() && (!folder || *old != name))
                return Error::Unsupported;
            if (folder) {
                folders.insert(key, name);
                if (folders.size() > maxEntries)
                    return Error::Limit;
            }
        }
        item.modified = archive_entry_mtime(entry);
        item.size = archive_entry_size_is_set(entry) ? archive_entry_size(entry) : -1;
        if (item.directory && item.size < 0)
            item.size = 0;
        if ((item.directory && item.size) || (item.size < 0 && streamName.isEmpty()))
            return Error::Unsupported;
        if (item.size > maxExpanded - bytes)
            return Error::Limit;
        members.insert(key, item);
        return Error::None;
    }
};

bool cleanDirectory(const QString &path)
{
    const auto native = QDir::toNativeSeparators(path);
    const auto attr = GetFileAttributesW(reinterpret_cast<const wchar_t *>(native.utf16()));
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY)
           && !(attr & FILE_ATTRIBUTE_REPARSE_POINT);
}

// Create directories individually in a new private tree. Archive names never
// reach archive_write_disk and a file is never opened in overwrite mode.
bool makeDirectories(const QString &root, const Member &item, QSet<QString> &known)
{
    QString path = root;
    if (!cleanDirectory(path))
        return false;
    const auto parts = item.name.split(u'/');
    const auto count = item.directory ? parts.size() : parts.size() - 1;
    for (int i = 0; i < count; ++i) {
        path += u'/' + parts.at(i);
        if (!known.contains(path)) {
            if (!QDir().mkdir(path))
                return false;
            known.insert(path);
        }
        if (!cleanDirectory(path))
            return false;
    }
    return true;
}

la_ssize_t writeBlock(archive *, void *context, const void *data, size_t n)
{
    auto *file = static_cast<QFile *>(context);
    if (n > size_t(maxEncoded - file->pos()))
        return -1;
    const auto written = file->write(static_cast<const char *>(data), qint64(n));
    return written == qint64(n) ? la_ssize_t(written) : -1;
}

struct Destination {
    QString root;
    QSet<QString> directories;
    QFile file;
    Writer writer{ nullptr, archive_write_free };

    Error open(const QString &path, const QString &type)
    {
        const QFileInfo info(path);
        if (!info.isAbsolute() || info.exists() || info.isSymLink()
            || !cleanDirectory(info.absolutePath()))
            return Error::Write;
        if (type == "extract"_L1) {
            root = path;
            if (!QDir().mkdir(root) || !cleanDirectory(root))
                return Error::Write;
        } else {
            writer.reset(archive_write_new());
            if (!writer || !configureWriter(writer.get(), type))
                return Error::Unsupported;
            file.setFileName(path);
            if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly)
                || archive_write_open(writer.get(), &file, nullptr, writeBlock, nullptr)
                       != ARCHIVE_OK)
                return Error::Write;
        }
        return Error::None;
    }

    Error header(const Member &item)
    {
        if (!writer) {
            if (!makeDirectories(root, item, directories))
                return Error::Write;
            if (!item.directory) {
                file.setFileName(root + u'/' + item.name);
                if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly))
                    return Error::Write;
            }
            return Error::None;
        }
        // Rebuild only regular files and folders from sanitized names. No ACLs,
        // ownership, reparse points, inherited device flags or alternate streams.
        Entry entry(archive_entry_new(), archive_entry_free);
        if (!entry)
            return Error::Limit;
        const auto name = item.name.toStdWString();
        archive_entry_copy_pathname_w(entry.get(), name.c_str());
        archive_entry_set_filetype(entry.get(), item.directory ? AE_IFDIR : AE_IFREG);
        archive_entry_set_perm(entry.get(), item.directory ? 0755 : 0644);
        archive_entry_set_mtime(entry.get(), item.modified, 0);
        archive_entry_set_size(entry.get(), item.size);
        if (archive_write_header(writer.get(), entry.get()) != ARCHIVE_OK)
            return Error::Write;
        return Error::None;
    }

    bool append(const char *bytes, qint64 n)
    {
        if (writer)
            return archive_write_data(writer.get(), bytes, size_t(n)) == n;
        return file.write(bytes, n) == n;
    }

    Error finish(const Member &item)
    {
        if (writer)
            return archive_write_finish_entry(writer.get()) == ARCHIVE_OK ? Error::None
                                                                          : Error::Write;
        if (item.directory)
            return Error::None;
        if (!file.flush())
            return Error::Write;
        file.close();
        QFile saved(file.fileName());
        QCryptographicHash hash(QCryptographicHash::Sha256);
        if (QFileInfo(saved).isSymLink() || !saved.open(QIODevice::ReadOnly)
            || saved.size() != item.size || !hash.addData(&saved) || hash.result() != item.digest)
            return Error::Verify;
        return Error::None;
    }

    Error close()
    {
        if (writer) {
            if (archive_write_close(writer.get()) != ARCHIVE_OK || !file.flush()
                || file.size() <= 0)
                return Error::Write;
            file.close();
        }
        return Error::None;
    }
};

enum class Mode { Probe, Convert, Verify };

Error scan(const QString &path, const QString &type, Contents &contents, Mode mode,
           Destination *dest = nullptr, qint64 streamSize = -1)
{
    QFileInfo info(path);
    if (!info.isAbsolute() || !info.isFile() || !info.isReadable())
        return Error::Read;
    if (info.size() <= 0)
        return Error::Corrupt;
    if (info.size() > maxEncoded)
        return Error::Limit;
    Reader reader(archive_read_new(), archive_read_free);
    auto *r = reader.get();
    if (!r || !configureReader(r, type))
        return Error::Unsupported;
    if (archive_read_open_filename_w(r, path.toStdWString().c_str(), 65536) != ARCHIVE_OK)
        return Error::Mismatch;
    const int expected = filter(type);
    if (archive_filter_count(r) != (expected == ARCHIVE_FILTER_NONE ? 1 : 2)
        || archive_filter_code(r, 0) != expected)
        return Error::Mismatch;

    QString streamName;
    if (isStream(type)) {
        streamName = info.completeBaseName();
        if (streamName.isEmpty())
            streamName = u"data"_s;
    }
    QByteArray buffer(128 * 1024, Qt::Uninitialized);
    int reported = 1;
    archive_entry *entry = nullptr;
    for (;;) {
        const int status = archive_read_next_header(r, &entry);
        if (status == ARCHIVE_EOF) {
            // A valid GZIP or XZ stream can represent a zero-byte file. The
            // raw reader only claims non-empty data, so model this as one file.
            if (isStream(type) && archive_format(r) == ARCHIVE_FORMAT_EMPTY) {
                if (!componentAllowed(streamName))
                    return Error::Unsupported;
                Member empty;
                empty.name = streamName;
                empty.digest =
                    QCryptographicHash::hash(QByteArrayView(), QCryptographicHash::Sha256);
                if (dest) {
                    if (const auto error = dest->header(empty); error != Error::None)
                        return error;
                    if (const auto error = dest->finish(empty); error != Error::None)
                        return error;
                }
                contents.members.insert(
                    streamName.normalized(QString::NormalizationForm_C).toCaseFolded(), empty);
            }
            break;
        }
        if (status != ARCHIVE_OK || !entry)
            return Error::Corrupt;
        Member item;
        if (const auto error = contents.add(item, entry, streamName); error != Error::None)
            return error;
        if (item.name.isEmpty())
            continue;
        if (item.size < 0 && streamSize >= 0) {
            if (streamSize > maxExpanded - contents.bytes)
                return Error::Limit;
            item.size = streamSize;
        }
        if (mode == Mode::Probe && item.size >= 0 && type != "rar"_L1) {
            if (archive_read_data_skip(r) != ARCHIVE_OK)
                return Error::Corrupt;
            contents.bytes += item.size;
            continue;
        }
        if (dest) {
            if (item.size < 0)
                return Error::Corrupt;
            if (const auto error = dest->header(item); error != Error::None)
                return error;
        }
        QCryptographicHash hash(QCryptographicHash::Sha256);
        qint64 total = 0;
        while (true) {
            const auto n = archive_read_data(r, buffer.data(), size_t(buffer.size()));
            if (!n)
                break;
            if (n < 0 || (item.size >= 0 && n > item.size - total))
                return Error::Corrupt;
            if (n > maxExpanded - contents.bytes)
                return Error::Limit;
            contents.bytes += n;
            total += n;
            if (dest && streamSize > 0) {
                const int percent = int(qMin<qint64>(90, contents.bytes * 90 / streamSize));
                if (percent > reported) {
                    std::printf("progress=%d\n", percent);
                    std::fflush(stdout);
                    reported = percent;
                }
            }
            if (mode != Mode::Probe)
                hash.addData(QByteArrayView(buffer.constData(), n));
            if (dest && !dest->append(buffer.constData(), n))
                return Error::Write;
        }
        if (item.size >= 0 && total != item.size)
            return Error::Corrupt;
        item.size = total;
        item.digest = hash.result();
        if (dest) {
            if (const auto error = dest->finish(item); error != Error::None)
                return error;
        }
        contents.members.insert(item.name.normalized(QString::NormalizationForm_C).toCaseFolded(),
                                item);
    }
    if (archive_read_has_encrypted_entries(r) > 0)
        return Error::Unsupported;
    if (archive_read_close(r) != ARCHIVE_OK || (isStream(type) && contents.single().isEmpty()))
        return Error::Corrupt;
    return Error::None;
}

bool matches(const Contents &source, const Contents &result, bool stream)
{
    if (source.bytes != result.bytes || source.members.size() != result.members.size())
        return false;
    if (stream)
        return !result.single().isEmpty()
               && result.members.first().digest == source.members.first().digest;
    for (auto i = source.members.cbegin(); i != source.members.cend(); ++i) {
        const auto other = result.members.constFind(i.key());
        if (other == result.members.cend() || i->directory != other->directory
            || i->name != other->name || i->size != other->size || i->digest != other->digest)
            return false;
    }
    return true;
}

Error run(const QStringList &args)
{
    const bool probe = args.size() == 4 && args.at(1) == "--probe"_L1;
    if (!probe && (args.size() != 6 || args.at(1) != "--convert"_L1))
        return Error::Unsupported;
    const auto &path = args.at(2), &type = args.at(3);
    if (!supported(type))
        return Error::Unsupported;
    Contents list;
    if (const auto error = scan(path, type, list, Mode::Probe); error != Error::None)
        return error;
    if (probe) {
        QJsonObject object{ { u"entries"_s, int(list.members.size()) },
                            { u"single"_s, list.single() } };
        const auto bytes = QJsonDocument(object).toJson(QJsonDocument::Compact);
        std::fwrite(bytes.constData(), 1, size_t(bytes.size()), stdout);
        return Error::None;
    }
    const auto &out = args.at(4), &stage = args.at(5);
    const bool extract = out == "extract"_L1;
    if ((!extract && !supported(out)) || out == "rar"_L1 || out == type
        || (isStream(out) && list.single().isEmpty()))
        return Error::Unsupported;
    Destination dest;
    if (const auto error = dest.open(stage, out); error != Error::None)
        return error;
    Contents source;
    if (const auto error = scan(path, type, source, Mode::Convert, &dest, list.bytes);
        error != Error::None)
        return error;
    if (source.bytes != list.bytes || source.members.size() != list.members.size())
        return Error::Verify;
    if (const auto error = dest.close(); error != Error::None)
        return error;
    if (!extract) {
        Contents result;
        if (scan(stage, out, result, Mode::Verify) != Error::None
            || !matches(source, result, isStream(out)))
            return Error::Verify;
    }
    std::puts("verified");
    return Error::None;
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    std::setlocale(LC_CTYPE, ".UTF-8");
    try {
        return int(run(app.arguments()));
    } catch (const std::bad_alloc &) {
        return int(Error::Limit);
    }
}
