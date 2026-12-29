#include "platform/ExtensionInstaller.h"

#include <QDir>
#include <QFile>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTest>

#include <miniz.h>

using namespace engineer;
using namespace Qt::StringLiterals;

namespace {

// Use the expected count so malformed entries reach the ZIP validation code.
bool invalidArchive(const QString &path, const QByteArray &name)
{
    mz_zip_archive zip{};
    if (!mz_zip_writer_init_heap(&zip, 0, 4096))
        return false;
    const auto cleanup = qScopeGuard([&] { mz_zip_writer_end(&zip); });
    const QByteArray marker = R"({"id":"engineer-studio","version":"1.0.5","api":1,"arch":"x64"})";
    if (!mz_zip_writer_add_mem(&zip, "extensions/studio/engineer-studio.json", marker.data(),
                               size_t(marker.size()), 0)
        || !mz_zip_writer_add_mem(&zip, name.constData(), "bad", 3, 0))
        return false;
    for (int i = 0; i < 64; ++i) {
        const auto entry = "extensions/studio/f" + QByteArray::number(i);
        if (!mz_zip_writer_add_mem(&zip, entry.constData(), "x", 1, 0))
            return false;
    }
    void *data = nullptr;
    size_t size = 0;
    if (!mz_zip_writer_finalize_heap_archive(&zip, &data, &size))
        return false;
    const auto free = qScopeGuard([&] { mz_free(data); });
    QFile file(path);
    return file.open(QIODevice::WriteOnly)
           && file.write(static_cast<const char *>(data), qint64(size)) == qint64(size);
}

} // namespace

class OfficeInstallerTest : public QObject {
    Q_OBJECT
private slots:
    void rejectInvalidPackages();
    void preserveExistingDirectory();
    void retiredPackages();
    void manageStudio();
    void managePreviousStudio_data();
    void managePreviousStudio();
};

void OfficeInstallerTest::rejectInvalidPackages()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto zip = dir.filePath(u"package.zip"_s);
    const auto root = dir.filePath(u"extensions"_s);
    QCOMPARE(installExtension(ExtensionKind::Studio, zip, root, [] { return true; }),
             InstallResult::Canceled);
    QFile empty(zip);
    QVERIFY(empty.open(QIODevice::WriteOnly));
    empty.close();
    QVERIFY(!packageKind(zip));
    QCOMPARE(installExtension(ExtensionKind::Studio, zip, root), InstallResult::InvalidPackage);
    for (const auto *name : { "extensions/studio/../../escape", "extensions/studio/f0",
                              "extensions/studio/program/soffice.exe" }) {
        QVERIFY(invalidArchive(zip, name));
        QVERIFY(!packageKind(zip));
        QCOMPARE(installExtension(ExtensionKind::Studio, zip, root), InstallResult::InvalidPackage);
        QVERIFY(!QFile::exists(dir.filePath(u"escape"_s)));
        QVERIFY(!QDir(root).exists());
    }
}

void OfficeInstallerTest::preserveExistingDirectory()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(QDir(dir.path()).mkdir(u"office"_s));
    QFile existing(dir.filePath(u"office/keep.txt"_s));
    QVERIFY(existing.open(QIODevice::WriteOnly));
    QCOMPARE(existing.write("keep"), 4);
    existing.close();
    QCOMPARE(installExtension(ExtensionKind::Office, u"missing.zip"_s, dir.path()),
             InstallResult::AlreadyInstalled);
    QCOMPARE(extensionState(ExtensionKind::Office, dir.path()), ExtensionState::Invalid);
    QCOMPARE(uninstallExtension(ExtensionKind::Office, dir.path()), MaintenanceResult::Unsafe);
    QCOMPARE(setExtensionEnabled(ExtensionKind::Office, dir.path(), false),
             MaintenanceResult::Unsafe);
    QVERIFY(existing.open(QIODevice::ReadOnly));
    QCOMPARE(existing.readAll(), QByteArray("keep"));
}

void OfficeInstallerTest::retiredPackages()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto root = dir.filePath(u"测试 extensions"_s);
    const auto kind = ExtensionKind::Office;
    for (const auto *key : { "ENGINEER_OFFICE_TEST_ZIP", "ENGINEER_LEGACY_OFFICE_ZIP" }) {
        const auto path = qEnvironmentVariable(key);
        if (path.isEmpty())
            continue;
        QVERIFY(QFileInfo(path).isFile());
        QVERIFY(!packageKind(path));
        QCOMPARE(installExtension(kind, path, root), InstallResult::InvalidPackage);
        QVERIFY(!QDir(root).exists());
    }

    // Recreate the five known files of an existing RC4 installation in isolation.
    const auto zip = qEnvironmentVariable("ENGINEER_OFFICE_TEST_ZIP");
    if (zip.isEmpty())
        return;
    QFile input(zip);
    QVERIFY(input.open(QIODevice::ReadOnly) && input.size() < 1024 * 1024);
    const auto bytes = input.readAll();
    mz_zip_archive archive{};
    QVERIFY(mz_zip_reader_init_mem(&archive, bytes.constData(), size_t(bytes.size()), 0));
    const auto cleanup = qScopeGuard([&] { mz_zip_reader_end(&archive); });
    QDir base(root);
    QVERIFY(base.mkpath(u"office/notices"_s));
    for (const auto *file : { "engineer-office.json", "engineer_office.exe", "OfficeFilters.json",
                              "notices/AUTHORS.md", "notices/LICENSE" }) {
        const auto entry = QByteArray("extensions/office/") + file;
        mz_zip_archive_file_stat stat{};
        const int index = mz_zip_reader_locate_file(&archive, entry.constData(), nullptr, 0);
        QVERIFY(index >= 0 && mz_zip_reader_file_stat(&archive, mz_uint(index), &stat));
        QVERIFY(stat.m_uncomp_size < 1024 * 1024);
        QByteArray data(qsizetype(stat.m_uncomp_size), Qt::Uninitialized);
        QVERIFY(mz_zip_reader_extract_to_mem(&archive, mz_uint(index), data.data(), size_t(data.size()), 0));
        QFile out(base.filePath(u"office/"_s + QString::fromLatin1(file)));
        QVERIFY(out.open(QIODevice::WriteOnly) && out.write(data) == data.size());
    }
    QString version;
    QCOMPARE(extensionState(kind, root, &version), ExtensionState::Legacy);
    QCOMPARE(version, u"1.0.0"_s);
    QVERIFY(!validInstallation(kind, base.filePath(u"office"_s), true));
    QCOMPARE(setExtensionEnabled(kind, root, false), MaintenanceResult::Unsafe);
    QVERIFY(base.rename(u"office"_s, u"office.disabled"_s));
    QCOMPARE(extensionState(kind, root), ExtensionState::Legacy);
    QCOMPARE(setExtensionEnabled(kind, root, true), MaintenanceResult::Unsafe);
    QFile keep(base.filePath(u"office.disabled/user.txt"_s));
    QVERIFY(keep.open(QIODevice::WriteOnly));
    keep.close();
    QCOMPARE(uninstallExtension(kind, root), MaintenanceResult::Unsafe);
    QVERIFY(keep.exists() && keep.remove());
    QCOMPARE(uninstallExtension(kind, root), MaintenanceResult::Success);
    QCOMPARE(extensionState(kind, root), ExtensionState::NotInstalled);
}

void OfficeInstallerTest::manageStudio()
{
    const QString zip = qEnvironmentVariable("ENGINEER_STUDIO_TEST_ZIP");
    if (zip.isEmpty())
        QSKIP("Supply Studio to exercise offline maintenance.");
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto root = dir.filePath(u"extensions"_s);
    const auto prex = dir.filePath(u"misleading-office.PREX"_s);
    const auto kind = ExtensionKind::Studio;
    using S = ExtensionState;
    using R = MaintenanceResult;
    const auto other = qEnvironmentVariable("ENGINEER_UNTRUSTED_STUDIO_ZIP");
    if (!other.isEmpty()) {
        QVERIFY(QFileInfo(other).isFile());
        QCOMPARE(installExtension(kind, other, root), InstallResult::InvalidPackage);
        QVERIFY(!QFileInfo::exists(QDir(root).filePath(u"studio"_s)));
    }
    QVERIFY(QFile::copy(zip, prex));
    QVERIFY(packageKind(prex) == kind);
    QCOMPARE(installExtension(kind, prex, root), InstallResult::Installed);
    QString version;
    QCOMPARE(extensionState(kind, root, &version), S::Enabled);
    QCOMPARE(version, extensionVersion(kind));
    const auto active = QDir(root).filePath(u"studio"_s);
    const auto disabled = QDir(root).filePath(u"studio.disabled"_s);
    QVERIFY(QDir().mkdir(disabled));
    QCOMPARE(extensionState(kind, root), S::Invalid);
    QCOMPARE(setExtensionEnabled(kind, root, false), R::Unsafe);
    QCOMPARE(uninstallExtension(kind, root), R::Unsafe);
    QVERIFY(QDir().rmdir(disabled));

    QFile extra(QDir(active).filePath(u"personal.txt"_s));
    QVERIFY(extra.open(QIODevice::WriteOnly));
    QCOMPARE(extra.write("keep"), 4);
    extra.close();
    QCOMPARE(uninstallExtension(kind, root), R::Unsafe);
    QVERIFY(extra.exists());
    QVERIFY(extra.remove());
    const auto nested = QDir(active).filePath(u"user-data"_s);
    QVERIFY(QDir().mkdir(nested));
    QCOMPARE(uninstallExtension(kind, root), R::Unsafe);
    QVERIFY(QDir().rmdir(nested));

    const auto exe = QDir(active).filePath(u"engineer_subtitle.exe"_s);
    QFile binary(exe);
    QVERIFY(binary.open(QIODevice::ReadWrite));
    const auto first = binary.read(1);
    QVERIFY(binary.seek(0));
    QCOMPARE(binary.write(QByteArray(1, char(first[0] ^ 1))), 1);
    binary.close();
    QCOMPARE(uninstallExtension(kind, root), R::Unsafe);
    QVERIFY(binary.open(QIODevice::ReadWrite));
    QCOMPARE(binary.write(first), 1);
    binary.close();

    QCOMPARE(setExtensionEnabled(kind, root, false), R::Success);
    QCOMPARE(extensionState(kind, root), S::Disabled);
    QVERIFY(!QFileInfo::exists(active));
    QCOMPARE(installExtension(kind, prex, root), InstallResult::AlreadyInstalled);
    QCOMPARE(setExtensionEnabled(kind, root, true), R::Success);
    QCOMPARE(extensionState(kind, root), S::Enabled);
    QCOMPARE(uninstallExtension(kind, root), R::Success);
    QCOMPARE(extensionState(kind, root), S::NotInstalled);
    QVERIFY(QFileInfo::exists(prex));
}

void OfficeInstallerTest::managePreviousStudio_data()
{
    QTest::addColumn<QString>("archive");
    QTest::addColumn<QString>("expected");
    QTest::newRow("1.0.0") << qEnvironmentVariable("ENGINEER_LEGACY_STUDIO_ZIP") << u"1.0.0"_s;
    QTest::newRow("1.0.1") << qEnvironmentVariable("ENGINEER_STUDIO_101_ZIP") << u"1.0.1"_s;
    QTest::newRow("1.0.2") << qEnvironmentVariable("ENGINEER_STUDIO_102_ZIP") << u"1.0.2"_s;
    QTest::newRow("1.0.3") << qEnvironmentVariable("ENGINEER_STUDIO_103_ZIP") << u"1.0.3"_s;
    QTest::newRow("1.0.4") << qEnvironmentVariable("ENGINEER_STUDIO_104_ZIP") << u"1.0.4"_s;
    QTest::newRow("1.0.5") << qEnvironmentVariable("ENGINEER_STUDIO_105_ZIP") << u"1.0.5"_s;
    QTest::newRow("1.1.0") << qEnvironmentVariable("ENGINEER_STUDIO_110_ZIP") << u"1.1.0"_s;
}

void OfficeInstallerTest::managePreviousStudio()
{
    QFETCH(QString, archive);
    QFETCH(QString, expected);
    if (archive.isEmpty())
        QSKIP("Supply the previous Studio package for this version.");
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto root = dir.filePath(u"扩展 previous"_s);
    const auto kind = ExtensionKind::Studio;
    using S = ExtensionState;
    using R = MaintenanceResult;
    QVERIFY(!packageKind(archive));
    QCOMPARE(installExtension(kind, archive, root), InstallResult::InvalidPackage);
    QVERIFY(!QDir(root).exists());
    QFile file(archive);
    QVERIFY(file.open(QIODevice::ReadOnly) && file.size() < 128 * 1024 * 1024);
    const auto bytes = file.readAll();
    mz_zip_archive zip{};
    QVERIFY(mz_zip_reader_init_mem(&zip, bytes.constData(), size_t(bytes.size()), 0));
    const auto cleanup = qScopeGuard([&] { mz_zip_reader_end(&zip); });
    QDir base(root);
    for (mz_uint n = 0; n < mz_zip_reader_get_num_files(&zip); ++n) {
        mz_zip_archive_file_stat stat{};
        QVERIFY(mz_zip_reader_file_stat(&zip, n, &stat));
        const auto name = QString::fromUtf8(stat.m_filename);
        QVERIFY(name.startsWith(u"extensions/studio/") && !name.contains(u"..")
                && !name.contains(u'\\') && !name.contains(u':'));
        const auto path = base.filePath(name.mid(11));
        QVERIFY(base.mkpath(QFileInfo(path).absolutePath()));
        QVERIFY(stat.m_uncomp_size < 96 * 1024 * 1024);
        QByteArray data(qsizetype(stat.m_uncomp_size), Qt::Uninitialized);
        QVERIFY(mz_zip_reader_extract_to_mem(&zip, n, data.data(), size_t(data.size()), 0));
        QFile out(path);
        QVERIFY(out.open(QIODevice::WriteOnly | QIODevice::NewOnly) && out.write(data) == data.size());
    }
    QString version;
    QCOMPARE(extensionState(kind, root, &version), S::Legacy);
    QCOMPARE(version, expected);
    QVERIFY(!validInstallation(kind, base.filePath(u"studio"_s)));
    QCOMPARE(setExtensionEnabled(kind, root, true), R::Unsafe);
    QCOMPARE(uninstallExtension(kind, root), R::Success);
    QCOMPARE(extensionState(kind, root), S::NotInstalled);
    QVERIFY(QFileInfo::exists(archive));
}

QTEST_GUILESS_MAIN(OfficeInstallerTest)
#include "tst_OfficeInstaller.moc"
