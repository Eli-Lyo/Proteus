#include "TestImages.h"
#include "WindowSession.h"
#include "app/ConversionRunner.h"
#include "app/FileImporter.h"
#include "app/ImageSchedule.h"
#include "engines/image/ImageReader.h"
#include "ui/LanguageManager.h"
#include "ui/models/FileTableModel.h"
#include "ui/windows/MainWindow.h"

#include <QAbstractItemModelTester>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QImageReader>
#include <QLabel>
#include <QLineEdit>
#include <QMap>
#include <QMimeData>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QSettings>
#include <QSignalSpy>
#include <QSortFilterProxyModel>
#include <QStatusBar>
#include <QTableView>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>
#include <QTimer>
#include <QToolButton>

#include <filesystem>

using namespace Qt::StringLiterals;
using namespace engineer;

using fixtures::DialogGuard;
using fixtures::Session;

class ImportTest final : public QObject {
    Q_OBJECT

    QUrl openedFolder;
    Q_INVOKABLE void captureFolder(const QUrl &url)
    {
        openedFolder = url;
    }

private slots:
    void filePicker();
    void mixedDrop();
    void rejectionSummary();
    void removeWithoutRowSelection();
    void selectionAndChecks();
    void rowsArriveWhileSorting();
    void hardLinksAndSameNames();
    void cancelAndRestart();
    void closeDuringImport();
    void outputPicker();
    void convert_data();
    void convert();
    void copyOnly_data();
    void copyOnly();
    void mixedConversion();
    void imageScheduleLimits();
    void parallelImages();
    void stopActiveImages();
    void cancelConversion();
};

void ImportTest::filePicker()
{
    DialogGuard guard;
    Session s;
    QVERIFY(s.dir.isValid());
    QVERIFY(fixtures::write(s.path(u"one.png"_s), fixtures::encoded("png")));
    QVERIFY(fixtures::write(s.path(u"two.jpg"_s), fixtures::encoded("jpg")));
    auto *add = s.window.findChild<QToolButton *>("addButton");
    auto *choose = s.window.findChild<QPushButton *>("chooseButton");
    QVERIFY(choose && choose->isVisible() && add && add->defaultAction());
    QCOMPARE(add->defaultAction()->shortcut(), QKeySequence(Qt::CTRL | Qt::Key_O));

    bool multi = false;
    QStringList filters;
    QTimer::singleShot(0, &s.window, [&] {
        auto *dialog = s.window.findChild<QFileDialog *>();
        if (!dialog)
            return;
        filters = dialog->nameFilters();
        multi = dialog->fileMode() == QFileDialog::ExistingFiles
                && dialog->testAttribute(Qt::WA_DontShowOnScreen);
        dialog->setDirectory(s.dir.path());
        auto *edit = dialog->findChild<QLineEdit *>("fileNameEdit");
        if (edit)
            edit->setText(u"\"one.png\" \"two.jpg\""_s);
        QTimer::singleShot(1000, dialog, &QDialog::reject);
        QMetaObject::invokeMethod(dialog, "accept", Qt::QueuedConnection);
    });
    QTest::mouseClick(choose, Qt::LeftButton);
    QVERIFY(multi);
    QCOMPARE(filters.size(), 12);
    QVERIFY(filters.first().contains("*.dng"_L1));
    QVERIFY(filters.first().contains("*.psd"_L1));
    const auto data = filters.at(filters.size() - 2);
    for (auto suffix : { "csv", "tsv", "json", "jsonl", "ndjson", "yaml", "yml", "toml", "xml" })
        QVERIFY(data.contains("*."_L1 + QString::fromLatin1(suffix)));
    QVERIFY(filters.at(4).contains("*.csv"_L1));
    QCOMPARE(filters.first().count("*.csv"_L1), 1);
    for (const auto &pattern : filePatterns())
        QVERIFY(filters.first().contains(pattern));
    for (auto suffix : { "jpeg", "jpg", "png", "gif", "bmp", "webp", "avif", "heif", "jxl",
                         "tiff", "tif", "ico" })
        QVERIFY(filters.first().contains("*."_L1 + QString::fromLatin1(suffix)));
    QVERIFY(filters.last().contains("(*)"_L1));
    QTRY_VERIFY(!s.importer->busy());
    QCOMPARE(s.model->rowCount(), 2);
    QVERIFY(!choose->isVisible());
}

void ImportTest::mixedDrop()
{
    Session s;
    QVERIFY(s.dir.isValid());
    QAbstractItemModelTester check(s.source,
                                   QAbstractItemModelTester::FailureReportingMode::QtTest);
    const auto unicode = u"01 \u56fe\u7247.JPG"_s;
    QVERIFY(fixtures::write(s.path(unicode), fixtures::encoded("jpg")));
    QVERIFY(fixtures::write(s.path(u"02.png"_s), fixtures::encoded("png")));
    QVERIFY(fixtures::write(s.path(u"03.gif"_s), fixtures::gif()));
    QVERIFY(fixtures::write(s.path(u"04.bmp"_s), fixtures::encoded("bmp")));
    QVERIFY(fixtures::write(s.path(u"05.WEBP"_s), fixtures::encoded("webp")));
    QVERIFY(QFile::copy(fixtures::heif(u"clap_cropped.avif"_s), s.path(u"06.avif"_s)));
    QVERIFY(QFile::copy(fixtures::heif(u"uncompressed_pix_RGB.heif"_s), s.path(u"07.heif"_s)));
    QVERIFY(QFile::copy(fixtures::jxl(u"stripes.jxl"_s), s.path(u"08.jxl"_s)));
    const QStringList names{ unicode,      u"02.png"_s,  u"03.gif"_s,  u"04.bmp"_s,
                             u"05.WEBP"_s, u"06.avif"_s, u"07.heif"_s, u"08.jxl"_s };
    const QStringList labels{ u"JPEG"_s, u"PNG"_s,  u"GIF"_s,  u"BMP"_s,
                              u"WebP"_s, u"AVIF"_s, u"HEIF"_s, u"JPEG XL"_s };
    QList<QUrl> files;
    for (const auto &name : names)
        files.append(s.url(name));
    auto *prompt = s.window.findChild<QLabel *>("emptyHeading");
    QVERIFY(prompt && prompt->isVisible());
    QVERIFY(s.drop(files, prompt));
    QVERIFY(s.importer->busy());
    QVERIFY(!s.window.findChild<QAction *>("addAction")->isEnabled());
    QVERIFY(!s.drop(files));
    s.languages.setLanguage(u"zh_CN"_s);
    QTRY_VERIFY(!s.importer->busy());
    QVERIFY(!prompt->isVisible());
    QCOMPARE(s.model->rowCount(), names.size());
    QCOMPARE(s.importer->report().added, names.size());
    QCOMPARE(s.importer->report().inspected, names.size());
    QCOMPARE(s.importer->report().skipped, 0);
    QVERIFY(!s.window.findChild<QWidget *>("noticePanel")->isVisible());
    s.languages.setLanguage(u"en"_s);
    QSet<quint64> ids;
    for (int row = 0; row < s.model->rowCount(); ++row) {
        const auto item = s.model->index(row, FileTableModel::Name);
        ids.insert(item.data(FileTableModel::IdRole).toULongLong());
        QCOMPARE(item.data().toString(), names.at(row));
        QCOMPARE(item.data(FileTableModel::PathRole).toString(), s.path(names.at(row)));
        QCOMPARE(item.data(Qt::CheckStateRole).toInt(), int(Qt::Checked));
        QCOMPARE(item.siblingAtColumn(FileTableModel::Format).data().toString(), labels.at(row));
        QVERIFY(item.siblingAtColumn(FileTableModel::Dimensions).data().toString().contains(u'×'));
        QVERIFY(item.siblingAtColumn(FileTableModel::InputSize)
                    .data(FileTableModel::SortRole)
                    .toLongLong()
                > 0);
        QCOMPARE(item.siblingAtColumn(FileTableModel::Status).data().toString(), u"Ready"_s);
    }
    QCOMPARE(ids.size(), names.size());
}

void ImportTest::rejectionSummary()
{
    Session s;
    QVERIFY(s.dir.isValid());
    const auto wrong = u"renamed.jpg"_s;
    QVERIFY(fixtures::write(s.path(wrong), fixtures::encoded("png")));
    QVERIFY(fixtures::write(s.path(u"motion.gif"_s), fixtures::gif(true)));
    QVERIFY(fixtures::write(s.path(u"notes.unknown"_s), "not an image"));
    QVERIFY(fixtures::write(s.path(u"bad.png"_s), {}));
    const QUrl remote(u"https://example.invalid/photo.jpg?private-data"_s);
    QVERIFY(!s.drop({ remote }));
    QVERIFY(!s.drop({ QUrl(u"file://example.invalid/path/file.png"_s) }));
    QVERIFY(!s.drop({ s.url(wrong) }, s.view, Qt::MoveAction));
    QVERIFY(s.drop({ s.url(wrong), s.url(wrong), s.url(u"motion.gif"_s), s.url(u"notes.unknown"_s),
                     s.url(u"bad.png"_s), s.url(u"gone.jpg"_s), remote,
                     QUrl::fromLocalFile(s.dir.path()) }));
    QTRY_VERIFY(!s.importer->busy());
    const auto &report = s.importer->report();
    QCOMPARE(report.total, 8);
    QCOMPARE(report.inspected, 8);
    QCOMPARE(report.added, 1);
    QCOMPARE(report.duplicates, 1);
    QCOMPARE(report.skipped, 6);
    QCOMPARE(report.details.size(), 7);
    QCOMPARE(s.model->rowCount(), 1);
    const auto index = s.model->index(0, FileTableModel::Status);
    QCOMPARE(index.data().toString(), u"Extension mismatch"_s);
    QVERIFY(index.data(Qt::ToolTipRole).toString().contains(u"PNG"_s));
    const auto id = index.data(FileTableModel::IdRole);
    auto *panel = s.window.findChild<QWidget *>("noticePanel");
    auto *details = s.window.findChild<QPlainTextEdit *>("issueDetails");
    auto *button = s.window.findChild<QPushButton *>("detailsButton");
    QVERIFY(panel && panel->isVisible() && details && !details->isVisible() && button);
    button->click();
    QVERIFY(details->isVisible());
    QVERIFY(details->isReadOnly());
    const auto english = details->toPlainText();
    QVERIFY(english.contains(u"Unknown file extension"_s));
    QVERIFY(english.contains(u"Animation or multiple images"_s));
    QVERIFY(english.contains(u"gone.jpg"_s));
    QVERIFY(!english.contains(u"private-data"_s));
    s.view->selectRow(0);
    for (const auto &language : LanguageManager::languageIds()) {
        s.languages.setLanguage(language);
        s.window.resize(s.window.minimumSizeHint());
        QCoreApplication::processEvents();
        QVERIFY(!s.view->geometry().intersects(panel->geometry()));
        QVERIFY(details->isVisible());
        QCOMPARE(details->toPlainText() == english, language == u"en"_s);
        QCOMPARE(index.data(FileTableModel::IdRole), id);
        QCOMPARE(index.data().toString() == u"Extension mismatch"_s, language == u"en"_s);
        QVERIFY(s.view->selectionModel()->isRowSelected(0));
    }
    // A rejected batch must keep the entire previous queue.
    QVERIFY(s.drop({ s.url(wrong), s.url(u"notes.unknown"_s) }));
    QTRY_VERIFY(!s.importer->busy());
    QCOMPARE(report.added, 0);
    QCOMPARE(report.duplicates, 1);
    QCOMPARE(report.skipped, 1);
    QCOMPARE(s.model->rowCount(), 1);
    QCOMPARE(index.data(FileTableModel::IdRole), id);
    QVERIFY(!details->isVisible());
    s.window.findChild<QPushButton *>("dismissButton")->click();
    QVERIFY(!panel->isVisible());
}

void ImportTest::removeWithoutRowSelection()
{
    Session s;
    QVERIFY(s.dir.isValid());
    auto *button = s.window.findChild<QToolButton *>("removeButton");
    QVERIFY(button && !button->isEnabled());
    const auto image = fixtures::encoded("png");
    QList<QUrl> urls;
    for (const auto &name : { u"one.png"_s, u"two.png"_s, u"three.png"_s }) {
        QVERIFY(fixtures::write(s.path(name), image));
        urls.append(s.url(name));
    }
    QVERIFY(s.drop(urls));
    QTRY_VERIFY(!s.importer->busy());
    QCOMPARE(s.source->checkedCount(), 3);
    QVERIFY(!s.view->selectionModel()->hasSelection());
    QVERIFY(button->isEnabled());
    QTest::mouseClick(button, Qt::LeftButton);
    QCOMPARE(s.model->rowCount(), 0);
    QCOMPARE(s.source->checkedCount(), 0);
    QVERIFY(!button->isEnabled());
    QVERIFY(s.window.findChild<QWidget *>("emptyState")->isVisible());
    for (const auto &url : urls) {
        QFile file(url.toLocalFile());
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), image);
    }
}

void ImportTest::selectionAndChecks()
{
    Session s;
    QVERIFY(s.dir.isValid());
    QAbstractItemModelTester check(s.model, QAbstractItemModelTester::FailureReportingMode::QtTest);
    const auto large = fixtures::encoded("bmp", { 200, 100 });
    const auto medium = fixtures::encoded("bmp", { 32, 12 });
    const auto small = fixtures::encoded("bmp", { 4, 3 });
    QVERIFY(fixtures::write(s.path(u"b.bmp"_s), large));
    QVERIFY(fixtures::write(s.path(u"c.bmp"_s), medium));
    QVERIFY(fixtures::write(s.path(u"a.bmp"_s), small));
    QVERIFY(s.drop({ s.url(u"b.bmp"_s), s.url(u"c.bmp"_s), s.url(u"a.bmp"_s) }));
    QTRY_VERIFY(!s.importer->busy());
    auto *all = s.window.findChild<QCheckBox *>("checkAll");
    QVERIFY(all && all->isEnabled());
    QCOMPARE(all->checkState(), Qt::Checked);
    auto *remove = s.window.findChild<QAction *>("removeAction");
    QVERIFY(remove && remove->isEnabled());
    QCOMPARE(remove->shortcut(), QKeySequence(Qt::Key_Delete));

    s.view->sortByColumn(FileTableModel::Dimensions, Qt::AscendingOrder);
    const auto first = s.model->index(0, FileTableModel::Name);
    QCOMPARE(first.data().toString(), u"a.bmp"_s);
    const auto id = first.data(FileTableModel::IdRole);
    s.view->setCurrentIndex(first);
    QTest::keyClick(s.view, Qt::Key_Space);
    QCOMPARE(all->checkState(), Qt::PartiallyChecked);
    QCOMPARE(s.source->checkedCount(), 2);
    QCOMPARE(s.window.statusBar()->currentMessage(), u"2 of 3 checked"_s);
    s.view->sortByColumn(FileTableModel::InputSize, Qt::DescendingOrder);
    const auto last = s.model->index(2, FileTableModel::Name);
    QCOMPARE(last.data(FileTableModel::IdRole), id);
    QCOMPARE(last.data(Qt::CheckStateRole).toInt(), int(Qt::Unchecked));
    QCOMPARE(s.view->currentIndex(), last);
    all->click();
    QCOMPARE(s.source->checkedCount(), 3);
    all->click();
    QCOMPARE(s.source->checkedCount(), 0);
    QCOMPARE(all->checkState(), Qt::Unchecked);

    s.view->selectRow(1);
    QVERIFY(s.view->selectionModel()->hasSelection());
    QVERIFY(!remove->isEnabled());
    QVERIFY(
        s.model->setData(s.model->index(0, FileTableModel::Name), Qt::Checked, Qt::CheckStateRole));
    QVERIFY(remove->isEnabled());
    QVERIFY(s.model->setData(last, Qt::Checked, Qt::CheckStateRole));
    QVERIFY(remove->isEnabled());
    s.view->sortByColumn(FileTableModel::Name, Qt::AscendingOrder);
    QCOMPARE(s.view->selectionModel()->selectedRows().first().data().toString(), u"c.bmp"_s);
    remove->trigger();
    QCOMPARE(s.model->rowCount(), 1);
    QCOMPARE(s.model->index(0, 0).data().toString(), u"c.bmp"_s);
    QCOMPARE(s.source->checkedCount(), 0);
    QVERIFY(!remove->isEnabled());
    QCOMPARE(all->checkState(), Qt::Unchecked);
    s.view->sortByColumn(FileTableModel::InputSize, Qt::DescendingOrder);
    QVERIFY(s.drop({ s.url(u"a.bmp"_s) }));
    QTRY_VERIFY(!s.importer->busy());
    QCOMPARE(s.model->rowCount(), 2);
    QCOMPARE(s.source->checkedCount(), 1);
    QVERIFY(s.model->index(1, 0).data(FileTableModel::IdRole) != id);
    QVERIFY(remove->isEnabled());
    s.view->clearSelection();
    remove->trigger();
    QCOMPARE(s.model->rowCount(), 1);
    QCOMPARE(s.model->index(0, 0).data().toString(), u"c.bmp"_s);
    QVERIFY(!remove->isEnabled());
    s.window.findChild<QToolButton *>("clearButton")->click();
    QCOMPARE(s.model->rowCount(), 0);
    QVERIFY(!all->isEnabled());
    QVERIFY(s.window.findChild<QWidget *>("emptyState")->isVisible());

    for (const auto &[name, original] : QMap<QString, QByteArray>{
             { u"b.bmp"_s, large },
             { u"c.bmp"_s, medium },
             { u"a.bmp"_s, small } }.asKeyValueRange()) {
        QFile file(s.path(name));
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), original);
    }
}

void ImportTest::rowsArriveWhileSorting()
{
    Session s;
    QVERIFY(s.dir.isValid());
    QList<QUrl> urls;
    const auto image = fixtures::encoded("png");
    for (int i = 160; i > 0; --i) {
        const auto name = u"item%1.png"_s.arg(i, 3, 10, QChar('0'));
        QVERIFY(fixtures::write(s.path(name), image));
        urls.append(s.url(name));
    }

    QPersistentModelIndex first;
    int deliveries = 0;
    connect(s.importer, &FileImporter::sourcesReady, this, [&] {
        QCOMPARE(QThread::currentThread(), s.window.thread());
        QVERIFY(s.importer->busy());
        QVERIFY(s.window.findChild<QAction *>("removeAction")->isEnabled());
        if (++deliveries == 1) {
            first = s.model->index(0, FileTableModel::Name);
            s.view->setCurrentIndex(first);
            QVERIFY(s.model->setData(first, Qt::Unchecked, Qt::CheckStateRole));
            s.view->sortByColumn(FileTableModel::Name, Qt::AscendingOrder);
            s.languages.setLanguage(u"zh_TW"_s);
        }
    });
    QVERIFY(s.drop(urls));
    QTRY_VERIFY(!s.importer->busy());
    QVERIFY(deliveries > 1);
    QCOMPARE(s.model->rowCount(), urls.size());
    QCOMPARE(s.source->checkedCount(), urls.size() - 1);
    QVERIFY(first.isValid());
    QCOMPARE(first.row(), urls.size() - 1);
    QCOMPARE(first.data().toString(), u"item160.png"_s);
    QCOMPARE(first.data(Qt::CheckStateRole).toInt(), int(Qt::Unchecked));
    QCOMPARE(s.view->currentIndex(), QModelIndex(first));
    QCOMPARE(s.model->index(0, 0).data().toString(), u"item001.png"_s);
    QCOMPARE(s.languages.currentId(), u"zh_TW"_s);
}

void ImportTest::hardLinksAndSameNames()
{
    Session s;
    QVERIFY(s.dir.isValid());
    QVERIFY(QDir(s.dir.path()).mkdir(u"more"_s));
    const auto file = u"one.png"_s;
    const auto other = u"more/one.png"_s;
    const auto link = u"alias.png"_s;
    QVERIFY(fixtures::write(s.path(file), fixtures::encoded("png")));
    QVERIFY(QFile::copy(s.path(file), s.path(other)));
    std::error_code error;
    std::filesystem::create_hard_link(s.path(file).toStdWString(), s.path(link).toStdWString(),
                                      error);
    if (error)
        QSKIP("Hard links are unavailable on this test volume.");
    QVERIFY(s.drop({ s.url(file), s.url(other), s.url(link), s.url(u"ONE.PNG"_s) }));
    QTRY_VERIFY(!s.importer->busy());
    QCOMPARE(s.model->rowCount(), 2);
    QCOMPARE(s.importer->report().duplicates, 2);
    QCOMPARE(s.importer->report().skipped, 0);
}

void ImportTest::cancelAndRestart()
{
    Session s;
    QVERIFY(s.dir.isValid());
    const auto name = u"static.gif"_s;
    QVERIFY(fixtures::write(s.path(name), fixtures::gif()));
    QVERIFY(s.drop({ s.url(name) }));
    QTRY_VERIFY(!s.importer->busy());
    QVERIFY(s.drop(QList<QUrl>(10000, s.url(name))));
    QVERIFY(!s.window.findChild<QAction *>("clearAction")->isEnabled());
    auto *cancel = s.window.findChild<QPushButton *>("cancelButton");
    QVERIFY(cancel && cancel->isVisible());
    cancel->click();
    QTRY_VERIFY(!s.importer->busy());
    QVERIFY(s.importer->report().canceled);
    QCOMPARE(s.model->rowCount(), 1);
    QVERIFY(s.window.findChild<QLabel *>("noticeLabel")->text().contains(u"canceled"_s));
    const auto next = u"second.png"_s;
    QVERIFY(fixtures::write(s.path(next), fixtures::encoded("png")));
    QVERIFY(s.drop({ s.url(next) }));
    QTRY_VERIFY(!s.importer->busy());
    QCOMPARE(s.model->rowCount(), 2);
    QCOMPARE(s.importer->report().duplicates, 0);
    QCOMPARE(s.importer->report().added, 1);
    QVERIFY(!s.window.findChild<QWidget *>("noticePanel")->isVisible());
}

void ImportTest::closeDuringImport()
{
    Session s;
    QVERIFY(s.dir.isValid());
    const auto name = u"static.gif"_s;
    QVERIFY(fixtures::write(s.path(name), fixtures::gif()));
    QVERIFY(s.drop(QList<QUrl>(10000, s.url(name))));
    QVERIFY(s.importer->busy());
    QVERIFY(s.window.close());
}

void ImportTest::outputPicker()
{
    DialogGuard guard;
    Session s;
    const auto path = s.path(u"output folder"_s);
    QVERIFY(QDir().mkpath(path));
    auto *browse = s.window.findChild<QPushButton *>("browseButton");
    auto *open = s.window.findChild<QPushButton *>("openButton");
    auto *folder = s.window.findChild<QLineEdit *>("folderEdit");
    QVERIFY(browse && open && folder);
    bool directoryMode = false;
    QTimer::singleShot(0, &s.window, [&] {
        auto *dialog = s.window.findChild<QFileDialog *>();
        if (!dialog)
            return;
        directoryMode = dialog->fileMode() == QFileDialog::Directory;
        dialog->setDirectory(s.dir.path());
        dialog->selectFile(path);
        QTimer::singleShot(1000, dialog, &QDialog::reject);
        QMetaObject::invokeMethod(dialog, "accept", Qt::QueuedConnection);
    });
    browse->click();
    QVERIFY(directoryMode);
    QCOMPARE(QDir::fromNativeSeparators(folder->text()), path);
    QVERIFY(open->isEnabled());
    QDesktopServices::setUrlHandler(u"file"_s, this, "captureFolder");
    open->click();
    QDesktopServices::unsetUrlHandler(u"file"_s);
    QCOMPARE(openedFolder, QUrl::fromLocalFile(path));
    QVERIFY(!s.settings.contains(u"output/directory"_s));
}

void ImportTest::convert_data()
{
    QTest::addColumn<QString>("language");
    for (const auto &id : LanguageManager::languageIds())
        QTest::newRow(qPrintable(id)) << id;
}

void ImportTest::convert()
{
    QFETCH(QString, language);
    Session s;
    s.languages.setLanguage(language);
    auto *target = s.window.findChild<QComboBox *>("targetCombo");
    auto *folder = s.window.findChild<QLineEdit *>("folderEdit");
    auto *convert = s.window.findChild<QPushButton *>("convertButton");
    auto *open = s.window.findChild<QPushButton *>("openButton");
    auto *runner = s.window.findChild<ConversionRunner *>();
    auto *remove = s.window.findChild<QAction *>("removeAction");
    auto *label = s.window.findChild<QLabel *>("planLabel");
    QVERIFY(target && folder && convert && open && runner && remove && label);
    QVERIFY(folder->text().isEmpty());
    QVERIFY(!open->isEnabled());
    QVERIFY(!convert->isEnabled());
    QVERIFY(!target->isEnabled());
    QCOMPARE(target->count(), 0);
    QCOMPARE(convert->text() == u"Convert"_s, language == u"en"_s);
    const auto input = u"\u7167\u7247 photo.png"_s;
    QVERIFY(fixtures::transparentPng(s.path(input)));
    QVERIFY(fixtures::write(s.path(u"bad.png"_s), QByteArray::fromHex("89504e470d0a1a0a")));
    QVERIFY(s.drop({ s.url(input), s.url(u"bad.png"_s) }));
    QTRY_VERIFY(!s.importer->busy());
    QCOMPARE(s.model->rowCount(), 1);
    QCOMPARE(s.importer->report().skipped, 1);
    QCOMPARE(target->currentText(), u"JPEG"_s);
    QCOMPARE(target->count(), 7);
    QVERIFY(!convert->isEnabled());
    for (const auto &invalid : { u"relative"_s, s.path(input), s.path(u"missing"_s) }) {
        folder->setText(invalid);
        QVERIFY(!convert->isEnabled());
    }
    const auto out = s.path(u"\u6210\u54c1 folder"_s);
    QVERIFY(QDir().mkpath(out));
    const auto existing = QDir(out).filePath(u"\u7167\u7247 photo.jpg"_s);
    QVERIFY(fixtures::write(existing, "existing"));
    folder->setText(QDir::toNativeSeparators(out));
    QVERIFY(convert->isEnabled());
    target->setCurrentText(u"PNG"_s);
    QVERIFY(convert->isEnabled());
    target->setCurrentText(u"TIFF"_s);
    s.languages.setLanguage(language == u"en"_s ? u"zh_TW"_s : u"en"_s);
    QCOMPARE(target->currentText(), u"TIFF"_s);
    QCOMPARE(folder->text(), QDir::toNativeSeparators(out));
    QCOMPARE(s.model->rowCount(), 1);
    s.languages.setLanguage(language);
    target->setCurrentText(u"JPEG"_s);
    QVERIFY(!s.settings.contains(u"output/directory"_s));
    QSignalSpy finished(runner, &ConversionRunner::finished);
    QList<ConversionResult> results;
    connect(runner, &ConversionRunner::updated, &s.window, [&](const ConversionResult &result) {
        if (result.state != ConversionState::Running)
            results << result;
    });
    convert->click();
    QVERIFY(runner->busy());
    QVERIFY(!target->isEnabled() && !folder->isEnabled() && !remove->isEnabled());
    QVERIFY(!s.drop({ s.url(input) }));
    QVERIFY(!s.model->setData(s.model->index(0, 0), Qt::Unchecked, Qt::CheckStateRole));
    QTRY_COMPARE(finished.count(), 1);
    QVERIFY(!runner->busy());
    QVERIFY(remove->isEnabled() && open->isEnabled());
    QCOMPARE(results.size(), 1);
    QCOMPARE(results.first().state, ConversionState::Succeeded);
    const auto path = QDir(out).filePath(u"\u7167\u7247 photo (1).jpg"_s);
    QCOMPARE(results.first().output, path);
    QCOMPARE(s.settings.value(u"output/directory"_s).toString(), out);
    QCOMPARE(QDir(out).entryList(QDir::Files | QDir::Hidden).size(), 2);
    QFile original(existing);
    QVERIFY(original.open(QIODevice::ReadOnly));
    QCOMPARE(original.readAll(), "existing");
    const auto status = s.model->index(0, FileTableModel::Status);
    QCOMPARE(status.data(FileTableModel::StateRole).toInt(), int(ConversionState::Succeeded));
    QCOMPARE(status.data().toString() == u"Converted"_s, language == u"en"_s);
    QVERIFY(status.data(Qt::ToolTipRole).toString().contains(QDir::toNativeSeparators(path)));
    QCOMPARE(status.siblingAtColumn(FileTableModel::OutputSize)
                 .data(FileTableModel::SortRole)
                 .toLongLong(),
             QFileInfo(path).size());
    QImageReader reader(path);
    reader.setDecideFormatFromContent(true);
    QVERIFY(reader.canRead());
    QCOMPARE(reader.format(), "jpeg");
    const auto pixels = reader.read();
    QCOMPARE(pixels.size(), QSize(64, 32));
    QVERIFY(pixels.pixelColor(16, 16).red() > 235 && pixels.pixelColor(16, 16).green() < 20);
    QVERIFY(pixels.pixelColor(48, 16).green() > 235 && pixels.pixelColor(48, 16).blue() > 235);
    QVERIFY(label->text().contains(u'1'));

    // A changed source must fail in each language without updating the saved location.
    const auto other = s.path(u"second"_s);
    QVERIFY(QDir().mkpath(other));
    auto *progress = s.window.findChild<QProgressBar *>("batchProgress");
    QVERIFY(progress->isVisible());
    QCOMPARE(progress->value(), progress->maximum());
    folder->setText(other);
    QVERIFY(!progress->isVisible());
    QVERIFY(fixtures::write(s.path(input), fixtures::encoded("png", { 300, 50 })));
    convert->click();
    QTRY_COMPARE(finished.count(), 2);
    QCOMPARE(results.size(), 2);
    QCOMPARE(results.last().state, ConversionState::Failed);
    QVERIFY(!progress->isVisible());
    QCOMPARE(results.last().error, ConversionError::SourceChanged);
    QCOMPARE(status.data().toString().contains(u"Source changed"_s), language == u"en"_s);
    QVERIFY(status.data(FileTableModel::OutputPathRole).toString().isEmpty());
    QVERIFY(QDir(other).entryList(QDir::Files | QDir::Hidden).isEmpty());
    QCOMPARE(folder->text(), other);
    QCOMPARE(s.settings.value(u"output/directory"_s).toString(), out);
    QSettings restored(s.settings.fileName(), QSettings::IniFormat);
    MainWindow reopened(s.languages, restored);
    QCOMPARE(reopened.findChild<QLineEdit *>("folderEdit")->text(), QDir::toNativeSeparators(out));
}

void ImportTest::copyOnly_data()
{
    convert_data();
}

void ImportTest::copyOnly()
{
    QFETCH(QString, language);
    Session s;
    s.languages.setLanguage(language);
    const auto name = u"original.JPEG"_s;
    const auto input = fixtures::encoded("jpeg");
    QVERIFY(fixtures::write(s.path(name), input));
    QVERIFY(s.drop({ s.url(name) }));
    QTRY_VERIFY(!s.importer->busy());
    auto *button = s.window.findChild<QPushButton *>("convertButton");
    auto *folder = s.window.findChild<QLineEdit *>("folderEdit");
    auto *label = s.window.findChild<QLabel *>("planLabel");
    auto *runner = s.window.findChild<ConversionRunner *>();
    QVERIFY(!button->isEnabled());
    QDir out(s.path(u"output"_s));
    QVERIFY(QDir().mkpath(out.path()));
    folder->setText(out.path());
    QVERIFY(button->isEnabled());
    QVERIFY(label->text().contains(u'1'));
    QCOMPARE(label->text().contains(u"to copy"_s), language == u"en"_s);
    s.source->setAllChecked(false);
    QVERIFY(!button->isEnabled());
    s.source->setAllChecked(true);
    QVERIFY(button->isEnabled());
    button->click();
    QTRY_VERIFY(!runner->busy());
    const auto status = s.model->index(0, FileTableModel::Status);
    QCOMPARE(status.data(FileTableModel::StateRole).toInt(), int(ConversionState::Copied));
    QCOMPARE(status.data().toString() == u"Copied"_s, language == u"en"_s);
    QCOMPARE(status.data(FileTableModel::OutputPathRole).toString(), out.filePath(name));
    QCOMPARE(status.siblingAtColumn(FileTableModel::OutputSize)
                 .data(FileTableModel::SortRole)
                 .toLongLong(),
             input.size());
    QCOMPARE(label->text().contains(u"1 copied"_s), language == u"en"_s);
    QCOMPARE(s.settings.value(u"output/directory"_s).toString(), out.path());
    QFile saved(out.filePath(name));
    QVERIFY(saved.open(QIODevice::ReadOnly));
    QCOMPARE(saved.readAll(), input);
    QCOMPARE(out.entryList(QDir::Files | QDir::Hidden), QStringList{ name });

    folder->setText(s.dir.path());
    button->click();
    QTRY_VERIFY(!runner->busy());
    QCOMPARE(status.data(FileTableModel::StateRole).toInt(), int(ConversionState::AlreadyInFolder));
    QCOMPARE(status.data(FileTableModel::OutputPathRole).toString(), s.path(name));
    QCOMPARE(QDir(s.dir.path()).entryList({ u"*.JPEG"_s }, QDir::Files), QStringList{ name });
}

void ImportTest::mixedConversion()
{
    Session s;
    auto *runner = s.window.findChild<ConversionRunner *>();
    const auto out = s.path(u"converted"_s);
    QVERIFY(QDir().mkpath(out));
    const QStringList files{ u"a.tif"_s, u"b.ico"_s, u"c.jpg"_s, u"d.png"_s };
    QList<QUrl> urls;
    for (const auto &file : files) {
        QVERIFY(fixtures::write(
            s.path(file), fixtures::encoded(QFileInfo(file).suffix().toLatin1().constData())));
        urls.append(s.url(file));
    }
    QVERIFY(s.drop(urls));
    QTRY_VERIFY(!s.importer->busy());
    QCOMPARE(s.model->rowCount(), 4);
    QVERIFY(s.model->setData(s.model->index(3, 0), Qt::Unchecked, Qt::CheckStateRole));
    s.window.findChild<QLineEdit *>("folderEdit")->setText(out);
    s.window.findChild<QPushButton *>("convertButton")->click();
    QVERIFY(runner->busy());
    auto *bar = s.window.findChild<QProgressBar *>("batchProgress");
    auto *percent = s.window.findChild<QLabel *>("progressPercent");
    auto *count = s.window.findChild<QLabel *>("progressCount");
    auto *elapsed = s.window.findChild<QLabel *>("progressElapsed");
    QVERIFY(bar->isVisible() && elapsed->isVisible());
    QVERIFY(!s.window.findChild<QWidget *>("colorBar")->isEnabled());
    QCOMPARE(count->text(), u"0 of 3 processed"_s);
    // Deliver a partial batch update before processing the queued worker signals.
    runner->progress(1);
    QCOMPARE(percent->text(), u"<1%"_s);
    runner->progress(154);
    runner->progress(100);
    QCOMPARE(bar->maximum(), 300);
    QCOMPARE(bar->value(), 154);
    QCOMPARE(percent->text(), u"51%"_s);
    s.view->sortByColumn(FileTableModel::Name, Qt::DescendingOrder);
    s.languages.setLanguage(u"zh_CN"_s);
    QVERIFY(elapsed->text().contains(u"已用时"_s));
    QVERIFY(count->text().contains(u'3'));
    QCOMPARE(bar->value(), 154);
    QTRY_VERIFY(!runner->busy());
    QCOMPARE(bar->value(), 300);
    QCOMPARE(percent->text(), u"100%"_s);
    QVERIFY(!elapsed->isVisible());
    const QList<ConversionState> states{ ConversionState::Ready, ConversionState::Copied,
                                         ConversionState::Succeeded, ConversionState::Succeeded };
    for (int i = 0; i < 4; ++i) {
        const auto index = s.model->index(i, 0);
        QCOMPARE(index.data(FileTableModel::StateRole).toInt(), int(states.at(i)));
        if (states.at(i) == ConversionState::Succeeded || states.at(i) == ConversionState::Copied)
            QCOMPARE(
                QFileInfo(index.data(FileTableModel::OutputPathRole).toString()).completeBaseName(),
                QFileInfo(index.data().toString()).completeBaseName());
    }
    QCOMPARE(QDir(out).entryList(QDir::Files | QDir::Hidden),
             QStringList({ u"a.jpg"_s, u"b.jpg"_s, u"c.jpg"_s }));
    QFile copied(QDir(out).filePath(u"c.jpg"_s));
    QFile original(s.path(u"c.jpg"_s));
    QVERIFY(copied.open(QIODevice::ReadOnly) && original.open(QIODevice::ReadOnly));
    QCOMPARE(copied.readAll(), original.readAll());
}

void ImportTest::imageScheduleLimits()
{
    using namespace imageSchedule;
    using F = FileFormat;
    ConversionBatch batch;
    batch.target = F::Jpeg;
    FileSource source;
    source.format = F::Png;
    source.dimensions = { 1920, 1080 };
    source.bytes = 3 * MiB;
    batch.jobs.append({ 1, source });
    QCOMPARE(workers(batch, 16), 1);
    for (quint64 i = 2; i <= 16; ++i)
        batch.jobs.append({ i, source });
    QCOMPARE(workers(batch, 1), 1);
    QCOMPARE(workers(batch, 2), 2);
    QCOMPARE(workers(batch, 4), 2);
    QCOMPARE(workers(batch, 8), 4);
    QCOMPARE(workers(batch, 12), 6);
    QCOMPARE(workers(batch, 32), 8);
    const auto limit = budget(16 * 1024 * MiB);
    const auto hd = cost(source, batch.target);
    QVERIFY(fits(hd * 7, hd, limit));
    QCOMPARE(budget(512 * MiB), 128 * MiB);
    source.dimensions = { 6000, 4000 };
    const auto large = cost(source, batch.target);
    QVERIFY(fits(large, large, limit));
    QVERIFY(!fits(large * 2, large, limit));
    QVERIFY(fits(0, large, budget(64 * MiB)));
    source.format = F::Avif;
    source.storedDimensions = source.dimensions;
    source.dimensions = { 256, 256 };
    QVERIFY(cost(source, batch.target) > large);
    source.studioTiff = true;
    QVERIFY(!fits(hd, cost(source, batch.target), limit));
    batch.options.lutPath = u"test.cube"_s;
    QCOMPARE(workers(batch, 16), 1);
    batch.options.lutPath.clear();
    for (auto target : { F::Pdf, F::PdfMerge, F::TiffPages, F::TiffSplit, F::Png16, F::Dng }) {
        batch.target = target;
        QCOMPARE(workers(batch, 16), 1);
    }
}

void ImportTest::parallelImages()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    QDir out(root.filePath(u"out"_s));
    QVERIFY(QDir().mkpath(out.path()));
    QVERIFY(fixtures::write(out.filePath(u"same.jpg"_s), "do not overwrite"));
    ConversionBatch batch;
    batch.target = FileFormat::Jpeg;
    batch.directory = out.path();
    batch.inputPaths.insert(out.filePath(u"SAME (1).JPG"_s));
    // Force different completion times and include a byte-preserving copy in the middle.
    for (int i = 0; i < 12; ++i) {
        const auto directory = root.filePath(QString::number(i));
        QVERIFY(QDir().mkpath(directory));
        const auto name = i == 3 ? u"same.jpg"_s : u"same.png"_s;
        const auto path = QDir(directory).filePath(name);
        QVERIFY(fixtures::write(
            path, fixtures::encoded(i == 3 ? "jpg" : "png", QSize(i ? 80 + i : 1450, 120))));
        const auto item = inspectImage(path);
        QCOMPARE(item.issue, ImportIssue::None);
        batch.jobs.append({ quint64(i + 1), item.source });
    }
    // A local failure must not abort unrelated jobs or change name assignments.
    auto bad = batch.jobs.first();
    bad.id = 99;
    bad.source.name = u"lost.png"_s;
    bad.source.path = root.filePath(bad.source.name);
    batch.jobs.insert(1, bad);
    ConversionRunner runner;
    QSignalSpy finished(&runner, &ConversionRunner::finished);
    QSignalSpy progress(&runner, &ConversionRunner::progress);
    QSet<quint64> active;
    QMap<quint64, ConversionResult> results;
    connect(&runner, &ConversionRunner::updated, &runner, [&](const ConversionResult &result) {
        QVERIFY(!results.contains(result.id));
        if (result.state == ConversionState::Running) {
            QVERIFY(!active.contains(result.id));
            active.insert(result.id);
            QVERIFY(active.size() <= 8);
        } else {
            QVERIFY(active.remove(result.id));
            results.insert(result.id, result);
        }
    });
    runner.start(batch);
    QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 10000);
    QVERIFY(active.isEmpty());
    QCOMPARE(results.size(), batch.jobs.size());
    QCOMPARE(results.value(99).error, ConversionError::Unreadable);
    int last = 0;
    for (const auto &event : progress) {
        const auto value = event.first().toInt();
        QVERIFY(value >= last && value <= batch.jobs.size() * 100);
        last = value;
    }
    QCOMPARE(last, batch.jobs.size() * 100);
    for (int i = 0; i < 12; ++i) {
        const auto r = results.value(quint64(i + 1));
        QCOMPARE(r.state, i == 3 ? ConversionState::Copied : ConversionState::Succeeded);
        QCOMPARE(r.output, out.filePath(u"same (%1).jpg"_s.arg(i + 2)));
        QCOMPARE(QImageReader(r.output).size(), QSize(i ? 80 + i : 1450, 120));
    }
    QFile existing(out.filePath(u"same.jpg"_s));
    QVERIFY(existing.open(QIODevice::ReadOnly));
    QCOMPARE(existing.readAll(), QByteArray("do not overwrite"));
    QCOMPARE(out.entryList(QDir::Files | QDir::Hidden).size(), 13);
}

void ImportTest::stopActiveImages()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    const auto input = root.filePath(u"source.jpg"_s);
    QVERIFY(fixtures::write(input, fixtures::encoded("jpg", { 1600, 1200 })));
    const auto source = inspectImage(input);
    QCOMPARE(source.issue, ImportIssue::None);
    ConversionBatch batch;
    batch.target = FileFormat::Png;
    batch.directory = root.path();
    for (quint64 i = 1; i <= 32; ++i)
        batch.jobs.append({ i, source.source });
    ConversionRunner runner;
    QSignalSpy finished(&runner, &ConversionRunner::finished);
    int started = 0, canceled = 0, published = 0;
    connect(&runner, &ConversionRunner::updated, &runner, [&](const ConversionResult &result) {
        if (result.state == ConversionState::Running) {
            if (++started == 1)
                runner.cancel();
        } else if (result.state == ConversionState::Canceled) {
            ++canceled;
            QVERIFY(result.output.isEmpty());
        } else {
            QCOMPARE(result.state, ConversionState::Succeeded);
            ++published;
        }
    });
    runner.start(batch);
    QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 10000);
    QVERIFY(started >= 1 && started < batch.jobs.size());
    QCOMPARE(started, canceled + published);
    QCOMPARE(QDir(root.path()).entryList(QDir::Files | QDir::Hidden).size(), published + 1);
}

void ImportTest::cancelConversion()
{
    Session s;
    const auto out = s.path(u"converted"_s);
    QVERIFY(QDir().mkpath(out));
    const auto bytes = fixtures::encoded("png", { 1024, 768 });
    QList<QUrl> urls;
    for (int i = 0; i < 24; ++i) {
        const auto name = u"%1.png"_s.arg(i);
        QVERIFY(fixtures::write(s.path(name), bytes));
        urls.append(s.url(name));
    }
    QVERIFY(s.drop(urls));
    QTRY_VERIFY(!s.importer->busy());
    auto *runner = s.window.findChild<ConversionRunner *>();
    s.window.findChild<QLineEdit *>("folderEdit")->setText(out);
    auto *convert = s.window.findChild<QPushButton *>("convertButton");
    convert->click();
    QVERIFY(runner->busy());
    s.window.findChild<QPushButton *>("stopButton")->click();
    QTRY_VERIFY(!runner->busy());
    QVERIFY(!s.window.findChild<QProgressBar *>("batchProgress")->isVisible());
    int succeeded = 0;
    for (int i = 0; i < s.model->rowCount(); ++i) {
        const auto state =
            ConversionState(s.model->index(i, 0).data(FileTableModel::StateRole).toInt());
        QVERIFY(state == ConversionState::Succeeded || state == ConversionState::Canceled);
        succeeded += state == ConversionState::Succeeded;
    }
    QVERIFY(succeeded < urls.size());
    QCOMPARE(QDir(out).entryList(QDir::Files | QDir::Hidden).size(), succeeded);
    QVERIFY(convert->isEnabled());
    QVERIFY(s.window.findChild<QAction *>("removeAction")->isEnabled());
}

QTEST_MAIN(ImportTest)
#include "tst_Import.moc"
