// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#pragma once

#include <QElapsedTimer>
#include <QList>
#include <QMainWindow>
#include <QTimer>
#include <QUrl>

#include <memory>
#include <optional>

class LanguageManager;
class QCheckBox;
class QSettings;

namespace engineer {
class FileTableModel;
class FileImporter;
class ConversionRunner;
struct ConversionResult;
enum class FileFormat;
enum class ImportIssue;
enum class ExtensionKind;
} // namespace engineer

namespace Ui {
class MainWindow;
}

class MainWindow final : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(LanguageManager &languages, QSettings &settings, QWidget *parent = nullptr);
    ~MainWindow() override;

protected:
    bool event(QEvent *event) override;
    void changeEvent(QEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private:
    void setUpTable();
    void fitNameColumn();
    void positionCheckAll();
    void updateEmptyIcon();
    void refreshLanguage();
    void showAbout();
    void showOfficeStatus();
    void chooseFiles();
    void importUrls(const QList<QUrl> &urls, bool retryStudio = false);
    void openExpansions(std::optional<engineer::ExtensionKind> focus = {},
                        const QString &package = {}, bool suggested = false);
    void updateExpansionHint();
    void removeChecked();
    void updateQueue();
    void updateImport();
    void updateDetails();
    void setUpConversion();
    void updateTargets();
    void updateConversion();
    void startConversion();
    void updateProgress(int value);
    void updateElapsed();
    void applyResult(const engineer::ConversionResult &result);
    void finishConversion();
    QString outputDirectory() const;
    engineer::FileFormat targetFormat() const;
    bool blockDrop();
    static QString issueText(engineer::ImportIssue issue);

    std::unique_ptr<Ui::MainWindow> m_ui;
    LanguageManager &m_languages;
    QSettings &m_settings;
    engineer::FileTableModel *m_files;
    engineer::FileImporter *m_importer;
    engineer::ConversionRunner *m_runner;
    QElapsedTimer m_timer;
    QTimer m_elapsedTimer;
    QString m_batchDirectory;
    struct BatchStats {
        int total = 0;
        int converted = 0;
        int failed = 0;
        int copied = 0;
        int alreadyInFolder = 0;
        int completed = 0;
        qint64 elapsedMs = 0;
    } m_stats;
    QCheckBox *m_checkAll = nullptr;
    bool m_replaceOnFirstItem = false;
    bool m_formatsDirty = true;
    bool m_hintDismissed = false;
    std::optional<engineer::ExtensionKind> m_suggestion;
};
