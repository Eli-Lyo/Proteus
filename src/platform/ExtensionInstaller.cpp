// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#include "ExtensionInstaller.h"
#include "StudioLegacy.h"
#include "StudioLegacy101.h"
#include "StudioLegacy102.h"
#include "StudioLegacy103.h"
#include "StudioLegacy104.h"
#include "StudioLegacy105.h"
#include "StudioLegacy110.h"
#include "StudioPackage.h"

#include <QCryptographicHash>
#include <QDir>
#include <QDirListing>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QtEndian>

#include <miniz.h>
#include <qt_windows.h>

// Windows types must be declared before bcrypt.h.
#include <bcrypt.h>

using namespace Qt::StringLiterals;

namespace engineer {
namespace {

using Result = InstallResult;
struct Worker {
    const char *name;
    qint64 size;
    const char *digest;
};

struct Package {
    QByteArray prefix;
    QByteArray marker;
    QJsonObject expected;
    mz_uint payloadCount;
    quint64 payloadSize;
    QByteArrayView pathDigest;
    QByteArrayView payloadDigest;
    QList<Worker> binaries;
};

// A receipt binds the manifest, the entire payload and the launchable binaries.
// The first receipt is the current release. All older ones remain immutable.
const QList<Package> &packagesFor(ExtensionKind kind)
{
    const auto descriptor = [](ExtensionKind type, const char *version) {
        return QJsonObject{ { u"id"_s, u"engineer-"_s + extensionName(type) },
                            { u"version"_s, QString::fromLatin1(version) },
                            { u"api"_s, 1 },
                            { u"arch"_s, u"x64"_s } };
    };
    const auto package = [&](ExtensionKind type, const char *version, unsigned count, quint64 size, const char *paths,
                            const char *payload, const auto &binaries) {
        Package pkg{ "extensions/" + extensionName(type).toLatin1() + "/",
                     "engineer-" + extensionName(type).toLatin1() + ".json",
                     descriptor(type, version), count, size, paths, payload, {} };
        // Previous Studio versions remain identifiable for verified removal only.
        if (type == ExtensionKind::Studio && QByteArrayView(version) != studioPackage::version)
            return pkg;
        for (const auto &entry : binaries)
            pkg.binaries.append(Worker{ entry.name, entry.size, entry.digest });
        return pkg;
    };
    if (kind == ExtensionKind::Office) {
        static const QList<Package> office{
            // These historical receipts only allow removal of verified installations.
            { "extensions/office/", "engineer-office.json",
              descriptor(ExtensionKind::Office, "1.0.0"), 4, 119778,
              "6427b3750d32989ba355313d913e8724a8184a53d4560553da5c766fbc0fea39",
              "49a0373870302de7a07d3a21b63504d4870d1031a4cf32d788732a9096f32939", {} },
            { "extensions/office/", "engineer-office.json",
              descriptor(ExtensionKind::Office, "26.8.4"), 3755, 601643176,
              "93b4e758d5f2854f51c580ba098e7a4db915a4091e600b27f002f9a8d11f04ec",
              "53fb9766ef32622c49217ca0d0475ed29f79473deb9a545a1f133e9175e365a9", {} }
        };
        return office;
    }
    static const QList<Package> releases{
        package(ExtensionKind::Studio, studioPackage::version, studioPackage::count, studioPackage::size,
               studioPackage::paths, studioPackage::payload, studioPackage::binaries),
        package(ExtensionKind::Studio, studioLegacy110::version, studioLegacy110::count, studioLegacy110::size,
               studioLegacy110::paths, studioLegacy110::payload, studioLegacy110::binaries),
        package(ExtensionKind::Studio, studioLegacy105::version, studioLegacy105::count, studioLegacy105::size,
               studioLegacy105::paths, studioLegacy105::payload, studioLegacy105::binaries),
        package(ExtensionKind::Studio, studioLegacy104::version, studioLegacy104::count, studioLegacy104::size,
               studioLegacy104::paths, studioLegacy104::payload, studioLegacy104::binaries),
        package(ExtensionKind::Studio, studioLegacy103::version, studioLegacy103::count, studioLegacy103::size,
               studioLegacy103::paths, studioLegacy103::payload, studioLegacy103::binaries),
        package(ExtensionKind::Studio, studioLegacy102::version, studioLegacy102::count, studioLegacy102::size,
               studioLegacy102::paths, studioLegacy102::payload, studioLegacy102::binaries),
        package(ExtensionKind::Studio, studioLegacy101::version, studioLegacy101::count, studioLegacy101::size,
               studioLegacy101::paths, studioLegacy101::payload, studioLegacy101::binaries),
        package(ExtensionKind::Studio, studioLegacy::version, studioLegacy::count, studioLegacy::size,
               studioLegacy::paths, studioLegacy::payload, studioLegacy::binaries)
    };
    return releases;
}

const Package *receipt(ExtensionKind kind, const QString &version)
{
    for (const auto &pkg : packagesFor(kind))
        if (pkg.expected.value(u"version"_s) == version)
            return &pkg;
    return nullptr;
}

struct Entry {
    mz_uint index;
    quint64 size;
};
using Entries = QMap<QByteArray, Entry>;

size_t readAt(void *opaque, mz_uint64 offset, void *dest, size_t count)
{
    auto &file = *static_cast<QFile *>(opaque);
    if (offset > mz_uint64(file.size()) || count > mz_uint64(file.size()) - offset
        || !file.seek(qint64(offset)))
        return 0;
    return size_t(qMax<qint64>(0, file.read(static_cast<char *>(dest), qint64(count))));
}

// Limit miniz's index allocation before opening the archive. The official package
// has no ZIP64 locator, spanning, archive comment or separate directory entries.
bool validDirectory(ExtensionKind kind, QFile &file)
{
    const auto size = file.size();
    if (size < 42 || size > 650 * 1024 * 1024 || !file.seek(size - 42))
        return false;
    const auto tail = file.read(42);
    if (tail.size() != 42 || tail.startsWith("PK\006\007"))
        return false;
    const char *end = tail.constData() + 20;
    const auto directorySize = qFromLittleEndian<quint32>(end + 12);
    const auto count = qFromLittleEndian<quint16>(end + 10);
    if (qFromLittleEndian<quint32>(end) != 0x06054b50 || qFromLittleEndian<quint32>(end + 4)
        || qFromLittleEndian<quint16>(end + 8) != count || directorySize > 4 * 1024 * 1024
        || qFromLittleEndian<quint32>(end + 16) != size - 22 - directorySize
        || qFromLittleEndian<quint16>(end + 20))
        return false;
    for (const auto &pkg : packagesFor(kind))
        if (!pkg.binaries.isEmpty() && count == pkg.payloadCount + 1)
            return true;
    return false;
}

bool readMarker(const Package &pkg, mz_zip_archive &zip, const mz_zip_archive_file_stat &stat,
                QByteArray &json)
{
    if (!json.isEmpty() || !stat.m_uncomp_size || stat.m_uncomp_size > 4096
        || stat.m_comp_size > 8192)
        return false;
    json.resize(qsizetype(stat.m_uncomp_size));
    if (!mz_zip_reader_extract_to_mem(&zip, stat.m_file_index, json.data(), size_t(json.size()), 0))
        return false;
    return QJsonDocument::fromJson(json).object() == pkg.expected;
}

bool readIndex(const Package &pkg, mz_zip_archive &zip, Entries &files, QByteArray &json,
               const CancelCheck &canceled, bool verifyHeaders = true)
{
    quint64 total = 0;
    for (mz_uint i = 0; i < mz_zip_reader_get_num_files(&zip); ++i) {
        mz_zip_archive_file_stat stat{};
        if ((canceled && canceled()) || !mz_zip_reader_file_stat(&zip, i, &stat)
            || stat.m_is_directory || stat.m_is_encrypted || !stat.m_is_supported
            || stat.m_uncomp_size > 160 * 1024 * 1024
            || (verifyHeaders && !mz_zip_validate_file(&zip, i, MZ_ZIP_FLAG_VALIDATE_HEADERS_ONLY)))
            return false;
        const auto type = (stat.m_external_attr >> 16) & 0170000;
        if ((type && type != 0100000)
            || (stat.m_external_attr & 0x400)) // Unix links, reparse points
            return false;
        const QByteArray name(stat.m_filename);
        if (mz_zip_reader_get_filename(&zip, i, nullptr, 0) != name.size() + 1
            || !name.startsWith(pkg.prefix) || name.contains('\n'))
            return false;
        const auto path = name.sliced(pkg.prefix.size());
        if (path == pkg.marker) {
            if (!readMarker(pkg, zip, stat, json))
                return false;
        } else {
            if (files.contains(path) || stat.m_uncomp_size > pkg.payloadSize - total)
                return false;
            total += stat.m_uncomp_size;
            files.insert(path, { i, stat.m_uncomp_size });
        }
    }
    if (json.isEmpty() || total != pkg.payloadSize || files.size() != pkg.payloadCount)
        return false;
    // Match the entire allowlist of byte-sorted ASCII paths before using any name
    // on disk. No path normalization, case folding or filesystem aliasing is allowed.
    QCryptographicHash names(QCryptographicHash::Sha256);
    for (auto it = files.cbegin(); it != files.cend(); ++it)
        names.addData(it.key() + '\n');
    return names.result().toHex() == pkg.pathDigest;
}

const Package *matchIndex(ExtensionKind kind, mz_zip_archive &zip, Entries &files, QByteArray &json,
                          const CancelCheck &canceled, bool verifyHeaders = true)
{
    for (const auto &pkg : packagesFor(kind)) {
        if (pkg.binaries.isEmpty() || mz_zip_reader_get_num_files(&zip) != pkg.payloadCount + 1)
            continue;
        if (readIndex(pkg, zip, files, json, canceled, verifyHeaders))
            return &pkg;
        if (canceled && canceled())
            break;
        files.clear();
        json.clear();
    }
    return nullptr;
}

struct Output {
    QFile &file;
    const CancelCheck &canceled;
    quint64 size;
    QCryptographicHash digest{ QCryptographicHash::Sha256 };
    Result failure = Result::InvalidPackage;
};

size_t writeChunk(void *opaque, mz_uint64 offset, const void *data, size_t count)
{
    auto &out = *static_cast<Output *>(opaque);
    if (out.canceled && out.canceled()) {
        out.failure = Result::Canceled;
        return 0;
    }
    if (offset > out.size || count > out.size - offset)
        return 0;
    const QByteArrayView chunk(static_cast<const char *>(data), qsizetype(count));
    if (out.file.write(chunk.data(), chunk.size()) != chunk.size()) {
        out.failure = Result::WriteError;
        return 0;
    }
    out.digest.addData(chunk);
    return count;
}

Result extract(const Package &pkg, mz_zip_archive &zip, const Entries &files, const QDir &stage,
               const CancelCheck &canceled, const ProgressCallback &progress)
{
    quint64 done = 0;
    int last = 0;
    QCryptographicHash payload(QCryptographicHash::Sha256);
    for (auto it = files.cbegin(); it != files.cend(); ++it) {
        if (canceled && canceled())
            return Result::Canceled;
        QFile file(stage.filePath(QString::fromLatin1(it.key())));
        if (!QDir().mkpath(QFileInfo(file).path())
            || !file.open(QIODevice::WriteOnly | QIODevice::NewOnly))
            return Result::WriteError;
        Output out{ file, canceled, it->size };
        if (!mz_zip_reader_extract_to_callback(&zip, it->index, writeChunk, &out, 0)
            || quint64(file.pos()) != it->size)
            return out.failure;
        if (!file.flush())
            return Result::WriteError;
        // One sha256sum line per file, in the same byte order used for pkg.pathDigest.
        payload.addData(out.digest.result().toHex() + "  " + it.key() + '\n');
        done += it->size;
        const int percent = int(done * 99 / pkg.payloadSize);
        if (progress && percent > last) {
            progress(percent);
            last = percent;
        }
    }
    return payload.result().toHex() == pkg.payloadDigest ? Result::Installed
                                                         : Result::InvalidPackage;
}

} // namespace

std::optional<ExtensionKind> packageKind(const QString &path)
{
    // Read only the bounded central directory and marker for the confirmation dialog.
    // Never trust the selected filename or extract payloads while previewing a drop.
    QFile file(path);
    if (!QFileInfo(file).isFile() || !file.open(QIODevice::ReadOnly))
        return {};
    constexpr auto kind = ExtensionKind::Studio;
    if (!validDirectory(kind, file))
        return {};
    mz_zip_archive zip{};
    zip.m_pRead = readAt;
    zip.m_pIO_opaque = &file;
    if (!mz_zip_reader_init(&zip, mz_uint64(file.size()),
                            MZ_ZIP_FLAG_DO_NOT_SORT_CENTRAL_DIRECTORY))
        return {};
    const auto cleanup = qScopeGuard([&] { mz_zip_reader_end(&zip); });
    Entries files;
    QByteArray json;
    if (matchIndex(kind, zip, files, json, {}, false))
        return kind;
    return {};
}

QString extensionName(ExtensionKind kind)
{
    return kind == ExtensionKind::Office ? u"office"_s : u"studio"_s;
}

QString extensionVersion(ExtensionKind kind)
{
    return packagesFor(kind).first().expected.value(u"version"_s).toString();
}

// Validate freshly read bytes on every launch. Use the system SHA-256
// implementation for large shared codecs, also in a debug build.
static bool matchesBinary(const QString &path, const Worker &entry)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() != entry.size)
        return false;
    BCRYPT_HASH_HANDLE hash = nullptr;
    if (BCryptCreateHash(BCRYPT_SHA256_ALG_HANDLE, &hash, nullptr, 0, nullptr, 0, 0) != 0)
        return false;
    const auto cleanup = qScopeGuard([&] { BCryptDestroyHash(hash); });
    QByteArray buffer(qMin<qint64>(256 * 1024, entry.size), Qt::Uninitialized);
    qint64 remaining = entry.size;
    while (remaining > 0) {
        const auto n = file.read(buffer.data(), qMin<qint64>(remaining, buffer.size()));
        if (n <= 0
            || BCryptHashData(hash, reinterpret_cast<PUCHAR>(buffer.data()), ULONG(n), 0) != 0)
            return false;
        remaining -= n;
    }
    QByteArray digest(32, Qt::Uninitialized);
    return file.atEnd()
           && BCryptFinishHash(hash, reinterpret_cast<PUCHAR>(digest.data()), 32, 0) == 0
           && digest.toHex() == entry.digest;
}

static bool checkPackage(ExtensionKind kind, const QString &folder, bool verifyContents, const QString &worker,
                        QString *installedVersion = nullptr)
{
    const QDir dir(folder);
    const QFileInfo base(folder);
    if (!base.isDir() || base.isSymLink() || base.isJunction())
        return false;
    QFile marker(dir.filePath(QString::fromLatin1(packagesFor(kind).first().marker)));
    if (!marker.open(QIODevice::ReadOnly) || marker.size() > 4096)
        return false;
    const auto descriptor = QJsonDocument::fromJson(marker.readAll()).object();
    const auto version = descriptor.value(u"version"_s).toString();
    const auto *pkg = receipt(kind, version);
    if (!pkg || descriptor != pkg->expected || pkg->binaries.isEmpty())
        return false;
    if (installedVersion)
        *installedVersion = version;
    // Installation verifies the complete archive. On a worker launch check all
    // file sizes and re-hash the worker and its private runtime dependencies.
    // Subtitle, font and color jobs never load the media DLLs.
    const bool media = worker == u"ffmpeg.exe" || worker == u"ffprobe.exe";
    bool found = worker.isEmpty();
    for (const auto &entry : pkg->binaries) {
        const auto name = QString::fromLatin1(entry.name);
        const QFileInfo file(dir, name);
        if (!file.isFile() || file.isSymLink() || file.size() != entry.size)
            return false;
        found |= worker == name;
        const bool dependency = name == u"libraw.dll" ? worker == u"engineer_pro_imaging.exe"
                                                      : media && name.endsWith(u".dll");
        if (verifyContents && (worker.isEmpty() || worker == name || dependency)
            && !matchesBinary(file.filePath(), entry))
            return false;
    }
    return found;
}

bool validInstallation(ExtensionKind kind, const QString &folder, bool verifyContents,
                       QString *installedVersion)
{
    return checkPackage(kind, folder, verifyContents, {}, installedVersion);
}

bool validStudioWorker(const QString &folder, const QString &worker)
{
    return !worker.isEmpty() && checkPackage(ExtensionKind::Studio, folder, true, worker);
}

namespace {

QString nativePath(const QString &path)
{
    const auto native = QDir::toNativeSeparators(QDir::cleanPath(path));
    if (native.startsWith(u"\\\\?\\"))
        return native;
    if (native.startsWith(u"\\\\"))
        return u"\\\\?\\UNC\\"_s + native.mid(2);
    return u"\\\\?\\"_s + native;
}

bool occupied(const QString &path)
{
    return GetFileAttributesW(nativePath(path).toStdWString().c_str()) != INVALID_FILE_ATTRIBUTES;
}

bool normal(const QString &path, bool directory)
{
    const auto flags = GetFileAttributesW(nativePath(path).toStdWString().c_str());
    return flags != INVALID_FILE_ATTRIBUTES && !(flags & FILE_ATTRIBUTE_REPARSE_POINT)
           && bool(flags & FILE_ATTRIBUTE_DIRECTORY) == directory;
}

QString folderName(ExtensionKind kind, bool enabled)
{
    return extensionName(kind) + (enabled ? QString{} : u".disabled"_s);
}

QString retiredOffice(const QString &folder)
{
    const QDir dir(folder);
    QFile marker(dir.filePath(u"engineer-office.json"_s));
    if (!marker.open(QIODevice::ReadOnly) || marker.size() > 4096)
        return {};
    const auto json = QJsonDocument::fromJson(marker.readAll()).object();
    const auto version = json.value(u"version"_s).toString();
    const auto *pkg = receipt(ExtensionKind::Office, version);
    if (!pkg || json != pkg->expected)
        return {};
    if (version == u"1.0.0") {
        if (!normal(dir.filePath(u"engineer_office.exe"_s), false)
            || !normal(dir.filePath(u"OfficeFilters.json"_s), false))
            return {};
    } else {
        if (!normal(dir.filePath(u"program"_s), true))
            return {};
        for (const auto &name : { u"soffice.com"_s, u"soffice.bin"_s, u"mergedlo.dll"_s }) {
            if (!normal(dir.filePath(u"program/"_s + name), false))
                return {};
        }
    }
    // The complete inventory and file digests are checked again before removal.
    return version;
}

} // namespace

ExtensionState extensionState(ExtensionKind kind, const QString &extensionsDir, QString *version)
{
    using S = ExtensionState;
    if (version)
        version->clear();
    if (!QDir::isAbsolutePath(extensionsDir))
        return S::Invalid;
    if (!occupied(extensionsDir))
        return S::NotInstalled;
    if (!normal(extensionsDir, true))
        return S::Invalid;
    const QDir root(extensionsDir);
    const auto active = root.filePath(folderName(kind, true));
    const auto inactive = root.filePath(folderName(kind, false));
    const bool enabled = occupied(active);
    if (enabled == occupied(inactive))
        return enabled ? S::Invalid : S::NotInstalled;
    const auto &folder = enabled ? active : inactive;
    if (!normal(folder, true)
        || !normal(QDir(folder).filePath(QString::fromLatin1(packagesFor(kind).first().marker)),
                   false))
        return S::Invalid;
    if (kind == ExtensionKind::Office) {
        const auto retired = retiredOffice(folder);
        if (retired.isEmpty())
            return S::Invalid;
        if (version)
            *version = retired;
        return S::Legacy;
    }
    if (!validInstallation(kind, folder, false, version)) {
        QFile marker(QDir(folder).filePath(u"engineer-studio.json"_s));
        if (!marker.open(QIODevice::ReadOnly) || marker.size() > 4096)
            return S::Invalid;
        const auto json = QJsonDocument::fromJson(marker.readAll()).object();
        const auto old = json.value(u"version"_s).toString();
        const auto *pkg = receipt(kind, old);
        if (!pkg || !pkg->binaries.isEmpty() || pkg->expected != json)
            return S::Invalid;
        if (version)
            *version = old;
        return S::Legacy;
    }
    return enabled ? S::Enabled : S::Disabled;
}

namespace {

// Keep the exact objects that passed inspection open until the operation commits.
// Never recursively remove a directory just because it contains a matching marker.
struct InstalledTree {
    const Package &pkg;
    bool removing;
    QList<HANDLE> handles;
    QMap<QByteArray, HANDLE> files;
    quint64 total = 0;
    bool markerFound = false;
    bool accessFailed = false;

    ~InstalledTree()
    {
        while (!handles.isEmpty())
            CloseHandle(handles.takeLast());
    }

    bool open(const QString &path, const QByteArray &relative = {}, int depth = 0)
    {
        if (depth > 10 || relative.size() > 256 || handles.size() > 3 * pkg.payloadCount)
            return false;
        const auto handle = CreateFileW(
            nativePath(path).toStdWString().c_str(), GENERIC_READ | (removing ? DELETE : 0),
            FILE_SHARE_READ, nullptr, OPEN_EXISTING,
            FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        if (handle == INVALID_HANDLE_VALUE) {
            accessFailed = true;
            return false;
        }
        handles.append(handle);
        BY_HANDLE_FILE_INFORMATION info{};
        if (!GetFileInformationByHandle(handle, &info)
            || (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT))
            return false;
        if (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            bool nonempty = false;
            using Flag = QDirListing::IteratorFlag;
            for (const auto &item :
                 QDirListing(path, Flag::IncludeHidden | Flag::IncludeBrokenSymlinks)) {
                const auto name = item.fileName().toUtf8();
                if (!open(item.filePath(), relative.isEmpty() ? name : relative + '/' + name,
                          depth + 1))
                    return false;
                nonempty = true;
            }
            return nonempty;
        }
        if (!depth || info.nNumberOfLinks != 1 || info.nFileSizeHigh
            || (removing && (info.dwFileAttributes & FILE_ATTRIBUTE_READONLY)))
            return false;
        if (relative == pkg.marker) {
            if (!info.nFileSizeLow || info.nFileSizeLow > 4096)
                return false;
            QByteArray json(info.nFileSizeLow, Qt::Uninitialized);
            DWORD read = 0;
            markerFound = ReadFile(handle, json.data(), info.nFileSizeLow, &read, nullptr)
                          && read == info.nFileSizeLow
                          && QJsonDocument::fromJson(json).object() == pkg.expected;
            return markerFound;
        }
        total += info.nFileSizeLow;
        if (total > pkg.payloadSize || files.size() >= pkg.payloadCount)
            return false;
        files.insert(relative, handle);
        return true;
    }

    bool verified() const
    {
        if (!markerFound || total != pkg.payloadSize || files.size() != pkg.payloadCount)
            return false;
        QCryptographicHash names(QCryptographicHash::Sha256);
        for (auto it = files.cbegin(); it != files.cend(); ++it)
            names.addData(it.key() + '\n');
        if (names.result().toHex() != pkg.pathDigest)
            return false;
        QByteArray buffer(256 * 1024, Qt::Uninitialized);
        QCryptographicHash payload(QCryptographicHash::Sha256);
        for (auto it = files.cbegin(); it != files.cend(); ++it) {
            QCryptographicHash digest(QCryptographicHash::Sha256);
            DWORD bytes = 0;
            do {
                if (!ReadFile(it.value(), buffer.data(), DWORD(buffer.size()), &bytes, nullptr))
                    return false;
                digest.addData(QByteArrayView(buffer.constData(), bytes));
            } while (bytes);
            payload.addData(digest.result().toHex() + "  " + it.key() + '\n');
        }
        return payload.result().toHex() == pkg.payloadDigest;
    }

    bool remove()
    {
        // Children precede parents. A new, unrecognized file will prevent an
        // empty-directory deletion and can never become part of the removal.
        FILE_DISPOSITION_INFO disposition{ TRUE };
        while (!handles.isEmpty()) {
            if (!SetFileInformationByHandle(handles.last(), FileDispositionInfo, &disposition,
                                            sizeof(disposition)))
                return false;
            CloseHandle(handles.takeLast());
        }
        return true;
    }
};

MaintenanceResult maintain(ExtensionKind kind, const QString &root, std::optional<bool> enabled)
{
    using S = ExtensionState;
    using R = MaintenanceResult;
    QString version;
    const auto state = extensionState(kind, root, &version);
    if (state != S::Enabled && state != S::Disabled && !(state == S::Legacy && !enabled))
        return R::Unsafe;
    if (enabled && *enabled == (state == S::Enabled))
        return R::Success;
    const QDir dir(root);
    const bool active = state == S::Enabled
                        || (state == S::Legacy && occupied(dir.filePath(folderName(kind, true))));
    const auto folder = dir.filePath(folderName(kind, active));
    const auto *pkg = receipt(kind, version);
    if (!pkg)
        return R::Unsafe;
    {
        InstalledTree tree{ *pkg, !enabled };
        if (!tree.open(folder) || !tree.verified())
            return tree.accessFailed ? R::Failed : R::Unsafe;
        if (!enabled)
            return tree.remove() ? R::Success : R::Failed;
    }
    const auto target = dir.filePath(folderName(kind, *enabled));
    return QDir().rename(folder, target) ? R::Success : R::Failed;
}

} // namespace

MaintenanceResult setExtensionEnabled(ExtensionKind kind, const QString &extensionsDir,
                                      bool enabled)
{
    return maintain(kind, extensionsDir, enabled);
}

MaintenanceResult uninstallExtension(ExtensionKind kind, const QString &extensionsDir)
{
    return maintain(kind, extensionsDir, std::nullopt);
}

InstallResult installExtension(ExtensionKind kind, const QString &zipFile,
                               const QString &extensionsDir, const CancelCheck &canceled,
                               const ProgressCallback &progress)
{
    if (canceled && canceled())
        return Result::Canceled;
    const auto folder = extensionName(kind);
    const QDir root(extensionsDir);
    const QFileInfo target(root.filePath(folder));
    if (!QDir::isAbsolutePath(extensionsDir)
        || (occupied(extensionsDir) && !normal(extensionsDir, true)))
        return Result::WriteError;
    const auto disabled = root.filePath(folderName(kind, false));
    if (occupied(target.filePath()) || occupied(disabled))
        return Result::AlreadyInstalled;
    if (kind != ExtensionKind::Studio)
        return Result::InvalidPackage;
    if (progress)
        progress(0);
    QFile file(zipFile);
    mz_zip_archive zip{};
    zip.m_pRead = readAt;
    zip.m_pIO_opaque = &file;
    if (!file.open(QIODevice::ReadOnly) || !validDirectory(kind, file)
        || !mz_zip_reader_init(&zip, mz_uint64(file.size()),
                               MZ_ZIP_FLAG_DO_NOT_SORT_CENTRAL_DIRECTORY))
        return Result::InvalidPackage;
    const auto cleanup = qScopeGuard([&] { mz_zip_reader_end(&zip); });
    Entries files;
    QByteArray json;
    const auto *pkg = matchIndex(kind, zip, files, json, canceled);
    if (!pkg)
        return canceled && canceled() ? Result::Canceled : Result::InvalidPackage;

    if (!root.mkpath(u"."_s))
        return Result::WriteError;
    QTemporaryDir scratch(root.filePath(u"."_s + folder + u"-XXXXXX"_s));
    if (!scratch.isValid())
        return Result::WriteError;
    const QDir stage(scratch.filePath(folder));
    const auto result = extract(*pkg, zip, files, stage, canceled, progress);
    if (result != Result::Installed)
        return result;
    QFile descriptor(stage.filePath(QString::fromLatin1(pkg->marker)));
    if (!descriptor.open(QIODevice::WriteOnly | QIODevice::NewOnly)
        || descriptor.write(json) != json.size() || !descriptor.flush())
        return Result::WriteError;
    descriptor.close();
    if (canceled && canceled())
        return Result::Canceled;
    // Same-volume directory rename is the sole publish step. Never replace an
    // existing installation, including one that appeared during extraction.
    if (occupied(disabled))
        return Result::AlreadyInstalled;
    if (!QDir().rename(stage.absolutePath(), target.absoluteFilePath()))
        return QFileInfo::exists(target.filePath()) ? Result::AlreadyInstalled : Result::WriteError;
    if (progress)
        progress(100);
    return Result::Installed;
}

} // namespace engineer
