#include "TestImages.h"
#include "WindowSession.h"
#include "app/ConversionRunner.h"
#include "app/OutputManager.h"
#include "engines/FileEngine.h"
#include "engines/image/ImageReader.h"
#include "platform/ExtensionInstaller.h"
#include "platform/OfficeTools.h"
#include "ui/windows/CategoryDialog.h"
#include "ui/windows/ExtensionDialog.h"

#include <QAction>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QLineEdit>
#include <QMenuBar>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QRadioButton>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QSpinBox>
#include <QTest>
#include <QTimer>

using namespace engineer;
using namespace Qt::StringLiterals;
using fixtures::Session;
using F = FileFormat;
using C = Category;
using I = ImportIssue;

namespace {

QByteArray contents(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return file.readAll();
}

struct Selection {
    int options = 0;
    int dialogs = 0;
    C initial = C::Unknown;
    bool confirmed = false;
    bool replacement = false;
    QString title;
    QStringList labels;
};

Selection choose(Session &s, const QList<QUrl> &urls, C choice, bool cancelBeforeSelection = false)
{
    Selection observed;
    // Classification finishes asynchronously. Keep watching through the modal
    // event loop so even an unexpected prompt is dismissed and counted.
    QTimer pending;
    QObject::connect(&pending, &QTimer::timeout, &s.window, [&] {
        auto *dialog = s.window.findChild<CategoryDialog *>();
        if (!dialog || !dialog->isVisible())
            return;
        ++observed.dialogs;
        observed.title = dialog->windowTitle();
        observed.initial = dialog->selection();
        const auto buttons = dialog->findChildren<QRadioButton *>();
        observed.options = int(buttons.size());
        for (const auto *radio : buttons)
            observed.labels << radio->text();
        auto *radio = dialog->findChild<QRadioButton *>(u"category%1"_s.arg(int(choice)));
        auto *ok = dialog->findChild<QPushButton *>("confirmCategory");
        if (observed.dialogs > 1 || !radio || !ok || !ok->isEnabled()) {
            dialog->reject();
            return;
        }
        radio->click();
        observed.replacement = dialog->findChild<QLabel *>("replacementNotice")->isVisible();
        observed.confirmed = dialog->selection() == choice;
        ok->click();
    });
    pending.start(10);
    if (!s.drop(urls)) {
        observed.dialogs = -1;
        return observed;
    }
    if (cancelBeforeSelection)
        s.importer->cancel();
    if (!QTest::qWaitFor([&] { return !s.importer->busy(); }, 15000))
        QTest::qFail("Import did not finish after category selection", __FILE__, __LINE__);
    return observed;
}

QStringList choices(QComboBox *combo)
{
    QStringList result;
    for (int i = 0; i < combo->count(); ++i)
        result << combo->itemText(i);
    return result;
}

} // namespace

class CategoryTest final : public QObject {
    Q_OBJECT

    fixtures::DialogGuard guard;
    QTemporaryDir fixturesDir;
    QString audio, otherAudio, video, image, document, spreadsheet, binary;
    QList<QUrl> mixed;
private slots:
    void initTestCase();
    void registry();
    void mixedFilePicker();
    void mixedImport_data();
    void mixedImport();
    void cancelAndReplace();
    void singleCategory();
    void suffixGuard();
    void badFilesAndDuplicates();
    void documentOptions();
    void dataOptions();
    void archiveAndPdf();
    void officeSettings();
    void expansionHints();
    void packageDrop();
    void expansionRecovery();
    void builtInOffice();
    void retiredOfficeControls();
    void installStudio();
    void convert_data();
    void convert();
    void copyAndChangedInput();
    void cancelMediaAndOffice();
    void mixedBatchAndMissingTools();
    void studioModelTargets();
    void mediaExtensions();
};

void CategoryTest::initTestCase()
{
    QVERIFY(fixturesDir.isValid());
    audio = fixturesDir.filePath(u"录音 01.WAV"_s);
    otherAudio = fixturesDir.filePath(u"录音 02.mp3"_s);
    video = fixturesDir.filePath(u"短片.mp4"_s);
    image = fixturesDir.filePath(u"照片.png"_s);
    document = fixturesDir.filePath(u"会议记录.TxT"_s);
    spreadsheet = fixturesDir.filePath(u"项目清单.csv"_s);
    binary = fixturesDir.filePath(u"unknown.exe"_s);
    QVERIFY(fixtures::write(image, fixtures::encoded("png")));
    QVERIFY(fixtures::write(binary, fixtures::encoded("png")));
    QVERIFY(fixtures::write(document, u"会议记录\nHello\n"_s.toUtf8()));
    QVERIFY(fixtures::write(spreadsheet, u"项目,数量\nA,2\nB,3\n"_s.toUtf8()));
    for (const auto &path : { audio, otherAudio, video }) {
        QStringList args{
            u"-nostdin"_s, u"-v"_s,    u"error"_s, u"-n"_s,
            u"-f"_s,       u"lavfi"_s, u"-i"_s,    u"sine=d=1.3:sample_rate=44100"_s
        };
        if (path == video)
            args << u"-f"_s << u"lavfi"_s << u"-i"_s << u"testsrc2=s=160x120:r=15:d=1.3"_s
                 << u"-c:v"_s << u"libvpx-vp9"_s << u"-c:a"_s << u"libopus"_s;
        args << path;
        QCOMPARE(runTool(Tool::Transcode, args, 30000).status, ToolStatus::Ok);
    }
    for (const auto &path : { video, audio, document, image, binary, otherAudio })
        mixed << QUrl::fromLocalFile(path);
}

void CategoryTest::registry()
{
    QSet<QString> known;
    QSet<F> formats;
    for (auto c : { C::Image, C::Audio, C::Video, C::Document, C::Archive, C::Data }) {
        for (const auto &pattern : filePatterns(c)) {
            QVERIFY(pattern.startsWith("*."_L1));
            QVERIFY(!known.contains(pattern));
            known.insert(pattern);
            const auto format = formatForPath(u"Sample."_s + pattern.mid(2).toUpper());
            QCOMPARE(categoryOf(format), c);
            if (format != F::Rar)
                QCOMPARE(formatForSuffix(outputSuffix(format)), format);
            else
                QVERIFY(outputSuffix(format).isEmpty());
            QVERIFY(!formatName(format).isEmpty());
            QVERIFY(!targetsFor(format).isEmpty());
            formats.insert(format);
        }
    }
    QCOMPARE(known.size(), 56);
    QCOMPARE(formats.size(), 49);
    QCOMPARE(filePatterns().size(), known.size());
    QCOMPARE(formatForSuffix(u"heic"_s), F::Unknown);
    QCOMPARE(formatForSuffix(u"M4V"_s), F::Mp4);
    QCOMPARE(formatForSuffix(u"mpg"_s), F::Unknown);
    for (const auto &name :
         { u"noextension", u".jpg", u"bad.zoo", u"report.docm", u"music.m3u8", u"test.png.exe",
           u"file.txt:alt.png", u"book.xlsm", u"bad.mp3 ", u"film.ts" })
        QCOMPARE(formatForPath(QString(name)), F::Unknown);
    const bool complete = !officeTools(DocumentKind::Text).isEmpty()
                          && !officeTools(DocumentKind::Spreadsheet).isEmpty()
                          && !officeTools(DocumentKind::Presentation).isEmpty();
    QCOMPARE(commonTargets({ F::Docx, F::Xlsx, F::Pptx, F::Pdf }),
             complete ? QList<F>{ F::Pdf } : QList<F>{});
    QVERIFY(commonTargets({ F::Mp4, F::Mp3 }).isEmpty());
}

void CategoryTest::mixedFilePicker()
{
    Session s;
    QVERIFY(QFile::copy(image, s.path(u"photo.png"_s)));
    QVERIFY(QFile::copy(audio, s.path(u"recording.wav"_s)));
    QVERIFY(QFile::copy(binary, s.path(u"unnamed.unknown"_s)));
    bool seen = false;
    int options = 0;
    // Both dialogs use their real modal event loops. Guard against an unexpected
    // prompt even when a regression prevents normal acceptance.
    QTimer category;
    connect(&category, &QTimer::timeout, &s.window, [&] {
        auto *dialog = s.window.findChild<CategoryDialog *>();
        if (!dialog || !dialog->isVisible())
            return;
        seen = true;
        options = int(dialog->findChildren<QRadioButton *>().size());
        auto *button = dialog->findChild<QRadioButton *>(u"category%1"_s.arg(int(C::Audio)));
        if (!button) {
            dialog->reject();
            return;
        }
        button->click();
        dialog->accept();
    });
    category.start(15);
    QTimer::singleShot(0, &s.window, [&] {
        auto *picker = s.window.findChild<QFileDialog *>();
        if (!picker)
            return;
        picker->setDirectory(s.dir.path());
        picker->selectNameFilter(picker->nameFilters().last());
        auto *edit = picker->findChild<QLineEdit *>("fileNameEdit");
        if (edit)
            edit->setText(u"\"photo.png\" \"recording.wav\" \"unnamed.unknown\""_s);
        QTimer::singleShot(1500, picker, &QDialog::reject);
        QMetaObject::invokeMethod(picker, "accept", Qt::QueuedConnection);
    });
    s.window.findChild<QPushButton *>("chooseButton")->click();
    QTRY_VERIFY(!s.importer->busy());
    category.stop();
    QVERIFY(seen);
    QCOMPARE(options, 2);
    QCOMPARE(s.source->category(), C::Audio);
    QCOMPARE(s.model->rowCount(), 1);
    QCOMPARE(s.model->index(0, 0).data().toString(), u"recording.wav"_s);
    const auto &results = s.importer->report();
    QCOMPARE(results.inspected, 3);
    QCOMPARE(results.skipped, 2);
    QSet<I> reasons;
    for (const auto &item : results.details)
        reasons.insert(item.issue);
    QVERIFY(reasons.contains(I::OtherCategory));
    QVERIFY(reasons.contains(I::UnknownSuffix));
}

void CategoryTest::mixedImport_data()
{
    QTest::addColumn<int>("category");
    QTest::addColumn<int>("count");
    QTest::addColumn<QString>("target");
    QTest::addColumn<QString>("language");
    for (const auto &id : LanguageManager::languageIds()) {
        QTest::newRow(qPrintable(id + u"-image"_s)) << int(C::Image) << 1 << u"JPEG"_s << id;
        QTest::newRow(qPrintable(id + u"-audio"_s)) << int(C::Audio) << 2 << u"MP3"_s << id;
        QTest::newRow(qPrintable(id + u"-video"_s)) << int(C::Video) << 1 << u"WebM"_s << id;
        QTest::newRow(qPrintable(id + u"-document"_s))
            << int(C::Document) << 1
            << (officeTools(DocumentKind::Text).isEmpty() ? u"TXT"_s : u"PDF"_s) << id;
    }
}

void CategoryTest::mixedImport()
{
    QFETCH(int, category);
    QFETCH(int, count);
    QFETCH(QString, target);
    QFETCH(QString, language);
    Session s;
    s.languages.setLanguage(language);
    const auto result = choose(s, mixed, C(category));
    QCOMPARE(result.dialogs, 1);
    QCOMPARE(result.options, 4);
    QVERIFY(result.confirmed);
    QVERIFY(!result.replacement);
    QCOMPARE(result.title == u"Choose one category"_s, language == u"en"_s);
    QVERIFY(result.labels.join(u' ').contains(u'2'));
    QTRY_VERIFY_WITH_TIMEOUT(!s.importer->busy(), 15000);
    QCOMPARE(int(s.source->category()), category);
    QCOMPARE(s.source->checkedCount(), count);
    QCOMPARE(s.model->rowCount(), count);
    QCOMPARE(s.importer->report().skipped, mixed.size() - count);
    int unknown = 0;
    for (const auto &rejection : s.importer->report().details) {
        if (rejection.issue == I::UnknownSuffix)
            ++unknown;
        else
            QCOMPARE(rejection.issue, I::OtherCategory);
    }
    QCOMPARE(unknown, 1);
    for (int i = 0; i < count; ++i) {
        const auto path = s.model->index(i, 0).data(FileTableModel::PathRole).toString();
        QCOMPARE(int(categoryOf(formatForPath(path))), category);
    }
    auto *combo = s.window.findChild<QComboBox *>("targetCombo");
    QCOMPARE(combo->currentText(), target);
    QVERIFY(combo->isEnabled());
    QVERIFY(s.window.findChild<QAction *>("removeAction")->isEnabled());
    s.window.findChild<QPushButton *>("detailsButton")->click();
    const auto details = s.window.findChild<QPlainTextEdit *>("issueDetails")->toPlainText();
    QVERIFY(details.contains(u"unknown.exe"_s));
    QCOMPARE(details.contains(u"Outside the chosen category"_s), language == u"en"_s);
}

void CategoryTest::cancelAndReplace()
{
    Session s;
    QCOMPARE(choose(s, mixed, C::Unknown).dialogs, 1);
    QVERIFY(!s.importer->busy());
    QCOMPARE(s.model->rowCount(), 0);
    QVERIFY(s.drop({ QUrl::fromLocalFile(image) }));
    QTRY_VERIFY(!s.importer->busy());
    const auto id = s.model->index(0, 0).data(FileTableModel::IdRole);
    // Cancel before any queued classification result can open the dialog.
    QCOMPARE(choose(s, mixed, C::Video, true).dialogs, 0);
    QVERIFY(s.importer->report().canceled);
    QCOMPARE(s.importer->report().added, 0);
    QCOMPARE(s.model->rowCount(), 1);
    QCOMPARE(s.model->index(0, 0).data(FileTableModel::IdRole), id);
    const auto cancel = choose(s, mixed, C::Unknown);
    QCOMPARE(cancel.initial, C::Image);
    QVERIFY(!s.importer->busy());
    QCOMPARE(s.model->index(0, 0).data(FileTableModel::IdRole), id);
    QVERIFY(fixtures::write(s.path(u"broken.mp3"_s), "not sound"));
    const auto failed = choose(s, { QUrl::fromLocalFile(image), s.url(u"broken.mp3"_s) }, C::Audio);
    QVERIFY(failed.replacement);
    QTRY_VERIFY(!s.importer->busy());
    QCOMPARE(s.model->index(0, 0).data(FileTableModel::IdRole), id);
    QCOMPARE(s.importer->report().added, 0);
    const auto next = choose(s, mixed, C::Video);
    QVERIFY(next.replacement);
    QTRY_VERIFY(!s.importer->busy());
    QCOMPARE(s.source->category(), C::Video);
    QCOMPARE(s.model->rowCount(), 1);
    QVERIFY(QFileInfo::exists(image));
    QCOMPARE(s.model->index(0, 0).data(FileTableModel::PathRole).toString(), video);
}

void CategoryTest::singleCategory()
{
    Session s;
    const auto result = choose(s,
                               { QUrl::fromLocalFile(audio), QUrl::fromLocalFile(otherAudio),
                                 QUrl::fromLocalFile(binary) },
                               C::Unknown);
    QCOMPARE(result.dialogs, 0);
    QTRY_VERIFY(!s.importer->busy());
    QCOMPARE(s.source->category(), C::Audio);
    QCOMPARE(s.model->rowCount(), 2);
    QCOMPARE(s.model->headerData(FileTableModel::Dimensions, Qt::Horizontal).toString(),
             u"Duration"_s);
    QCOMPARE(s.model->index(0, FileTableModel::Dimensions).data().toString(), u"00:00:01"_s);
    QCOMPARE(s.importer->report().skipped, 1);
    auto *combo = s.window.findChild<QComboBox *>("targetCombo");
    QCOMPARE(combo->count(), targetsFor(F::Wav).size());
    combo->setCurrentText(u"FLAC"_s);
    QVERIFY(s.drop({ QUrl::fromLocalFile(video) }));
    QTRY_VERIFY(!s.importer->busy());
    QCOMPARE(s.importer->report().added, 0);
    QCOMPARE(s.importer->report().details.first().issue, I::CategoryLocked);
    QCOMPARE(combo->currentText(), u"FLAC"_s);
    QCOMPARE(s.source->checkedCount(), 2);
    s.view->clearSelection();
    s.window.findChild<QAction *>("removeAction")->trigger();
    QCOMPARE(s.model->rowCount(), 0);
    QCOMPARE(combo->count(), 0);
    QVERIFY(s.drop({ QUrl::fromLocalFile(video) }));
    QTRY_VERIFY(!s.importer->busy());
    QCOMPARE(s.source->category(), C::Video);
    QCOMPARE(combo->count(), targetsFor(F::Mp4).size());
    QCOMPARE(combo->currentText(), u"WebM"_s);
    QVERIFY(s.model->index(0, 0).data(Qt::ToolTipRole).toString().contains(u"160 × 120"_s));
}

void CategoryTest::suffixGuard()
{
    Session s;
    const auto original = contents(image);
    QList<QUrl> urls;
    for (const auto &name :
         { u"unknown", u".png", u"photo.xyz", u"file.png.exe", u"file.docm", u"list.m3u8" }) {
        const auto path = s.path(QString(name));
        QVERIFY(fixtures::write(path, original));
        urls << QUrl::fromLocalFile(path);
        QCOMPARE(inspectSource(path).issue, I::UnknownSuffix);
        // Even a low-level successful decode cannot bypass the public output guard.
        const auto decoded = inspectImage(path);
        QCOMPARE(decoded.issue, I::None);
        for (auto target : { F::Png, F::Jpeg }) {
            const ConversionBatch batch{
                target, s.dir.path(), { { 1, decoded.source } }, { path }
            };
            const auto result =
                OutputManager(batch).convert(batch.jobs.first(), std::atomic_bool(false));
            QCOMPARE(result.error, ConversionError::UnsupportedSource);
            QVERIFY(result.output.isEmpty());
        }
    }
    QVERIFY(s.drop(urls));
    QTRY_VERIFY(!s.importer->busy());
    QCOMPARE(s.model->rowCount(), 0);
    QCOMPARE(s.importer->report().skipped, urls.size());
    for (const auto &rejected : s.importer->report().details)
        QCOMPARE(rejected.issue, I::UnknownSuffix);
    for (const auto &name : { u"file.wav", u"file.mp4", u"file.docx", u"file.txt" }) {
        const auto path = s.path(QString(name));
        QVERIFY(fixtures::write(path, original));
        QVERIFY(inspectSource(path).issue != I::None);
    }
    const auto disguised = s.path(u"audio.jpeg"_s);
    QVERIFY(QFile::copy(audio, disguised));
    QVERIFY(inspectSource(disguised).issue != I::None);
    QCOMPARE(inspectSource(disguised, C::Document).issue, I::OtherCategory);
    QVERIFY(!s.window.findChild<QPushButton *>("convertButton")->isEnabled());
}

void CategoryTest::badFilesAndDuplicates()
{
    Session s;
    const auto bad = QByteArray::fromHex("4d5a00000100fffe01020304050607080900");
    for (const auto &pattern : filePatterns()) {
        const auto path = s.path(u"bad"_s + pattern.mid(1));
        QVERIFY(fixtures::write(path, bad));
        const auto checked = inspectSource(path);
        QVERIFY2(checked.issue != I::None, qPrintable(pattern));
    }
    const auto folder = s.path(u"folder.mp4"_s);
    QVERIFY(QDir().mkpath(folder));
    const auto clip = s.path(u"broken.wav"_s);
    QVERIFY(fixtures::write(clip, "RIFF    WAVEfmt "));
    const auto wav = QUrl::fromLocalFile(audio);
    QList<QUrl> urls{ QUrl::fromLocalFile(folder), QUrl::fromLocalFile(clip), wav };
    urls += QList<QUrl>(65, wav);
    urls << QUrl::fromLocalFile(otherAudio);
    QCOMPARE(choose(s, urls, C::Unknown).dialogs, 0);
    QTRY_VERIFY_WITH_TIMEOUT(!s.importer->busy(), 15000);
    const auto &report = s.importer->report();
    QCOMPARE(report.added, 2);
    QCOMPARE(report.duplicates, 65);
    QCOMPARE(report.skipped, 2);
    QCOMPARE(report.details.first().issue, I::Directory);
    QCOMPARE(s.source->category(), C::Audio);
    QCOMPARE(s.model->rowCount(), 2);
    QVERIFY(s.drop({ wav }));
    QTRY_VERIFY(!s.importer->busy());
    QCOMPARE(s.importer->report().duplicates, 1);
    QCOMPARE(s.model->rowCount(), 2);
}

void CategoryTest::officeSettings()
{
    Session s;
    auto *action = s.window.findChild<QAction *>("expansionAction");
    QVERIFY(action && action->isEnabled() && s.window.menuBar()->actions().contains(action));
    QVERIFY(s.window.findChild<QAction *>("officeAction"));
    for (const auto &id : LanguageManager::languageIds()) {
        s.languages.setLanguage(id);
        QString title;
        bool installButton = false, hasStudio = false;
        QTimer::singleShot(0, &s.window, [&] {
            if (auto *dialog = s.window.findChild<ExtensionDialog *>()) {
                title = dialog->windowTitle();
                auto *button = dialog->findChild<QPushButton *>("installOfficeButton");
                installButton = button != nullptr;
                hasStudio = dialog->findChild<QPushButton *>("installStudioButton");
                dialog->reject();
            }
        });
        action->trigger();
        QVERIFY(!title.isEmpty() && hasStudio);
        QCOMPARE(title == u"Expansion Center"_s, id == u"en"_s);
        QVERIFY(!installButton);
        bool statusShown = false;
        QTimer::singleShot(0, &s.window, [&] {
            if (auto *dialog = s.window.findChild<QDialog *>("officeStatusDialog")) {
                statusShown = !dialog->windowTitle().isEmpty()
                              && !dialog->findChild<QPushButton *>("installLocalButton");
                dialog->reject();
            }
        });
        s.window.findChild<QAction *>("officeAction")->trigger();
        QVERIFY(statusShown);
    }
}

void CategoryTest::expansionHints()
{
    Session s;
    const auto host = QDir::searchPaths(u"engineerOfficeRoots"_s);
    const auto extensions = QDir::searchPaths(u"engineerExtensions"_s);
    const auto restore = qScopeGuard([&] {
        QDir::setSearchPaths(u"engineerOfficeRoots"_s, host);
        QDir::setSearchPaths(u"engineerExtensions"_s, extensions);
    });
    QDir::setSearchPaths(u"engineerOfficeRoots"_s, { s.dir.path() });
    QDir::setSearchPaths(u"engineerExtensions"_s, { s.path(u"extensions"_s) });
    auto *prompt = s.window.findChild<QPushButton *>("installSuggestedButton");
    auto *hint = s.window.findChild<QLabel *>("expansionHintLabel");
    auto *clear = s.window.findChild<QAction *>("clearAction");
    QVERIFY(prompt && hint && !prompt->isVisible());
    for (const auto &path : { document, spreadsheet }) {
        QVERIFY(s.drop({ QUrl::fromLocalFile(path) }));
        QTRY_VERIFY(!s.importer->busy());
        QCOMPARE(s.source->rowCount(), 1);
        QVERIFY(!prompt->isVisible());
        clear->trigger();
    }

    const auto slide = QUrl::fromLocalFile(QStringLiteral(LOCAL_TEST_DATA "/slide-rect.odp"));
    QVERIFY(s.drop({ slide }));
    QTRY_VERIFY(!s.importer->busy());
    QVERIFY(hint->text().contains(u"LibreOffice"_s));
    QVERIFY(prompt->isVisible() && prompt->text().contains(u"Check office"_s));
    clear->trigger();
    QVERIFY(!prompt->isVisible());

    // Simulate discovery only. Do not start any Office process on the host.
    QVERIFY(fixtures::write(s.path(u"soffice.com"_s), "fixture"));
    QVERIFY(fixtures::write(s.path(u"soffice.bin"_s), "fixture"));
    QVERIFY(!officeTools(DocumentKind::Presentation).isEmpty());
    QVERIFY(s.drop({ slide }));
    QTRY_VERIFY(!s.importer->busy());
    QCOMPARE(s.source->rowCount(), 1);
    QVERIFY(!prompt->isVisible());
    clear->trigger();

    const auto raw =
        QUrl::fromLocalFile(QStringLiteral(LOCAL_TEST_DATA "/pro-bayer-orientation6.dng"));
    QVERIFY(s.drop({ raw }));
    QTRY_VERIFY(!s.importer->busy());
    QCOMPARE(s.source->rowCount(), 0);
    QVERIFY(prompt->isVisible() && hint->text().contains(u"Studio"_s));
    bool opened = false;
    QTimer::singleShot(0, &s.window, [&] {
        if (auto *dialog = s.window.findChild<ExtensionDialog *>()) {
            opened = true;
            dialog->reject();
        }
    });
    prompt->click();
    QVERIFY(opened);
    QVERIFY(!toolAvailable(Tool::ProImaging));
    QCOMPARE(s.source->rowCount(), 0);
    QVERIFY(s.drop({ QUrl::fromLocalFile(image) }));
    QTRY_VERIFY(!s.importer->busy());
    QCOMPARE(s.source->rowCount(), 1);
    QVERIFY(!prompt->isVisible());
}

void CategoryTest::packageDrop()
{
    Session s;
    const auto extensions = QDir::searchPaths(u"engineerExtensions"_s);
    const auto reset =
        qScopeGuard([&] { QDir::setSearchPaths(u"engineerExtensions"_s, extensions); });
    QDir::setSearchPaths(u"engineerExtensions"_s, { s.path(u"extensions"_s) });
    const auto zip = s.url(u"sample.zip"_s);
    const auto invalid = s.url(u"not Studio.PReX"_s);
    const auto empty = QByteArray::fromHex("504b0506000000000000000000000000000000000000");
    QVERIFY(fixtures::write(zip.toLocalFile(), empty));
    QVERIFY(fixtures::write(invalid.toLocalFile(), empty));
    QCOMPARE(formatForPath(invalid.toLocalFile()), F::Unknown);
    QVERIFY(s.drop({ zip }));
    QTRY_VERIFY(!s.importer->busy());
    QCOMPARE(s.source->category(), C::Archive);
    QCOMPARE(s.source->rowCount(), 1);
    s.window.findChild<QAction *>("clearAction")->trigger();

    // Dropping a package together with ordinary files cannot start installation.
    bool opened = false, errorShown = false;
    QTimer guardDialog;
    connect(&guardDialog, &QTimer::timeout, &s.window, [&] {
        if (auto *dialog = s.window.findChild<ExtensionDialog *>()) {
            opened = true;
            const auto *message = dialog->findChild<QLabel *>("expansionMessage");
            errorShown = message && message->isVisible() && !message->text().isEmpty();
            dialog->reject();
        }
    });
    guardDialog.start(10);
    QVERIFY(s.drop({ invalid, QUrl::fromLocalFile(image) }));
    QTRY_VERIFY(!s.importer->busy());
    QVERIFY(!opened);
    QCOMPARE(s.importer->report().skipped, 1);
    QCOMPARE(s.importer->report().details.first().issue, I::ExpansionPackage);
    QCOMPARE(s.source->category(), C::Image);
    QCOMPARE(s.source->rowCount(), 1);
    const auto id = s.source->index(0, 0).data(FileTableModel::IdRole);
    QVERIFY(s.drop({ invalid }));
    QVERIFY(opened && errorShown);
    QVERIFY(!toolAvailable(Tool::ProImaging));
    QCOMPARE(s.source->rowCount(), 1);
    QCOMPARE(s.source->index(0, 0).data(FileTableModel::IdRole), id);
}

void CategoryTest::expansionRecovery()
{
    const auto zip = qEnvironmentVariable("ENGINEER_STUDIO_TEST_ZIP");
    if (zip.isEmpty())
        QSKIP("Supply Studio to exercise package drops and automatic import retry.");
    Session s;
    const auto previous = QDir::searchPaths(u"engineerExtensions"_s);
    const auto reset =
        qScopeGuard([&] { QDir::setSearchPaths(u"engineerExtensions"_s, previous); });
    const auto root = s.path(u"extensions"_s);
    QDir::setSearchPaths(u"engineerExtensions"_s, { root });
    // A misleading filename must not select the wrong expansion.
    const auto package = s.url(u"Office 试用.PREX"_s);
    QVERIFY(QFile::copy(zip, package.toLocalFile()));
    const auto raw =
        QUrl::fromLocalFile(QStringLiteral(LOCAL_TEST_DATA "/pro-bayer-orientation6.dng"));
    const auto original = QUrl::fromLocalFile(image);
    const auto selected = choose(s, { original, raw, QUrl::fromLocalFile(audio) }, C::Image);
    QVERIFY(selected.confirmed);
    QCOMPARE(s.source->rowCount(), 1);
    const auto id = s.source->index(0, 0).data(FileTableModel::IdRole);
    auto *suggested = s.window.findChild<QPushButton *>("installSuggestedButton");
    QVERIFY(suggested && suggested->isVisible());
    QVERIFY(s.source->setData(s.source->index(0, 0), Qt::Unchecked, Qt::CheckStateRole));

    bool offered = false;
    QTimer::singleShot(0, &s.window, [&] {
        if (auto *dialog = s.window.findChild<ExtensionDialog *>()) {
            auto *button = dialog->findChild<QPushButton *>("installStudioButton");
            offered = button && button->isEnabled() && button->isVisible();
            dialog->reject();
        }
    });
    QVERIFY(s.drop({ package }));
    QVERIFY(offered);
    QVERIFY(!toolAvailable(Tool::ProImaging));
    QCOMPARE(s.source->rowCount(), 1);

    bool unexpectedPicker = false;
    QTimer::singleShot(0, &s.window, [&] {
        auto *dialog = s.window.findChild<ExtensionDialog *>();
        if (!dialog)
            return;
        QTimer::singleShot(15000, dialog, &QDialog::reject);
        QTimer::singleShot(0, dialog, [&] {
            if (auto *picker = s.window.findChild<QFileDialog *>()) {
                unexpectedPicker = true;
                picker->reject();
            }
        });
        dialog->findChild<QPushButton *>("installStudioButton")->click();
    });
    QVERIFY(s.drop({ package }));
    QVERIFY(!unexpectedPicker && toolAvailable(Tool::ProImaging));
    QTRY_COMPARE_WITH_TIMEOUT(s.source->rowCount(), 2, 15000);
    QTRY_VERIFY(!s.importer->busy());
    QCOMPARE(s.source->category(), C::Image);
    QCOMPARE(s.source->index(0, 0).data(FileTableModel::IdRole), id);
    QCOMPARE(s.source->index(0, 0).data(Qt::CheckStateRole).toInt(), int(Qt::Unchecked));
    QCOMPARE(s.source->index(1, 0).data(FileTableModel::PathRole).toString(), raw.toLocalFile());
    QCOMPARE(s.source->checkedCount(), 1);
    QVERIFY(!suggested->isVisible());
    auto *combo = s.window.findChild<QComboBox *>("targetCombo");
    QVERIFY(combo->findData(int(F::Dng)) >= 0);
    s.window.findChild<QAction *>("clearAction")->trigger();

    ExtensionDialog center(&s.window);
    center.show();
    auto *toggle = center.findChild<QPushButton *>("toggleStudioButton");
    auto *remove = center.findChild<QPushButton *>("uninstallStudioButton");
    auto *bar = center.findChild<QProgressBar *>();
    QVERIFY(toggle && remove && bar);
    for (bool enabled : { false, true }) {
        QVERIFY(toggle->isVisible() && toggle->isEnabled());
        toggle->click();
        QTRY_VERIFY_WITH_TIMEOUT(!bar->isVisible(), 15000);
        QCOMPARE(toolAvailable(Tool::ProImaging), enabled);
    }
    for (auto answer : { QMessageBox::Cancel, QMessageBox::Yes }) {
        bool confirmed = false;
        QTimer::singleShot(0, &center, [&] {
            if (auto *question = center.findChild<QMessageBox *>()) {
                confirmed = question->defaultButton() == question->button(QMessageBox::Cancel);
                question->button(answer)->click();
            }
        });
        remove->click();
        QVERIFY(confirmed);
        QTRY_VERIFY_WITH_TIMEOUT(!bar->isVisible(), 15000);
        QCOMPARE(toolAvailable(Tool::ProImaging), answer == QMessageBox::Cancel);
    }
    QVERIFY(!QFileInfo::exists(QDir(root).filePath(u"studio"_s)));
    QVERIFY(QFileInfo::exists(package.toLocalFile()));
}

void CategoryTest::builtInOffice()
{
    const auto host = QDir::searchPaths(u"engineerOfficeRoots"_s);
    const auto extensions = QDir::searchPaths(u"engineerExtensions"_s);
    const auto restore = qScopeGuard([&] {
        QDir::setSearchPaths(u"engineerOfficeRoots"_s, host);
        QDir::setSearchPaths(u"engineerExtensions"_s, extensions);
    });
    Session s;
    QDir::setSearchPaths(u"engineerOfficeRoots"_s, { s.dir.path() });
    QDir::setSearchPaths(u"engineerExtensions"_s, { s.path(u"extensions"_s) });
    QVERIFY(s.drop({ QUrl::fromLocalFile(QStringLiteral(LOCAL_TEST_DATA "/slide-rect.odp")) }));
    QTRY_VERIFY(!s.importer->busy());
    auto *combo = s.window.findChild<QComboBox *>("targetCombo");
    QCOMPARE(combo->count(), 1);
    auto *suggested = s.window.findChild<QPushButton *>("installSuggestedButton");
    QVERIFY(suggested && suggested->isVisible());
    const auto id = s.source->index(0, 0).data(FileTableModel::IdRole);
    bool shown = false;
    QTimer::singleShot(0, &s.window, [&] {
        if (auto *dialog = s.window.findChild<QDialog *>("officeStatusDialog")) {
            shown = true;
            dialog->reject();
        }
    });
    suggested->click();
    QVERIFY(shown);
    QVERIFY(!QDir(extensionsDirectory()).exists());
    QVERIFY(suggested->isVisible());
    QCOMPARE(combo->count(), 1);
    QVERIFY(!choices(combo).contains(u"PDF"_s));
    QVERIFY(fixtures::write(s.path(u"soffice.com"_s), "fixture"));
    QVERIFY(fixtures::write(s.path(u"soffice.bin"_s), "fixture"));
    s.source->setAllChecked(false);
    s.source->setAllChecked(true);
    QTRY_VERIFY(!suggested->isVisible());
    QCOMPARE(s.source->rowCount(), 1);
    QCOMPARE(s.source->index(0, 0).data(FileTableModel::IdRole), id);
    QCOMPARE(combo->count(), 4);
    QVERIFY(choices(combo).contains(u"PDF"_s));
    QCOMPARE(s.source->checkedCount(), 1);
}

void CategoryTest::retiredOfficeControls()
{
    Session s;
    const auto previous = QDir::searchPaths(u"engineerExtensions"_s);
    const auto restore =
        qScopeGuard([&] { QDir::setSearchPaths(u"engineerExtensions"_s, previous); });
    const auto root = s.path(u"extensions"_s);
    QDir::setSearchPaths(u"engineerExtensions"_s, { root });
    const QDir old(root + u"/office"_s);
    QVERIFY(old.mkpath(u"."_s));
    QVERIFY(fixtures::write(old.filePath(u"engineer-office.json"_s),
                            R"({"id":"engineer-office","version":"1.0.0","api":1,"arch":"x64"})"));
    QVERIFY(fixtures::write(old.filePath(u"engineer_office.exe"_s), "unused"));
    QVERIFY(fixtures::write(old.filePath(u"OfficeFilters.json"_s), "unused"));
    QCOMPARE(extensionState(ExtensionKind::Office, root), ExtensionState::Legacy);
    QVERIFY(!toolPath(Tool::MicrosoftOffice).startsWith(root));
    QVERIFY(toolAvailable(Tool::MicrosoftOffice));
    ExtensionDialog center(&s.window);
    QVERIFY(!center.findChild<QPushButton *>("installOfficeButton"));
    QVERIFY(!center.findChild<QPushButton *>("toggleOfficeButton"));
    auto *remove = center.findChild<QPushButton *>("uninstallOfficeButton");
    QVERIFY(remove && remove->isEnabled());
    QCOMPARE(uninstallExtension(ExtensionKind::Office, root), MaintenanceResult::Unsafe);
    QVERIFY(old.exists());
}

void CategoryTest::installStudio()
{
    const auto zip = qEnvironmentVariable("ENGINEER_STUDIO_TEST_ZIP");
    if (zip.isEmpty())
        QSKIP("Supply the Studio ZIP to test installation.");
    const auto extensions = QDir::searchPaths(u"engineerExtensions"_s);
    const auto restore =
        qScopeGuard([&] { QDir::setSearchPaths(u"engineerExtensions"_s, extensions); });
    Session s;
    QDir::setSearchPaths(u"engineerExtensions"_s, { s.path(u"扩展"_s) });
    QVERIFY(s.drop({ QUrl::fromLocalFile(image) }));
    QTRY_VERIFY(!s.importer->busy());
    auto *combo = s.window.findChild<QComboBox *>("targetCombo");
    QVERIFY(combo->findData(int(F::Tiff16)) < 0);
    bool installed = false;
    QTimer::singleShot(0, &s.window, [&] {
        auto *dialog = s.window.findChild<ExtensionDialog *>();
        if (!dialog)
            return;
        auto *install = dialog->findChild<QPushButton *>("installStudioButton");
        auto *bar = dialog->findChild<QProgressBar *>();
        if (!install || !bar) {
            dialog->reject();
            return;
        }
        QTimer::singleShot(0, dialog, [&] {
            if (auto *picker = s.window.findChild<QFileDialog *>()) {
                picker->selectFile(zip);
                QTimer::singleShot(2000, picker, &QDialog::reject);
                QMetaObject::invokeMethod(picker, "accept", Qt::QueuedConnection);
            }
        });
        install->click();
        QElapsedTimer deadline;
        deadline.start();
        while (bar->isVisible() && deadline.elapsed() < 10000)
            QTest::qWait(30);
        installed = !bar->isVisible() && !install->isEnabled() && toolAvailable(Tool::ProImaging);
        dialog->accept();
    });
    s.window.findChild<QAction *>("studioAction")->trigger();
    QVERIFY(installed);
    QVERIFY(combo->findData(int(F::Tiff16)) >= 0);
    QVERIFY(combo->findData(int(F::Png16)) >= 0);
    const auto raw =
        QUrl::fromLocalFile(QStringLiteral(LOCAL_TEST_DATA "/pro-bayer-orientation6.dng"));
    const auto observed = choose(s, { raw, QUrl::fromLocalFile(audio) }, C::Image);
    QCOMPARE(observed.dialogs, 1);
    QTRY_VERIFY_WITH_TIMEOUT(!s.importer->busy(), 10000);
    QCOMPARE(s.source->checkedCount(), 2);
    QCOMPARE(s.source->category(), C::Image);
    QCOMPARE(combo->count(), 20);
    QVERIFY(combo->findData(int(F::Dng)) < 0);
    QVERIFY(combo->findData(int(F::Exr)) >= 0);
    QVERIFY(combo->findData(int(F::TiffPages)) >= 0);
    QVERIFY(combo->findData(int(F::PdfMerge)) >= 0);

    // Only checked files constrain the target list, regardless of row selection.
    QVERIFY(s.source->setData(s.source->index(0, 0), Qt::Unchecked, Qt::CheckStateRole));
    QCOMPARE(combo->count(), 19);
    QVERIFY(combo->findData(int(F::Dng)) >= 0);
    QVERIFY(combo->findData(int(F::Jpeg)) >= 0);
    QVERIFY(combo->findData(int(F::PdfMerge)) < 0);
    QVERIFY(combo->findData(int(F::TiffPages)) < 0);
    combo->setCurrentIndex(combo->findData(int(F::Dng)));
    QList<QUrl> cameras;
    for (const auto &path :
         qEnvironmentVariable("ENGINEER_PRO_SAMPLES").split(u';', Qt::SkipEmptyParts)) {
        const auto format = formatForPath(path);
        if (isRawInput(format) && format != F::Dng)
            cameras.append(QUrl::fromLocalFile(path));
    }
    if (!cameras.isEmpty()) {
        QVERIFY(s.drop(cameras));
        QTRY_VERIFY_WITH_TIMEOUT(!s.importer->busy(), 30000);
        QCOMPARE(s.source->checkedCount(), 1 + cameras.size());
        // Multiple RAW files also allow both batch outputs, while DNG stays available.
        QCOMPARE(combo->count(), 21);
        QVERIFY(combo->findData(int(F::PdfMerge)) >= 0);
        QVERIFY(combo->findData(int(F::TiffPages)) >= 0);
        QCOMPARE(combo->currentData().toInt(), int(F::Dng));
    }
    QVERIFY(s.source->setData(s.source->index(0, 0), Qt::Checked, Qt::CheckStateRole));
    QCOMPARE(combo->count(), 20);
    QVERIFY(combo->findData(int(F::Dng)) < 0);
    QVERIFY(combo->currentIndex() >= 0);
    QVERIFY(combo->currentData().toInt() != int(F::Dng));
}

void CategoryTest::archiveAndPdf()
{
    Session s;
    // A real empty ZIP and an ordinary image must still trigger the category picker.
    const auto archive = s.path(u"sample.zip"_s);
    QVERIFY(fixtures::write(archive,
                            QByteArray::fromHex("504b0506000000000000000000000000000000000000")));
    const auto choicesMade =
        choose(s, { QUrl::fromLocalFile(archive), QUrl::fromLocalFile(image) }, C::Archive);
    QCOMPARE(choicesMade.options, 2);
    QVERIFY(choicesMade.confirmed);
    QTRY_VERIFY(!s.importer->busy());
    QCOMPARE(s.source->category(), C::Archive);
    QCOMPARE(s.source->rowCount(), 1);
    auto *combo = s.window.findChild<QComboBox *>("targetCombo");
    auto *button = s.window.findChild<QPushButton *>("convertButton");
    auto *runner = s.window.findChild<ConversionRunner *>();
    auto *folder = s.window.findChild<QLineEdit *>("folderEdit");
    folder->setText(s.dir.path());
    QCOMPARE(F(combo->currentData().toInt()), F::Extract);
    QVERIFY(combo->findData(int(F::Rar)) < 0);
    QVERIFY(combo->findData(int(F::Gzip)) < 0);
    button->click();
    QTRY_VERIFY(!runner->busy());
    const auto firstOutput = [&] {
        return s.source->index(0, 0).data(FileTableModel::OutputPathRole).toString();
    };
    QVERIFY(QFileInfo(firstOutput()).isDir());
    auto *clear = s.window.findChild<QAction *>("clearAction");
    clear->trigger();
    const auto other = s.path(u"second.png"_s);
    QVERIFY(fixtures::transparentPng(other));
    QVERIFY(s.drop({ QUrl::fromLocalFile(image), QUrl::fromLocalFile(other) }));
    QTRY_VERIFY(!s.importer->busy());
    combo->setCurrentIndex(combo->findData(int(F::PdfMerge)));
    QCOMPARE(F(combo->currentData().toInt()), F::PdfMerge);
    auto *dpi = s.window.findChild<QSpinBox *>("dpiBox");
    QVERIFY(dpi->isVisible());
    dpi->setValue(96);
    s.view->sortByColumn(0, Qt::DescendingOrder);
    button->click();
    QTRY_VERIFY_WITH_TIMEOUT(!runner->busy(), 15000);
    const auto pdf = firstOutput();
    QVERIFY(!pdf.isEmpty());
    QCOMPARE(s.source->index(1, 0).data(FileTableModel::OutputPathRole).toString(), pdf);
    QCOMPARE(inspectSource(pdf).source.pages, 2);
    clear->trigger();
    QVERIFY(s.drop({ QUrl::fromLocalFile(pdf) }));
    QTRY_VERIFY(!s.importer->busy());
    QVERIFY(!s.window.findChild<QPushButton *>("installSuggestedButton")->isVisible());
    combo->setCurrentIndex(combo->findData(int(F::Png)));
    auto *pages = s.window.findChild<QLineEdit *>("pagesEdit");
    QVERIFY(pages->isVisible() && dpi->isVisible());
    pages->setText(u"2"_s);
    button->click();
    QTRY_VERIFY_WITH_TIMEOUT(!runner->busy(), 15000);
    QCOMPARE(QDir(firstOutput()).entryList(QDir::Files), QStringList{ u"page-0002.png"_s });
}

void CategoryTest::dataOptions()
{
    Session s;
    auto *combo = s.window.findChild<QComboBox *>("targetCombo");
    auto *encoding = s.window.findChild<QComboBox *>("encodingCombo");
    auto *line = s.window.findChild<QComboBox *>("lineEndingCombo");
    auto *button = s.window.findChild<QPushButton *>("convertButton");
    auto *runner = s.window.findChild<ConversionRunner *>();
    auto *folder = s.window.findChild<QLineEdit *>("folderEdit");
    auto *title = s.window.findChild<QLabel *>("titleLabel");
    QVERIFY(combo && encoding && line && button && runner && folder && title);
    const auto flat = s.url(u"记录.JSON"_s);
    const auto nested = s.url(u"nested.yaml"_s);
    const auto csv = QUrl::fromLocalFile(spreadsheet);
    QVERIFY(fixtures::write(flat.toLocalFile(), R"([{"id":"007","n":23}])"));
    QVERIFY(fixtures::write(nested.toLocalFile(), "model:\n  id: 2\n"));
    QCOMPARE(choose(s, { csv, flat }, C::Unknown).dialogs, 0);
    QTRY_VERIFY(!s.importer->busy());
    QCOMPARE(s.source->category(), C::Data);
    QCOMPARE(s.source->rowCount(), 2);
    QCOMPARE(title->text(), u"Data converter"_s);
    QVERIFY(choices(combo).contains(u"TSV"_s));
    combo->setCurrentText(u"TSV"_s);
    QVERIFY(encoding->isVisible() && line->isVisible());
    encoding->setCurrentIndex(int(TextEncoding::Utf16LE));
    line->setCurrentIndex(int(LineEnding::LF));
    folder->setText(s.dir.path());
    QVERIFY(button->isEnabled());
    button->click();
    QTRY_VERIFY(!runner->busy());
    for (int i = 0; i < 2; ++i) {
        const auto row = s.source->index(i, 0);
        QCOMPARE(row.data(FileTableModel::StateRole).toInt(), int(ConversionState::Succeeded));
        const auto file = row.data(FileTableModel::OutputPathRole).toString();
        QVERIFY(contents(file).startsWith("\xff\xfe"));
        QCOMPARE(inspectSource(file).issue, I::None);
    }
    QCOMPARE(choose(s, { nested }, C::Unknown).dialogs, 0);
    QTRY_VERIFY(!s.importer->busy());
    QVERIFY(!choices(combo).contains(u"CSV"_s));
    QVERIFY(!choices(combo).contains(u"TSV"_s));
    QVERIFY(s.source->setData(s.source->index(2, 0), Qt::Unchecked, Qt::CheckStateRole));
    QVERIFY(choices(combo).contains(u"CSV"_s));
    s.languages.setLanguage(u"zh_CN"_s);
    QTRY_COMPARE(title->text(), u"数据转换器"_s);
    s.languages.setLanguage(u"zh_TW"_s);
    QTRY_COMPARE(title->text(), u"資料轉換器"_s);
    s.window.findChild<QAction *>("clearAction")->trigger();
    QCOMPARE(choose(s, { csv }, C::Unknown).dialogs, 0);
    QTRY_VERIFY(!s.importer->busy());
    QVERIFY(choices(combo).contains(u"JSON"_s));
    QCOMPARE(choose(s, { flat }, C::Unknown).dialogs, 0);
    QTRY_VERIFY(!s.importer->busy());
    QCOMPARE(s.source->rowCount(), 2);
    QCOMPARE(s.source->category(), C::Data);
    s.window.findChild<QAction *>("clearAction")->trigger();
    auto selected = choose(s, { flat, csv, QUrl::fromLocalFile(image) }, C::Data);
    QCOMPARE(selected.options, 2);
    QVERIFY(selected.confirmed);
    QTRY_VERIFY(!s.importer->busy());
    QCOMPARE(s.source->rowCount(), 2);
    QCOMPARE(s.importer->report().skipped, 1);
    s.window.findChild<QAction *>("clearAction")->trigger();
    QCOMPARE(choose(s, { QUrl::fromLocalFile(document) }, C::Unknown).dialogs, 0);
    QTRY_VERIFY(!s.importer->busy());
    combo->setCurrentText(u"TXT"_s);
    QVERIFY(encoding->isVisible());
    QCOMPARE(encoding->currentIndex(), 0);
    QCOMPARE(line->currentIndex(), 0);
    line->setCurrentIndex(int(LineEnding::CRLF));
    folder->setText(s.dir.path());
    button->click();
    QTRY_VERIFY(!runner->busy());
    const auto row = s.source->index(0, 0);
    QCOMPARE(row.data(FileTableModel::StateRole).toInt(), int(ConversionState::Succeeded));
    QCOMPARE(contents(row.data(FileTableModel::OutputPathRole).toString()),
             u"会议记录\r\nHello\r\n"_s.toUtf8());
}

void CategoryTest::documentOptions()
{
    Session s;
    QCOMPARE(
        choose(s, { QUrl::fromLocalFile(document), QUrl::fromLocalFile(spreadsheet) }, C::Unknown)
            .dialogs,
        0);
    QTRY_VERIFY(!s.importer->busy());
    auto *combo = s.window.findChild<QComboBox *>("targetCombo");
    auto *label = s.window.findChild<QLabel *>("planLabel");
    auto *button = s.window.findChild<QPushButton *>("convertButton");
    auto *runner = s.window.findChild<ConversionRunner *>();
    auto *folder = s.window.findChild<QLineEdit *>("folderEdit");
    QCOMPARE(s.source->category(), C::Document);
    QCOMPARE(s.model->rowCount(), 2);
    QCOMPARE(s.model->headerData(FileTableModel::Dimensions, Qt::Horizontal).toString(),
             u"Document type"_s);
    if (officeTools(DocumentKind::Text).isEmpty()
        || officeTools(DocumentKind::Spreadsheet).isEmpty()) {
        QCOMPARE(combo->count(), 0);
        QVERIFY(!button->isEnabled());
        QVERIFY(label->text().contains(u"Office conversion"_s));
        const int keep = officeTools(DocumentKind::Text).isEmpty() ? 0 : 1;
        QVERIFY(s.source->setData(s.source->index(1 - keep, 0), Qt::Unchecked, Qt::CheckStateRole));
        if (keep == 0) {
            QCOMPARE(combo->count(), 1);
            QVERIFY(label->text().contains(u"Office conversion"_s));
        } else {
            QVERIFY(choices(combo).contains(u"JSON"_s));
            combo->setCurrentText(u"CSV"_s);
        }
        QCOMPARE(combo->currentText(), keep == 0 ? u"TXT"_s : u"CSV"_s);
        folder->setText(s.dir.path());
        QVERIFY(button->isEnabled());
        button->click();
        QTRY_VERIFY(!runner->busy());
        const auto row = s.source->index(keep, 0);
        QCOMPARE(row.data(FileTableModel::StateRole).toInt(), int(ConversionState::Copied));
        QCOMPARE(contents(row.data(FileTableModel::OutputPathRole).toString()),
                 contents(keep == 0 ? document : spreadsheet));
        return;
    }
    QCOMPARE(choices(combo), QStringList{ u"PDF"_s });
    QVERIFY(label->text().contains(u"shared"_s));
    const auto first = s.source->index(0, 0), second = s.source->index(1, 0);
    QVERIFY(s.source->setData(second, Qt::Unchecked, Qt::CheckStateRole));
    QCOMPARE(combo->count(), 6);
    QVERIFY(choices(combo).contains(u"DOCX"_s));
    combo->setCurrentText(u"DOCX"_s);
    QVERIFY(s.source->setData(second, Qt::Checked, Qt::CheckStateRole));
    QCOMPARE(combo->currentText(), u"PDF"_s);
    QVERIFY(s.source->setData(first, Qt::Unchecked, Qt::CheckStateRole));
    QVERIFY(choices(combo).contains(u"JSON"_s));
    QVERIFY(choices(combo).contains(u"XLSX"_s));
    combo->setCurrentText(u"CSV"_s);
    QVERIFY(label->text().contains(u"to copy"_s));
    s.source->setAllChecked(false);
    QVERIFY(!button->isEnabled());
    QVERIFY(!combo->isEnabled());
    s.source->setAllChecked(true);
    QCOMPARE(combo->count(), 1);
    folder->setText(s.dir.path());
    QVERIFY(button->isEnabled());
    button->click();
    QVERIFY(runner->busy());
    QTRY_VERIFY_WITH_TIMEOUT(!runner->busy(), 60000);
    for (int i = 0; i < 2; ++i) {
        const auto idx = s.model->index(i, 0);
        QCOMPARE(idx.data(FileTableModel::StateRole).toInt(), int(ConversionState::Succeeded));
        const auto path = idx.data(FileTableModel::OutputPathRole).toString();
        const auto pdf = inspectSource(path);
        QCOMPARE(pdf.issue, I::None);
        QCOMPARE(pdf.source.format, F::Pdf);
        QVERIFY(pdf.source.pages > 0);
    }
    const auto path = first.data(FileTableModel::OutputPathRole).toString();
    s.window.findChild<QAction *>("clearAction")->trigger();
    QVERIFY(s.drop({ QUrl::fromLocalFile(path) }));
    QTRY_VERIFY(!s.importer->busy());
    QCOMPARE(combo->currentText(), u"TXT"_s);
    QVERIFY(label->text().contains(u"OCR"_s));
    button->click();
    QTRY_VERIFY_WITH_TIMEOUT(!runner->busy(), 30000);
    QVERIFY(contents(s.model->index(0, 0).data(FileTableModel::OutputPathRole).toString())
                .contains("Hello"));
}

void CategoryTest::convert_data()
{
    QTest::addColumn<QString>("input");
    QTest::addColumn<QString>("target");
    QTest::newRow("audio") << audio << u"mp3"_s;
    QTest::newRow("video") << video << u"webm"_s;
    if (!officeTools(DocumentKind::Text).isEmpty())
        QTest::newRow("text") << document << u"docx"_s;
    if (!officeTools(DocumentKind::Spreadsheet).isEmpty())
        QTest::newRow("sheet") << spreadsheet << u"xlsx"_s;
}

void CategoryTest::convert()
{
    QFETCH(QString, input);
    QFETCH(QString, target);
    Session s;
    auto *combo = s.window.findChild<QComboBox *>("targetCombo");
    auto *button = s.window.findChild<QPushButton *>("convertButton");
    auto *runner = s.window.findChild<ConversionRunner *>();
    const auto bytes = contents(input);
    const QDir folder(s.path(u"转换 结果 #1"_s));
    QVERIFY(QDir().mkpath(folder.path()));
    const auto stem = QFileInfo(input).completeBaseName();
    const auto old = folder.filePath(stem + u'.' + target);
    QVERIFY(fixtures::write(old, "do not overwrite"));
    QVERIFY(s.drop({ QUrl::fromLocalFile(input) }));
    QTRY_VERIFY(!s.importer->busy());
    const auto format = formatForSuffix(target);
    combo->setCurrentText(formatName(format));
    QCOMPARE(combo->currentData().toInt(), int(format));
    auto *progress = s.window.findChild<QProgressBar *>("batchProgress");
    QVERIFY(progress && !progress->isVisible());
    QSignalSpy progressEvents(runner, &ConversionRunner::progress);
    s.window.findChild<QLineEdit *>("folderEdit")->setText(folder.path());
    QVERIFY(button->isEnabled());
    button->click();
    QVERIFY(runner->busy());
    QVERIFY(!combo->isEnabled());
    QVERIFY(!s.drop(mixed));
    QVERIFY(!s.window.findChild<QAction *>("officeAction")->isEnabled());
    QVERIFY(!s.window.findChild<QAction *>("expansionAction")->isEnabled());
    QVERIFY(progress->isVisible());
    auto *percent = s.window.findChild<QLabel *>("progressPercent");
    auto *elapsed = s.window.findChild<QLabel *>("progressElapsed");
    QVERIFY(percent && elapsed && elapsed->isVisible());
    QVERIFY(!percent->isVisible());
    QCOMPARE(progress->maximum(), 0);
    QTRY_VERIFY_WITH_TIMEOUT(!runner->busy(), 60000);
    QVERIFY(progress->isVisible() && percent->isVisible());
    QCOMPARE(progress->maximum(), 100);
    QCOMPARE(progress->value(), 100);
    QCOMPARE(percent->text(), u"100%"_s);
    QVERIFY(!elapsed->isVisible());
    QVERIFY(!progressEvents.isEmpty());
    const auto row = s.model->index(0, 0);
    QCOMPARE(row.data(FileTableModel::StateRole).toInt(), int(ConversionState::Succeeded));
    if (categoryOf(format) == C::Document)
        QVERIFY(row.data(Qt::ToolTipRole).toString().contains(u"Converted with"_s));
    const auto output = row.data(FileTableModel::OutputPathRole).toString();
    QCOMPARE(output, folder.filePath(stem + u" (1)."_s + target));
    const auto verified = inspectSource(output);
    QCOMPARE(verified.issue, I::None);
    QCOMPARE(verified.source.format, format);
    QCOMPARE(contents(old), "do not overwrite");
    QCOMPARE(contents(input), bytes);
    QCOMPARE(folder.entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot).size(), 2);
}

void CategoryTest::copyAndChangedInput()
{
    std::atomic_bool stop = false;
    for (const auto &file : { audio, video, document, spreadsheet }) {
        QTemporaryDir source, out;
        const auto name = QFileInfo(file).fileName();
        const auto path = source.filePath(name);
        QVERIFY(QFile::copy(file, path));
        const auto inspected = inspectSource(path);
        QCOMPARE(inspected.issue, I::None);
        const auto &input = inspected.source;
        ConversionBatch batch{ input.format, out.path(), { { 1, input } }, { path } };
        const auto &job = batch.jobs.first();
        const auto result = OutputManager(batch).convert(job, stop);
        QCOMPARE(result.state, ConversionState::Copied);
        QCOMPARE(result.output, out.filePath(name));
        QCOMPARE(contents(result.output), contents(file));
        batch.directory = source.path();
        QCOMPARE(OutputManager(batch).convert(job, stop).state, ConversionState::AlreadyInFolder);
        QVERIFY(fixtures::write(path, "changed"));
        QCOMPARE(OutputManager(batch).convert(job, stop).error, ConversionError::SourceChanged);
        batch.target = targetsFor(input.format).first();
        QCOMPARE(OutputManager(batch).convert(job, stop).error, ConversionError::SourceChanged);
    }
}

void CategoryTest::cancelMediaAndOffice()
{
    Session s;
    const auto clip = s.path(u"长片段.mp4"_s);
    const QStringList args{
        u"-nostdin"_s, u"-v"_s,      u"error"_s,   u"-n"_s,
        u"-f"_s,       u"lavfi"_s,   u"-i"_s,      u"testsrc2=s=960x540:r=24:d=12"_s,
        u"-c:v"_s,     u"libvpx-vp9"_s, u"-deadline"_s, u"realtime"_s, u"-cpu-used"_s, u"8"_s,
        u"-threads"_s, u"3"_s,       clip
    };
    QCOMPARE(runTool(Tool::Transcode, args, 30000).status, ToolStatus::Ok);
    const QDir out(s.path(u"result"_s));
    QVERIFY(out.mkpath(u"."_s));
    auto *runner = s.window.findChild<ConversionRunner *>();
    auto *combo = s.window.findChild<QComboBox *>("targetCombo");
    auto *convert = s.window.findChild<QPushButton *>("convertButton");
    auto *stop = s.window.findChild<QPushButton *>("stopButton");
    s.window.findChild<QLineEdit *>("folderEdit")->setText(out.path());
    for (const auto &path : { clip, document }) {
        if (path == document && officeTools(DocumentKind::Text).isEmpty())
            continue;
        QVERIFY(s.drop({ QUrl::fromLocalFile(path) }));
        QTRY_VERIFY(!s.importer->busy());
        combo->setCurrentText(path == clip ? u"WebM"_s : u"PDF"_s);
        bool canceled = false;
        QObject receiver;
        if (path == clip) {
            connect(runner, &ConversionRunner::progress, &receiver, [&](int value) {
                if (!canceled && value > 0 && value < 100) {
                    const auto *bar = s.window.findChild<QProgressBar *>("batchProgress");
                    QVERIFY(bar->isVisible());
                    QCOMPARE(bar->value(), value);
                    QCOMPARE(s.window.findChild<QLabel *>("progressPercent")->text(),
                             QString::number(value) + u'%');
                    canceled = true;
                    stop->click();
                }
            });
        } else {
            QTimer::singleShot(180, &receiver, [&] {
                canceled = true;
                stop->click();
            });
        }
        convert->click();
        QVERIFY(runner->busy());
        QTRY_VERIFY_WITH_TIMEOUT(!runner->busy(), 15000);
        QVERIFY(canceled);
        QVERIFY(!s.window.findChild<QProgressBar *>("batchProgress")->isVisible());
        QCOMPARE(s.model->index(0, 0).data(FileTableModel::StateRole).toInt(),
                 int(ConversionState::Canceled));
        QVERIFY(out.entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot).isEmpty());
        QVERIFY(QFileInfo::exists(path));
        s.window.findChild<QAction *>("clearAction")->trigger();
        if (path == document && microsoftOfficeAvailable(DocumentKind::Text)) {
            // A cancellation during COM activation must not leave Word busy.
            const auto again = inspectSource(document);
            QCOMPARE(again.issue, I::None);
            ConversionBatch batch{ F::Pdf, out.path(), { { 1, again.source } }, { document } };
            std::atomic_bool stopped = false;
            const auto converted = OutputManager(batch).convert(batch.jobs.first(), stopped);
            QCOMPARE(converted.state, ConversionState::Succeeded);
            QCOMPARE(converted.office, OfficeProvider::Microsoft);
        }
    }
}

void CategoryTest::mixedBatchAndMissingTools()
{
    std::atomic_bool stop = false;
    QTemporaryDir out;
    const auto sound = inspectSource(audio).source;
    const auto movie = inspectSource(video).source;
    ConversionBatch batch{ F::Mp3, out.path(), { { 1, sound }, { 2, movie } }, { audio, video } };
    OutputManager mixedBatch(batch);
    for (const auto &job : batch.jobs)
        QCOMPARE(mixedBatch.convert(job, stop).error, ConversionError::UnsupportedTarget);
    QVERIFY(QDir(out.path()).isEmpty());
    const auto previous = QDir::searchPaths(u"engineerTools"_s);
    const auto reset = qScopeGuard([&] { QDir::setSearchPaths(u"engineerTools"_s, previous); });
    QDir::setSearchPaths(u"engineerTools"_s, { out.path() });
    QCOMPARE(inspectSource(audio).issue, I::MissingTool);
    QCOMPARE(inspectSource(video).issue, I::MissingTool);
    QCOMPARE(inspectSource(document).issue, I::None);
    QCOMPARE(inspectSource(image).issue, I::None);
    QCOMPARE(inspectSource(binary).issue, I::UnknownSuffix);
    QCOMPARE(inspectSource(audio, C::Audio, [] { return true; }).issue, I::Canceled);
}

void CategoryTest::studioModelTargets()
{
    const auto zip = qEnvironmentVariable("ENGINEER_STUDIO_TEST_ZIP");
    if (zip.isEmpty())
        QSKIP("Supply the Studio ZIP to test model targets.");
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto previous = QDir::searchPaths(u"engineerExtensions"_s);
    const auto reset =
        qScopeGuard([&] { QDir::setSearchPaths(u"engineerExtensions"_s, previous); });
    QDir::setSearchPaths(u"engineerExtensions"_s, { dir.path() });

    // Identical suffixes do not imply identical export choices.
    FileTableModel fonts, luts;
    FileSource ttf;
    ttf.path = dir.filePath(u"first.woff2"_s);
    ttf.format = F::Woff2;
    ttf.fontOutline = F::Ttf;
    auto otf = ttf;
    otf.path = dir.filePath(u"second.woff2"_s);
    otf.fontOutline = F::Otf;
    fonts.append({ ttf, otf });
    FileSource volume;
    volume.path = dir.filePath(u"volume.cube"_s);
    volume.format = F::Cube;
    volume.lutDimensions = 3;
    auto ramp = volume;
    ramp.path = dir.filePath(u"ramp.cube"_s);
    ramp.lutDimensions = 1;
    luts.append({ volume, ramp });
    QVERIFY(fonts.checkedTargets().isEmpty());
    QVERIFY(luts.checkedTargets().isEmpty());

    QCOMPARE(installExtension(ExtensionKind::Studio, zip, dir.path()), InstallResult::Installed);
    QCOMPARE(fonts.checkedTargets(), (QList<F>{ F::Woff2, F::Woff }));
    QCOMPARE(luts.checkedTargets(), (QList<F>{ F::Cube }));
    QVERIFY(fonts.setData(fonts.index(1, 0), Qt::Unchecked, Qt::CheckStateRole));
    QVERIFY(luts.setData(luts.index(1, 0), Qt::Unchecked, Qt::CheckStateRole));
    QCOMPARE(fonts.checkedTargets(), (QList<F>{ F::Ttf, F::Woff2, F::Woff }));
    QVERIFY(luts.checkedTargets().contains(F::HaldPng));
    QVERIFY(!luts.checkedTargets().contains(F::Spi1d));

    // A pending or dismissed mixed import must preserve the existing conversion options.
    Session s;
    auto *combo = s.window.findChild<QComboBox *>("targetCombo");
    auto *page = s.window.findChild<QSpinBox *>("tiffBox");
    auto *track = s.window.findChild<QSpinBox *>("trackBox");
    QVERIFY(combo && page && track);
    FileSource pages;
    pages.path = dir.filePath(u"pages.tiff"_s);
    pages.format = F::Tiff;
    pages.studioTiff = true;
    pages.pages = 3;
    s.source->append({ pages });
    combo->setCurrentIndex(combo->findData(int(F::Png)));
    QVERIFY(page->isVisible());
    page->setValue(2);
    QCOMPARE(choose(s, mixed, C::Unknown).dialogs, 1);
    QCOMPARE(page->value(), 2);
    s.source->clear();
    FileSource movie;
    movie.path = video;
    movie.format = F::Mp4;
    movie.subtitleStreams = { 1, 2 };
    s.source->append({ movie });
    combo->setCurrentIndex(combo->findData(int(F::Srt)));
    QVERIFY(track->isVisible());
    track->setValue(2);
    QCOMPARE(choose(s, mixed, C::Unknown).dialogs, 1);
    QCOMPARE(track->value(), 2);

    QDir::setSearchPaths(u"engineerExtensions"_s, { dir.filePath(u"absent"_s) });
    QVERIFY(fonts.checkedTargets().isEmpty());
    QVERIFY(luts.checkedTargets().isEmpty());
}

void CategoryTest::mediaExtensions()
{
    const auto zip = qEnvironmentVariable("ENGINEER_STUDIO_TEST_ZIP");
    if (zip.isEmpty())
        QSKIP("Set the Studio ZIP for combined coverage");
    Session s;
    const auto previous = QDir::searchPaths(u"engineerExtensions"_s);
    const auto reset =
        qScopeGuard([&] { QDir::setSearchPaths(u"engineerExtensions"_s, previous); });
    const auto root = s.path(u"扩展"_s);
    QDir::setSearchPaths(u"engineerExtensions"_s, { root });
    using K = ExtensionKind;
    const auto office = qEnvironmentVariable("ENGINEER_OFFICE_TEST_ZIP");
    if (!office.isEmpty())
        QCOMPARE(installExtension(K::Studio, office, root), InstallResult::InvalidPackage);
    QCOMPARE(installExtension(K::Studio, zip, root), InstallResult::Installed);
    QCOMPARE(installExtension(K::Studio, zip, root), InstallResult::AlreadyInstalled);
    QVERIFY(s.window.findChild<QAction *>("studioAction"));
    for (auto name : { "proImagingAction", "proVideoAction", "proAudioAction", "vectorAction" })
        QVERIFY(!s.window.findChild<QAction *>(name));
    for (auto tool : { Tool::ProImaging, Tool::ProVideo, Tool::ProAudio, Tool::Vector,
                       Tool::Subtitle, Tool::Color, Tool::Fonts })
        QVERIFY(toolAvailable(tool));
    QCOMPARE(toolPath(Tool::ProVideo), toolPath(Tool::ProAudio));
    auto *combo = s.window.findChild<QComboBox *>("targetCombo");
    auto *bits = s.window.findChild<QComboBox *>("audioBitsCombo");
    auto *rate = s.window.findChild<QComboBox *>("audioRateCombo");
    auto *dpi = s.window.findChild<QSpinBox *>("vectorDpiBox");
    auto *clear = s.window.findChild<QAction *>("clearAction");
    auto *runner = s.window.findChild<ConversionRunner *>();
    auto *convert = s.window.findChild<QPushButton *>("convertButton");
    // An identical suffix can represent either a still image or a video.
    const auto still = s.url(u"still.gif"_s), motion = s.url(u"motion.gif"_s);
    QVERIFY(fixtures::write(still.toLocalFile(), fixtures::gif()));
    // Use timed frames. The tiny reader fixture has no delay and probes as one packet.
    QCOMPARE(runTool(Tool::ProVideo,
                     { u"-nostdin"_s, u"-v"_s, u"error"_s, u"-n"_s, u"-i"_s, video, u"-an"_s,
                       u"-c:v"_s, u"gif"_s, motion.toLocalFile() },
                     30000)
                 .status,
             ToolStatus::Ok);
    const auto images = choose(s, { still, motion }, C::Image);
    QCOMPARE(images.dialogs, 1);
    QCOMPARE(images.options, 2);
    QVERIFY(images.confirmed);
    QCOMPARE(s.source->category(), C::Image);
    QCOMPARE(s.source->rowCount(), 1);
    QCOMPARE(s.source->index(0, 0).data(FileTableModel::PathRole).toString(),
             still.toLocalFile());
    QCOMPARE(s.importer->report().details.size(), 1);
    QCOMPARE(s.importer->report().details.first().issue, I::OtherCategory);
    const auto animations = choose(s, { motion, still }, C::Video);
    QCOMPARE(animations.dialogs, 1);
    QCOMPARE(animations.options, 2);
    QVERIFY(animations.confirmed && animations.replacement);
    QCOMPARE(s.source->category(), C::Video);
    QCOMPARE(s.source->rowCount(), 1);
    QCOMPARE(s.source->index(0, 0).data(FileTableModel::PathRole).toString(),
             motion.toLocalFile());
    QCOMPARE(s.importer->report().details.size(), 1);
    QCOMPARE(s.importer->report().details.first().issue, I::OtherCategory);
    clear->trigger();
    const auto svg = u"图.svg"_s, sub = u"字幕.srt"_s;
    const QByteArray drawing =
        R"(<svg xmlns="http://www.w3.org/2000/svg" width="100" height="50"><rect width="20" height="30" fill="blue"/></svg>)";
    QVERIFY(fixtures::write(s.path(svg), drawing));
    QVERIFY(fixtures::write(s.path(sub), "1\n00:00:01,000 --> 00:00:03,000\nText\n"));
    const auto selection = choose(s,
                                  { s.url(svg), s.url(sub), QUrl::fromLocalFile(image),
                                    QUrl::fromLocalFile(video), QUrl::fromLocalFile(audio) },
                                  C::Subtitle);
    QVERIFY(selection.confirmed);
    QCOMPARE(selection.options, 5);
    QTRY_VERIFY(!s.importer->busy());
    QCOMPARE(s.source->rowCount(), 1);
    QCOMPARE(s.source->category(), C::Subtitle);
    QCOMPARE(combo->count(), 5);
    QVERIFY(combo->findData(int(F::Lrc)) >= 0);
    clear->trigger();
    QVERIFY(s.drop({ s.url(svg) }));
    QTRY_VERIFY(!s.importer->busy());
    QCOMPARE(s.source->category(), C::Vector);
    combo->setCurrentIndex(combo->findData(int(F::Png)));
    QVERIFY(dpi->isVisible());
    combo->setCurrentIndex(combo->findData(int(F::Pdf)));
    QVERIFY(combo->currentIndex() >= 0);
    QVERIFY(!dpi->isVisible());
    clear->trigger();
    QVERIFY(s.drop({ QUrl::fromLocalFile(video) }));
    QTRY_VERIFY(!s.importer->busy());
    QCOMPARE(s.source->category(), C::Video);
    QVERIFY(combo->findData(int(F::Av1Mp4)) >= 0);
    QVERIFY(combo->findData(int(F::AnimWebP)) >= 0);
    QCOMPARE(combo->findData(int(F::Srt)), -1);
    clear->trigger();
    QVERIFY(s.drop({ QUrl::fromLocalFile(audio) }));
    QTRY_VERIFY(!s.importer->busy());
    QCOMPARE(s.source->category(), C::Audio);
    combo->setCurrentIndex(combo->findData(int(F::Wav)));
    QVERIFY(bits->isVisible() && rate->isVisible());
    bits->setCurrentIndex(bits->findData(24));
    rate->setCurrentIndex(rate->findData(96000));
    s.window.findChild<QLineEdit *>("folderEdit")->setText(s.dir.path());
    QVERIFY(convert->isEnabled());
    convert->click();
    QTRY_VERIFY_WITH_TIMEOUT(!runner->busy(), 20000);
    const auto row = s.source->index(0, 0);
    QCOMPARE(row.data(FileTableModel::StateRole).toInt(), int(ConversionState::Succeeded));
    const auto output = inspectSource(row.data(FileTableModel::OutputPathRole).toString());
    QCOMPARE(output.issue, I::None);
    QCOMPARE(output.source.audioBits, 24);
    QCOMPARE(output.source.sampleRate, 96000);
    clear->trigger();
    const auto cube = u"switch.cube"_s;
    QVERIFY(fixtures::write(
        s.path(cube), "LUT_3D_SIZE 2\n0 0 0\n0 0 1\n0 1 0\n0 1 1\n1 0 0\n1 0 1\n1 1 0\n1 1 1\n"));
    const auto one = u"negative.spi1d"_s;
    QVERIFY(
        fixtures::write(s.path(one), "Version 1\nFrom 0 1\nLength 2\nComponents 1\n{\n1\n0\n}\n"));
    const auto pfm = u"linear.pfm"_s;
    const float pixel[]{ 2.f, 1.f, 0.25f };
    QVERIFY(fixtures::write(
        s.path(pfm), QByteArray("PF\n1 1\n-1\n")
                         + QByteArray(reinterpret_cast<const char *>(pixel), sizeof(pixel))));
    QVERIFY(fixtures::write(s.path(u"invalid.woff2"_s), "bad"));
    const auto choice = choose(s, { s.url(cube), s.url(pfm), s.url(u"invalid.woff2"_s) }, C::Color);
    QVERIFY(choice.confirmed);
    QCOMPARE(choice.options, 3);
    QTRY_VERIFY(!s.importer->busy());
    QCOMPARE(s.source->category(), C::Color);
    QCOMPARE(s.source->rowCount(), 1);
    QVERIFY(combo->findData(int(F::HaldPng)) >= 0);
    QVERIFY(combo->findData(int(F::Spi1d)) < 0);
    QVERIFY(s.drop({ s.url(one) }));
    QTRY_VERIFY(!s.importer->busy());
    QCOMPARE(s.source->rowCount(), 2);
    QCOMPARE(combo->count(), 1);
    QCOMPARE(combo->currentData().toInt(), int(F::Cube));
    clear->trigger();
    QVERIFY(s.drop({ s.url(pfm) }));
    QTRY_VERIFY(!s.importer->busy());
    auto *tone = s.window.findChild<QComboBox *>("toneCombo");
    auto *ev = s.window.findChild<QDoubleSpinBox *>("exposureBox");
    auto *lut = s.window.findChild<QLineEdit *>("lutEdit");
    combo->setCurrentIndex(combo->findData(int(F::Pfm)));
    QVERIFY(ev->isVisible() && !tone->isVisible() && !lut->isVisible());
    ev->setValue(-1.0);
    combo->setCurrentIndex(combo->findData(int(F::Png16)));
    QVERIFY(tone->isVisible() && lut->isVisible());
    tone->setCurrentIndex(1);
    lut->setText(s.path(cube));
    convert->click();
    QTRY_VERIFY_WITH_TIMEOUT(!runner->busy(), 15000);
    const auto converted = s.source->index(0, 0);
    QCOMPARE(converted.data(FileTableModel::StateRole).toInt(), int(ConversionState::Succeeded));
    QImage graded(converted.data(FileTableModel::OutputPathRole).toString());
    QCOMPARE(graded.size(), QSize(1, 1));
    QVERIFY(graded.pixelColor(0, 0).blue() > graded.pixelColor(0, 0).red());
    clear->trigger();
    QVERIFY(lut->text().isEmpty());
    QCOMPARE(ev->value(), 0.0);
    QCOMPARE(tone->currentIndex(), 0);
}
QTEST_MAIN(CategoryTest)
#include "tst_Categories.moc"
