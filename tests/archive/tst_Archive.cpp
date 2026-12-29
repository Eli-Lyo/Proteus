#include "app/OutputManager.h"
#include "engines/FileEngine.h"
#include "engines/archive/Archive.h"

#include <QDir>
#include <QFile>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTest>
#include <miniz.h>

using namespace engineer;
using namespace Qt::StringLiterals;
using F = FileFormat;

namespace {

QByteArray makeZip(const QList<QPair<QByteArray, QByteArray>> &entries)
{
    mz_zip_archive archive{};
    if (!mz_zip_writer_init_heap(&archive, 0, 4096))
        return {};
    const auto cleanup = qScopeGuard([&] { mz_zip_writer_end(&archive); });
    for (const auto &[name, data] : entries) {
        if (!mz_zip_writer_add_mem(&archive, name.constData(), data.constData(),
                                   size_t(data.size()), 0))
            return {};
    }
    void *bytes = nullptr;
    size_t size = 0;
    if (!mz_zip_writer_finalize_heap_archive(&archive, &bytes, &size))
        return {};
    const auto release = qScopeGuard([&] { mz_free(bytes); });
    return QByteArray(static_cast<const char *>(bytes), qsizetype(size));
}

bool write(const QString &path, const QByteArray &bytes)
{
    QFile file(path);
    return !bytes.isEmpty() && file.open(QIODevice::WriteOnly | QIODevice::NewOnly)
           && file.write(bytes) == bytes.size();
}

QByteArray read(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

ConversionResult convert(const FileSource &source, F format, const QString &dir)
{
    const ConversionJob job{ 1, source };
    OutputManager manager({ format, dir, { job }, {} });
    std::atomic_bool stopped{ false };
    return manager.convert(job, stopped);
}

} // namespace

class ArchiveTest : public QObject {
    Q_OBJECT

private slots:
    void roundTrip()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const auto path = tmp.filePath(u"多文件.zip"_s);
        const auto name = u"目录/图文.txt"_s;
        QByteArray bytes("abc\0ABC", 7);
        bytes += QByteArray(200000, 'X');
        const auto zip = makeZip({ { name.toUtf8(), bytes }, { "zero", {} }, { "empty/", {} } });
        QVERIFY(write(path, zip));
        const auto input = inspectSource(path);
        QCOMPARE(input.issue, ImportIssue::None);
        QCOMPARE(input.source.archiveEntries, 3);
        QVERIFY(!input.source.archiveSingleFile);
        QCOMPARE(convert(input.source, F::Gzip, tmp.path()).error,
                 ConversionError::UnsupportedTarget);
        QCOMPARE(convert(input.source, F::Rar, tmp.path()).error,
                 ConversionError::UnsupportedTarget);
        for (auto target : { F::SevenZip, F::Tar, F::TarGz, F::TarXz }) {
            const auto packed = convert(input.source, target, tmp.path());
            QCOMPARE(packed.error, ConversionError::None);
            QCOMPARE(packed.state, ConversionState::Succeeded);
            const auto check = inspectSource(packed.output);
            QCOMPARE(check.issue, ImportIssue::None);
            QCOMPARE(check.source.format, target);
            const auto result = convert(check.source, F::Extract, tmp.path());
            QCOMPARE(result.error, ConversionError::None);
            const QDir dir(result.output);
            QCOMPARE(read(dir.filePath(name)), bytes);
            QVERIFY(QFileInfo(dir.filePath(u"empty"_s)).isDir());
            QVERIFY(QFileInfo(dir.filePath(u"zero"_s)).isFile());
            const auto restored = convert(check.source, F::Zip, tmp.path());
            QCOMPARE(restored.error, ConversionError::None);
            QVERIFY(restored.output != path);
            QCOMPARE(inspectSource(restored.output).source.archiveEntries, 3);
        }
        QCOMPARE(read(path), zip);
        QCOMPARE(formatForPath(u"Photo.TGZ"_s), F::TarGz);
        QCOMPARE(formatForPath(u"Photo.TXZ"_s), F::TarXz);
    }

    void singleStream()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const auto path = tmp.filePath(u"source.zip"_s);
        const auto name = u"单文件.txt"_s;
        const QByteArray data("text");
        QVERIFY(write(path, makeZip({ { name.toUtf8(), data } })));
        const auto input = inspectSource(path);
        QCOMPARE(input.issue, ImportIssue::None);
        QVERIFY(input.source.archiveSingleFile);
        QCOMPARE(input.source.archiveMemberName, name);
        for (auto target : { F::Gzip, F::Xz }) {
            const auto packed = convert(input.source, target, tmp.path());
            QCOMPARE(packed.error, ConversionError::None);
            const auto check = inspectSource(packed.output);
            QCOMPARE(check.issue, ImportIssue::None);
            QCOMPARE(check.source.format, target);
            const auto result = convert(check.source, F::Extract, tmp.path());
            QCOMPARE(result.error, ConversionError::None);
            QCOMPARE(read(QDir(result.output).filePath(name)), data);
        }
        const auto stage = tmp.filePath(u"canceled.7z"_s);
        QCOMPARE(convertArchive(input.source, F::SevenZip, stage, [] { return true; }),
                 ConversionError::None);
        QVERIFY(!QFileInfo::exists(stage));
    }

    void rejectUnsafeEntries()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        int n = 0;
        for (const auto &bad : { "../x.txt", "C:/x.txt", "data:ads", "folder/../x", "NUL.abc",
                                 "A.txt", "a.txt/x", "space. " }) {
            const auto file = tmp.filePath(u"bad-%1.zip"_s.arg(++n));
            // Make the conflicting name after construction so the fixture writer
            // cannot reject it on Windows before our archive reader is exercised.
            const QByteArray name(bad);
            const auto filler = QByteArray(name.size(), 'Z');
            auto bytes = makeZip({ { "a.txt", "a" }, { filler, "abc" } });
            bytes.replace(filler, name);
            QVERIFY(write(file, bytes));
            const auto check = inspectSource(file);
            QVERIFY2(check.issue != ImportIssue::None, bad);
        }
        const auto wrong = tmp.filePath(u"wrong.7z"_s);
        QVERIFY(write(wrong, makeZip({ { "a.txt", "data" } })));
        QVERIFY(inspectSource(wrong).issue != ImportIssue::None);
        const auto path = tmp.filePath(u"corrupt.zip"_s);
        auto broken = makeZip({ { "readme.txt", "damaged content" } });
        broken.replace("damaged content", "invalid content");
        QVERIFY(write(path, broken));
        const auto check = inspectSource(path);
        if (check.issue == ImportIssue::None) {
            const auto result = convert(check.source, F::Extract, tmp.path());
            QCOMPARE(result.state, ConversionState::Failed);
            QVERIFY(!QFileInfo::exists(tmp.filePath(u"corrupt"_s)));
        }
    }
};

QTEST_GUILESS_MAIN(ArchiveTest)
#include "tst_Archive.moc"
