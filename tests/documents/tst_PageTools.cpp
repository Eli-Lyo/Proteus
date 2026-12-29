#include "app/OutputManager.h"
#include "engines/FileEngine.h"

#include <QFile>
#include <QImage>
#include <QTemporaryDir>
#include <QTest>

using namespace engineer;
using namespace Qt::StringLiterals;

namespace {
using F = FileFormat;
using State = ConversionState;
using E = ConversionError;

ConversionBatch batch(const QList<FileSource> &sources, F target, const QString &directory,
                      const QString &range = {}, int dpi = 72)
{
    ConversionBatch result;
    result.directory = directory;
    result.target = target;
    result.options.pageRange = range;
    result.options.dpi = dpi;
    for (const auto &src : sources)
        result.jobs.append({ quint64(result.jobs.size() + 1), src });
    return result;
}

ConversionResult convert(const FileSource &source, F target, const QString &directory,
                         const QString &range = {}, int dpi = 72)
{
    const auto request = batch({ source }, target, directory, range, dpi);
    OutputManager manager(request);
    const std::atomic_bool stop = false;
    return manager.convert(request.jobs.first(), stop);
}

QByteArray bytes(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
}

QStringList contents(const QString &directory)
{
    return QDir(directory).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot,
                                     QDir::Name);
}
} // namespace

class PageToolsTest final : public QObject {
    Q_OBJECT

    QTemporaryDir temp;
    QList<FileSource> images;
    FileSource pdf;

private slots:
    void initTestCase()
    {
        QVERIFY(temp.isValid());
        QVERIFY(toolAvailable(Tool::Pdf));
        QVERIFY(targetsFor(F::Png).contains(F::Pdf));
        QVERIFY(targetsFor(F::Bmp).contains(F::PdfMerge));
        QVERIFY(commonTargets({ F::Png, F::Pdf }).isEmpty());
        for (const auto f :
             { F::Pdf, F::Txt, F::PdfMerge, F::PdfSplit, F::PdfExtract, F::Png, F::Jpeg })
            QVERIFY(targetsFor(F::Pdf).contains(f));

        // Deliberately use a different sequence from alphabetical file order.
        for (const auto &name : { u"红 3.png"_s, u"绿 2.bmp"_s, u"蓝 1.png"_s }) {
            const auto path = temp.filePath(name);
            QImage page(120, 80, QImage::Format_RGB32);
            page.fill(images.isEmpty() ? Qt::red : images.size() == 1 ? Qt::green : Qt::blue);
            QVERIFY(page.save(path));
            const auto source = inspectSource(path);
            QCOMPARE(source.issue, ImportIssue::None);
            images.append(source.source);
        }
        const auto request = batch(images, F::PdfMerge, temp.path());
        OutputManager manager(request);
        const std::atomic_bool stop = false;
        QString shared;
        for (const auto &job : request.jobs) {
            const auto item = manager.convert(job, stop);
            QCOMPARE(item.error, E::None);
            QCOMPARE(item.state, State::Succeeded);
            QCOMPARE(item.id, job.id);
            QVERIFY(item.bytes > 0);
            if (shared.isEmpty())
                shared = item.output;
            QCOMPARE(item.output, shared);
        }
        QCOMPARE(QDir(temp.path()).entryList({ u"*.pdf"_s }, QDir::Files).size(), 1);
        const auto imported = inspectSource(shared);
        QCOMPARE(imported.issue, ImportIssue::None);
        pdf = imported.source;
        QCOMPARE(pdf.pages, 3);
    }

    void individualPdfsAndCopy()
    {
        QTemporaryDir dest;
        QVERIFY(dest.isValid());
        const auto request = batch(images, F::Pdf, dest.path());
        OutputManager manager(request);
        const std::atomic_bool stop = false;
        for (const auto &job : request.jobs) {
            const auto one = manager.convert(job, stop);
            QCOMPARE(one.state, State::Succeeded);
            const auto check = inspectSource(one.output);
            QCOMPARE(check.issue, ImportIssue::None);
            QCOMPARE(check.source.pages, 1);
        }
        QCOMPARE(contents(dest.path()).size(), images.size());
        const auto original = bytes(pdf.path);
        QVERIFY(original.startsWith("%PDF-"));
        QCOMPARE(convert(pdf, F::Pdf, temp.path()).state, State::AlreadyInFolder);
        const auto copy = convert(pdf, F::Pdf, dest.path());
        QCOMPARE(copy.state, State::Copied);
        const auto again = convert(pdf, F::Pdf, dest.path());
        QCOMPARE(again.state, State::Copied);
        QVERIFY(again.output != copy.output);
        QCOMPARE(bytes(copy.output), original);
        QCOMPARE(bytes(again.output), original);
    }

    void renderAndConflict()
    {
        QTemporaryDir dest;
        QVERIFY(dest.isValid());
        const auto png = convert(pdf, F::Png, dest.path(), u"1, 3"_s, 144);
        QCOMPARE(png.error, E::None);
        QCOMPARE(png.state, State::Succeeded);
        QCOMPARE(contents(png.output), QStringList({ u"page-0001.png"_s, u"page-0003.png"_s }));
        const auto path = QDir(png.output).filePath(u"page-0001.png"_s);
        const QImage red(path);
        QCOMPARE(red.size(), QSize(240, 160));
        QCOMPARE(red.pixelColor(80, 80), QColor(Qt::red));
        const auto original = bytes(path);
        const auto second = convert(pdf, F::Png, dest.path(), u"2"_s);
        QCOMPARE(second.state, State::Succeeded);
        QVERIFY(second.output != png.output);
        QCOMPARE(bytes(path), original);
        QCOMPARE(contents(second.output), QStringList{ u"page-0002.png"_s });

        const auto jpg = convert(pdf, F::Jpeg, dest.path(), u"2-3"_s);
        QCOMPARE(jpg.state, State::Succeeded);
        QCOMPARE(contents(jpg.output), QStringList({ u"page-0002.jpg"_s, u"page-0003.jpg"_s }));
        const QImage green(QDir(jpg.output).filePath(u"page-0002.jpg"_s));
        QCOMPARE(green.size(), QSize(120, 80));
        QVERIFY(green.pixelColor(30, 30).green() > 240);
    }

    void splitExtractAndMerge()
    {
        QTemporaryDir dest;
        QVERIFY(dest.isValid());
        const auto split = convert(pdf, F::PdfSplit, dest.path());
        QCOMPARE(split.state, State::Succeeded);
        QCOMPARE(contents(split.output).size(), 3);
        const auto blue = inspectSource(QDir(split.output).filePath(u"page-0003.pdf"_s));
        QCOMPARE(blue.issue, ImportIssue::None);
        QCOMPARE(blue.source.pages, 1);
        const auto selected = convert(pdf, F::PdfExtract, dest.path(), u"1 - 2"_s);
        QCOMPARE(selected.state, State::Succeeded);
        const auto part = inspectSource(selected.output);
        QCOMPARE(part.issue, ImportIssue::None);
        QCOMPARE(part.source.pages, 2);
        const auto request = batch({ blue.source, part.source }, F::PdfMerge, dest.path());
        OutputManager manager(request);
        const std::atomic_bool stop = false;
        const auto joined = manager.convert(request.jobs.first(), stop);
        QCOMPARE(joined.state, State::Succeeded);
        QCOMPARE(manager.convert(request.jobs.last(), stop).output, joined.output);
        const auto result = inspectSource(joined.output);
        QCOMPARE(result.issue, ImportIssue::None);
        QCOMPARE(result.source.pages, 3);
        const auto all = convert(result.source, F::Png, dest.path());
        QCOMPARE(all.state, State::Succeeded);
        int index = 0;
        for (auto color : { Qt::blue, Qt::red, Qt::green }) {
            const auto name = u"page-000%1.png"_s.arg(++index);
            const QImage page(QDir(all.output).filePath(name));
            QCOMPARE(page.size(), QSize(120, 80));
            QCOMPARE(page.pixelColor(30, 30), QColor(color));
        }
    }

    void invalidSelections()
    {
        QTemporaryDir dest;
        QVERIFY(dest.isValid());
        for (const auto &range : { u"0"_s, u"1,1"_s, u"3-2"_s, u"1-4"_s, u"2,1"_s, u"1,"_s }) {
            const auto invalid = convert(pdf, F::PdfSplit, dest.path(), range);
            QCOMPARE(invalid.state, State::Failed);
            QCOMPARE(invalid.error, E::InvalidPages);
            QVERIFY(contents(dest.path()).isEmpty());
        }
        QCOMPARE(convert(pdf, F::PdfExtract, dest.path(), u"4"_s).error, E::InvalidPages);
        QVERIFY(contents(dest.path()).isEmpty());
    }

    void cancelAndChangedInput()
    {
        QTemporaryDir dest;
        QVERIFY(dest.isValid());
        const auto request = batch(images, F::PdfMerge, dest.path());
        std::atomic_bool stop = false;
        OutputManager canceled(request);
        const auto item = canceled.convert(request.jobs.first(), stop, [&](int) { stop = true; });
        QCOMPARE(item.state, State::Canceled);
        QCOMPARE(canceled.convert(request.jobs.last(), stop).state, State::Canceled);
        QVERIFY(contents(dest.path()).isEmpty());

        const auto privateCopy = temp.filePath(u"changed.pdf"_s);
        QVERIFY(QFile::copy(pdf.path, privateCopy));
        const auto imported = inspectSource(privateCopy);
        QCOMPARE(imported.issue, ImportIssue::None);
        const auto merge = batch({ pdf, imported.source }, F::PdfMerge, dest.path());
        OutputManager changed(merge);
        stop = false;
        QFile file(privateCopy);
        QVERIFY(file.open(QIODevice::Append));
        QCOMPARE(file.write("modified"), 8);
        file.close();
        QCOMPARE(changed.convert(merge.jobs.first(), stop).error, E::SourceChanged);
        QVERIFY(contents(dest.path()).isEmpty());
    }
};

QTEST_GUILESS_MAIN(PageToolsTest)
#include "tst_PageTools.moc"
