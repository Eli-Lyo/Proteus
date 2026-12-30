#include "ui/LanguageManager.h"
#include "ui/windows/MainWindow.h"

#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QFile>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QStatusBar>
#include <QTableView>
#include <QTemporaryDir>
#include <QTest>
#include <QTextBrowser>
#include <QTranslator>

#include <algorithm>

using namespace Qt::StringLiterals;

class MainWindowTest final : public QObject {
    Q_OBJECT

private slots:
    void firstLaunch();
    void switchLanguages();
    void keyboardSelection();
    void restoreLanguage_data();
    void restoreLanguage();
    void unavailableLanguage();
    void unwritableSettings();
};

void MainWindowTest::firstLaunch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(u"settings.ini"_s), QSettings::IniFormat);
    LanguageManager languages(settings);
    MainWindow window(languages, settings);
    window.setAttribute(Qt::WA_DontShowOnScreen);
    window.show();

    QVERIFY(window.isVisible());
    QVERIFY(!window.grab().isNull());
    QCOMPARE(languages.currentId(), u"en"_s);
    QVERIFY(languages.warning().isEmpty());
    QCOMPARE(window.windowTitle(), u"Proteus"_s);
    const auto logo = window.windowIcon();
    for (int side : { 16, 32, 48, 256 })
        QVERIFY(logo.availableSizes().contains(QSize(side, side)));
    const auto labels = window.statusBar()->findChildren<QLabel *>();
    QVERIFY(std::any_of(labels.cbegin(), labels.cend(), [](auto *label) {
        return label->text() == QStringLiteral("v" EXPECTED_VERSION);
    }));

    auto *title = window.findChild<QLabel *>("titleLabel");
    auto *image = window.findChild<QLabel *>("emptyIcon");
    auto *button = window.findChild<QPushButton *>("languageButton");
    auto *view = window.findChild<QTableView *>("fileView");
    QVERIFY(title && image && button && view);
    QCOMPARE(title->text(), u"File converter"_s);
    QVERIFY(image->isVisible());
    QVERIFY(!image->pixmap().isNull());
    QCOMPARE(image->pixmap().toImage(),
             logo.pixmap(QSize(72, 72), window.devicePixelRatioF()).toImage());
    QVERIFY(!button->icon().pixmap(button->iconSize()).isNull());
    QCOMPARE(button->text(), u"English"_s);
    QCOMPARE(view->model()->rowCount(), 0);
    QCOMPARE(view->model()->columnCount(), 6);

    auto *exit = window.findChild<QAction *>("exitAction");
    QVERIFY(exit);
    exit->trigger();
    QVERIFY(!window.isVisible());
    QVERIFY(!QFile::exists(settings.fileName()));
}

void MainWindowTest::switchLanguages()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(u"settings.ini"_s), QSettings::IniFormat);
    LanguageManager languages(settings);
    MainWindow window(languages, settings);
    window.setAttribute(Qt::WA_DontShowOnScreen);
    window.show();

    auto *settingsMenu = window.findChild<QMenu *>("settingsMenu");
    auto *about = window.findChild<QAction *>("aboutAction");
    auto *menu = window.findChild<QMenu *>("languageMenu");
    auto *remove = window.findChild<QAction *>("removeAction");
    auto *button = window.findChild<QPushButton *>("languageButton");
    auto *title = window.findChild<QLabel *>("titleLabel");
    auto *view = window.findChild<QTableView *>("fileView");
    QVERIFY(settingsMenu && menu && button && title && view && remove);
    QVERIFY(about && settingsMenu->actions().contains(about));
    QVERIFY(settingsMenu->actions().contains(menu->menuAction()));
    QCOMPARE(button->menu(), menu);

    const auto actions = menu->actions();
    QCOMPARE(actions.size(), 3);
    const QStringList ids = { u"zh_CN"_s, u"zh_TW"_s, u"en"_s };
    const auto *model = view->model();
    auto *state = window.findChild<QWidget *>("emptyState");
    QVERIFY(state);
    window.resize(window.minimumSizeHint());

    QStringList labels;
    for (auto *action : actions)
        labels << action->text();
    QCOMPARE(labels.at(2), u"English"_s);
    QVERIFY(labels.at(0) != labels.at(1));

    for (qsizetype index = 0; index < ids.size(); ++index) {
        const auto &id = ids.at(index);
        auto *action = actions.at(index);
        QCOMPARE(action->data().toString(), id);
        action->trigger();

        QTranslator catalog;
        if (id != u"en"_s) {
            QVERIFY(catalog.load(u":/i18n/app_%1.qm"_s.arg(id)));
            QCOMPARE(action->text(), catalog.translate("LanguageManager", "English"));
            QVERIFY(!catalog.translate("QPlatformTheme", "Cancel").isEmpty());
        }
        const auto expected = [&](const char *source, const char *context = "MainWindow") {
            return id == u"en"_s ? QString::fromLatin1(source) : catalog.translate(context, source);
        };
        QCOMPARE(title->text(), expected("File converter"));
        QCOMPARE(languages.currentId(), id);
        QVERIFY(languages.warning().isEmpty());
        QCOMPARE(settings.value(u"ui/language"_s).toString(), id);
        QCOMPARE(button->text(), labels.at(index));
        QCOMPARE(button->toolTip(), expected("Change display language"));
        QCOMPARE(remove->text(), expected("Remove checked"));
        QCOMPARE(remove->toolTip(),
                 expected("Remove checked files from the queue. Files on disk are kept."));
        QCOMPARE(settingsMenu->title(), expected("&Settings"));
        QCOMPARE(about->text(), expected("About Proteus"));
        about->trigger();
        auto *box = window.findChild<QMessageBox *>("aboutProteus");
        QVERIFY(box && box->isVisible());
        QCOMPARE(box->windowTitle(), about->text());
        QVERIFY(!box->iconPixmap().isNull());
        QCOMPARE(box->iconPixmap().toImage(),
                 window.windowIcon().pixmap(QSize(64, 64), window.devicePixelRatioF()).toImage());
        QVERIFY(box->text().contains(QStringLiteral("v" EXPECTED_VERSION)));
        QVERIFY(box->text().contains(u"href=\"https://github.com/Eli-Lyo\">Eli-Lyo</a>"_s));
        QVERIFY(box->informativeText().contains(expected(
            "The official app, expansions and updates will always be free of charge. "
            "All Proteus source code is open.")));
        QVERIFY(box->informativeText().contains(u"GPL-3.0-only"_s));
        QVERIFY(box->detailedText().contains(u"Proteus was originally created by Eli-Lyo"_s));
        QVERIFY(box->detailedText().contains(u"https://github.com/Eli-Lyo"_s));
        QVERIFY(!box->detailedText().contains(u"**Original creator"_s));
        QVERIFY(box->detailedText().contains(u"GNU GENERAL PUBLIC LICENSE"_s));
        QVERIFY(box->detailedText().contains(u"END OF TERMS AND CONDITIONS"_s));
        box->accept();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        auto *licenses = window.findChild<QAction *>("licensesAction");
        QVERIFY(licenses && settingsMenu->actions().contains(licenses));
        licenses->trigger();
        auto *reader = window.findChild<QDialog *>("licenseDialog");
        QVERIFY(reader && reader->isVisible());
        QCOMPARE(reader->windowTitle(), expected("Third-party licenses", "LicenseDialog"));
        auto *docs = reader->findChild<QComboBox *>();
        auto *viewText = reader->findChild<QTextBrowser *>();
        auto *query = reader->findChild<QLineEdit *>();
        QVERIFY(docs && query && viewText && !viewText->openExternalLinks());
        QCOMPARE(docs->count(), 14);
        for (int doc = 0; doc < docs->count(); ++doc) {
            docs->setCurrentIndex(doc);
            QVERIFY2(viewText->toPlainText().size() > 500, qPrintable(docs->currentText()));
        }
        query->setText(u"GNU LESSER GENERAL PUBLIC LICENSE"_s);
        QTest::keyClick(query, Qt::Key_Return);
        QCOMPARE(viewText->textCursor().selectedText(), query->text());
        reader->reject();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QCOMPARE(menu->title(), expected("&Language"));
        QCOMPARE(window.statusBar()->currentMessage(), expected("0 files"));
        QCOMPARE(view->model(), model);
        QCOMPARE(model->headerData(0, Qt::Horizontal).toString(),
                 expected("File name", "engineer::FileTableModel"));
        QCOMPARE(model->headerData(5, Qt::Horizontal).toString(),
                 expected("Status", "engineer::FileTableModel"));
        for (qsizetype i = 0; i < actions.size(); ++i) {
            QCOMPARE(actions.at(i)->isChecked(), i == index);
            QCOMPARE(actions.at(i)->text(), labels.at(i));
        }
        QCoreApplication::processEvents();
        QCOMPARE(title->text(), expected("File converter"));
        QVERIFY(view->viewport()->rect().contains(state->geometry()));
    }
}

void MainWindowTest::keyboardSelection()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(u"settings.ini"_s), QSettings::IniFormat);
    LanguageManager languages(settings);
    MainWindow window(languages, settings);
    window.setAttribute(Qt::WA_DontShowOnScreen);
    window.show();

    auto *menu = window.findChild<QMenu *>("languageMenu");
    QVERIFY(menu);
    menu->setAttribute(Qt::WA_DontShowOnScreen);
    menu->popup(window.mapToGlobal(QPoint()));
    QTRY_VERIFY(menu->isVisible());
    const auto actions = menu->actions();
    QCOMPARE(actions.size(), 3);
    menu->setActiveAction(actions.first());
    QTest::keyClick(menu, Qt::Key_Down);
    QCOMPARE(menu->activeAction(), actions.at(1));
    QTest::keyClick(menu, Qt::Key_Return);
    QTRY_COMPARE(languages.currentId(), u"zh_TW"_s);
    QVERIFY(!menu->isVisible());
}

void MainWindowTest::restoreLanguage_data()
{
    QTest::addColumn<QString>("id");
    QTest::newRow("simplified") << u"zh_CN"_s;
    QTest::newRow("traditional") << u"zh_TW"_s;
    QTest::newRow("english") << u"en"_s;
}

void MainWindowTest::restoreLanguage()
{
    QFETCH(QString, id);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(u"settings.ini"_s);
    {
        QSettings settings(path, QSettings::IniFormat);
        LanguageManager languages(settings);
        languages.setLanguage(id);
    }
    QFile file(path);
    QVERIFY(file.open(QIODevice::ReadOnly));
    QVERIFY(file.readAll().contains(id.toUtf8()));
    file.close();

    QSettings restored(path, QSettings::IniFormat);
    LanguageManager languages(restored);
    MainWindow window(languages, restored);
    QCOMPARE(languages.currentId(), id);
    auto *button = window.findChild<QPushButton *>("languageButton");
    QVERIFY(button);
    QCOMPARE(button->text(), languages.nativeName(id));
    QCOMPARE(window.statusBar()->currentMessage() == u"0 files"_s, id == u"en"_s);
}

void MainWindowTest::unavailableLanguage()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(u"settings.ini"_s), QSettings::IniFormat);
    settings.setValue(u"ui/language"_s, u"unsupported"_s);
    LanguageManager languages(settings);
    MainWindow window(languages, settings);
    QCOMPARE(languages.currentId(), u"en"_s);
    QVERIFY(!languages.warning().isEmpty());
    QCOMPARE(window.statusBar()->currentMessage(), languages.warning());
    languages.setLanguage(u"zh_TW"_s);
    QCOMPARE(languages.currentId(), u"zh_TW"_s);
    QVERIFY(languages.warning().isEmpty());
}

void MainWindowTest::unwritableSettings()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    // A directory in place of an INI file fails even for an administrator.
    QSettings settings(directory.path(), QSettings::IniFormat);
    LanguageManager languages(settings);
    MainWindow window(languages, settings);
    languages.setLanguage(u"zh_CN"_s);
    QCOMPARE(languages.currentId(), u"zh_CN"_s);
    QVERIFY(!languages.warning().isEmpty());
    QCOMPARE(window.statusBar()->currentMessage(), languages.warning());
}

QTEST_MAIN(MainWindowTest)
#include "tst_MainWindow.moc"
