// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#include "MainWindow.h"

#include "CategoryDialog.h"
#include "ExtensionDialog.h"
#include "LicenseDialog.h"
#include "app/ConversionRunner.h"
#include "app/FileImporter.h"
#include "engines/FileEngine.h"
#include "engines/color/Color.h"
#include "platform/OfficeTools.h"
#include "ui/LanguageManager.h"
#include "ui/models/FileTableModel.h"
#include "ui_MainWindow.h"

#include <QActionGroup>
#include <QCheckBox>
#include <QDesktopServices>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHeaderView>
#include <QIcon>
#include <QLabel>
#include <QLocale>
#include <QMap>
#include <QMessageBox>
#include <QMimeData>
#include <QScrollBar>
#include <QSettings>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSortFilterProxyModel>
#include <QTextDocument>
#include <QVBoxLayout>

#include <algorithm>

using engineer::Category;
using engineer::CategoryDialog;
using engineer::ConversionResult;
using engineer::ConversionRunner;
using engineer::ConversionState;
using engineer::FileFormat;
using engineer::FileImporter;
using engineer::FileTableModel;
using engineer::ImportIssue;

MainWindow::MainWindow(LanguageManager &languages, QSettings &settings, QWidget *parent)
    : QMainWindow(parent)
    , m_ui(std::make_unique<Ui::MainWindow>())
    , m_languages(languages)
    , m_settings(settings)
    , m_files(new FileTableModel(this))
    , m_importer(new FileImporter(this))
    , m_runner(new ConversionRunner(this))
{
    m_ui->setupUi(this);
    setAcceptDrops(true);

    auto font = m_ui->titleLabel->font();
    font.setPointSizeF(font.pointSizeF() * 1.45);
    m_ui->titleLabel->setFont(font);
    font.setPointSizeF(m_ui->emptyHeading->font().pointSizeF() * 1.2);
    m_ui->emptyHeading->setFont(font);
    setUpTable();
    setUpConversion();

    m_ui->addButton->setDefaultAction(m_ui->addAction);
    m_ui->removeButton->setDefaultAction(m_ui->removeAction);
    m_ui->clearButton->setDefaultAction(m_ui->clearAction);
    connect(m_ui->addAction, &QAction::triggered, this, &MainWindow::chooseFiles);
    connect(m_ui->chooseButton, &QPushButton::clicked, m_ui->addAction, &QAction::trigger);
    connect(m_ui->removeAction, &QAction::triggered, this, &MainWindow::removeChecked);
    connect(m_ui->clearAction, &QAction::triggered, this, [this] {
        m_files->clear();
        m_importer->reset();
    });
    connect(m_ui->exitAction, &QAction::triggered, this, &QWidget::close);
    connect(m_ui->aboutAction, &QAction::triggered, this, &MainWindow::showAbout);
    connect(m_ui->licensesAction, &QAction::triggered, this, [this] {
        auto *dialog = new LicenseDialog(this);
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->open();
    });
    using K = engineer::ExtensionKind;
    connect(m_ui->expansionAction, &QAction::triggered, this, [this] { openExpansions(); });
    connect(m_ui->officeAction, &QAction::triggered, this, &MainWindow::showOfficeStatus);
    connect(m_ui->studioAction, &QAction::triggered, this, [this] { openExpansions(K::Studio); });
    connect(m_ui->installSuggestedButton, &QPushButton::clicked, this, [this] {
        if (m_suggestion == K::Office)
            showOfficeStatus();
        else if (m_suggestion == K::Studio)
            openExpansions(K::Studio, {}, true);
    });
    connect(m_ui->dismissExpansionButton, &QPushButton::clicked, this, [this] {
        m_hintDismissed = true;
        updateExpansionHint();
    });
    connect(m_ui->cancelButton, &QPushButton::clicked, m_importer, &FileImporter::cancel);
    connect(m_ui->dismissButton, &QPushButton::clicked, m_importer, &FileImporter::reset);
    connect(m_ui->detailsButton, &QPushButton::toggled, this, &MainWindow::updateDetails);
    connect(m_importer, &FileImporter::sourcesReady, this,
            [this](const QList<engineer::FileSource> &sources) {
                if (m_replaceOnFirstItem && !sources.isEmpty()) {
                    m_replaceOnFirstItem = false;
                    m_files->clear();
                }
                m_files->append(sources);
            });
    connect(m_importer, &FileImporter::stateChanged, this, &MainWindow::updateImport);

    auto *group = new QActionGroup(this);
    for (const auto &id : LanguageManager::languageIds()) {
        auto *action = m_ui->languageMenu->addAction(m_languages.nativeName(id));
        action->setData(id);
        action->setCheckable(true);
        group->addAction(action);
    }
    connect(group, &QActionGroup::triggered, this,
            [this](const QAction *action) { m_languages.setLanguage(action->data().toString()); });
    m_ui->languageButton->setMenu(m_ui->languageMenu);
    // Refresh together even when Qt queues LanguageChange after a menu closes.
    connect(&m_languages, &LanguageManager::languageChanged, this, &MainWindow::refreshLanguage);

    auto *buildLabel = new QLabel(QStringLiteral("v" ENGINEER_VERSION), this);
    buildLabel->setContentsMargins(8, 0, 8, 0);
    statusBar()->addPermanentWidget(buildLabel);
    refreshLanguage();
}

MainWindow::~MainWindow()
{
    // QWidget hides its children after derived members have been destroyed. Hiding
    // the header can still emit geometry changes that use the generated UI object.
    auto *view = m_ui->fileView;
    disconnect(view->horizontalHeader(), nullptr, this, nullptr);
    disconnect(view->horizontalScrollBar(), nullptr, this, nullptr);
}

void MainWindow::showAbout()
{
    auto *box = new QMessageBox(this);
    box->setObjectName(QStringLiteral("aboutProteus"));
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->setOption(QMessageBox::Option::DontUseNativeDialog);
    box->setWindowTitle(tr("About Proteus"));
    box->setIconPixmap(windowIcon().pixmap(QSize(64, 64), devicePixelRatioF()));
    box->setTextFormat(Qt::RichText);
    box->setTextInteractionFlags(Qt::TextBrowserInteraction);
    const auto profile = QStringLiteral("<a href=\"https://github.com/Eli-Lyo\">Eli-Lyo</a>");
    box->setText(QStringLiteral("<b>Proteus</b> v" ENGINEER_VERSION "<br>")
                 + tr("Originally created by %1").arg(profile));
    box->setInformativeText(
        tr("The official app, expansions and updates will always be free of charge. "
           "All Proteus source code is open.")
        + QStringLiteral("<br><br>")
        + tr("You may modify and redistribute Proteus under GPL-3.0-only. No warranty is provided.")
        + QStringLiteral("<br><br>")
        + tr("See details for attribution and licensing. Third-party terms are in "
             "THIRD_PARTY_NOTICES.md."));

    // Embed the notices so that they are also available offline in development builds.
    QFile authors(QStringLiteral(":/legal/AUTHORS.md"));
    QFile license(QStringLiteral(":/legal/LICENSE"));
    if (authors.open(QIODevice::ReadOnly | QIODevice::Text)
        && license.open(QIODevice::ReadOnly | QIODevice::Text)) {
        QTextDocument credit;
        credit.setMarkdown(QString::fromUtf8(authors.readAll()));
        box->setDetailedText(credit.toPlainText() + QStringLiteral("\n\n")
                             + QString::fromUtf8(license.readAll()));
    }
    box->open();
}

void MainWindow::setUpTable()
{
    auto *proxy = new QSortFilterProxyModel(this);
    proxy->setSourceModel(m_files);
    proxy->setSortRole(FileTableModel::SortRole);
    proxy->setSortCaseSensitivity(Qt::CaseInsensitive);

    auto *view = m_ui->fileView;
    view->setModel(proxy);
    view->sortByColumn(-1, Qt::AscendingOrder);
    view->setSortingEnabled(true);
    view->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    view->setWordWrap(false);
    view->setTextElideMode(Qt::ElideMiddle);
    auto *header = view->horizontalHeader();
    header->setSortIndicatorClearable(true);
    const int line = header->fontMetrics().height();
    header->setSectionResizeMode(QHeaderView::Interactive);
    header->setSectionResizeMode(FileTableModel::Name, QHeaderView::Fixed);
    header->setMinimumSectionSize(line * 4);
    header->setDefaultSectionSize(line * 7);
    header->resizeSection(
        FileTableModel::Format,
        qMax(line * 5, view->fontMetrics().horizontalAdvance(QStringLiteral("Radiance HDR")) + 28));
    header->resizeSection(FileTableModel::Dimensions, line * 8);
    header->resizeSection(FileTableModel::Status, line * 10);
    header->setMinimumHeight(line + 14);
    connect(header, &QHeaderView::geometriesChanged, this, &MainWindow::fitNameColumn);
    connect(header, &QHeaderView::sectionResized, this, [this](int column) {
        if (column != FileTableModel::Name)
            fitNameColumn();
    });
    fitNameColumn();

    m_checkAll = new QCheckBox(header->viewport());
    m_checkAll->setObjectName(QStringLiteral("checkAll"));
    m_checkAll->setFocusPolicy(Qt::StrongFocus);
    m_checkAll->adjustSize();
    m_ui->issueDetails->setFixedHeight(view->fontMetrics().lineSpacing() * 5 + 14);
    connect(header, &QHeaderView::geometriesChanged, this, &MainWindow::positionCheckAll);
    connect(view->horizontalScrollBar(), &QScrollBar::valueChanged, this,
            &MainWindow::positionCheckAll);
    connect(m_checkAll, &QCheckBox::clicked, this,
            [this] { m_files->setAllChecked(m_files->checkedCount() != m_files->rowCount()); });
    positionCheckAll();

    // Keep the drop prompt centered inside the visible table body.
    auto *body = new QVBoxLayout(view->viewport());
    body->setContentsMargins(6, 0, 6, 0);
    body->addWidget(m_ui->emptyState, 0, Qt::AlignVCenter);
    updateEmptyIcon();
    connect(m_files, &FileTableModel::countsChanged, this, [this] {
        m_stats = {};
        m_formatsDirty = true;
        updateQueue();
    });
}

void MainWindow::setUpConversion()
{
    m_ui->targetCombo->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    m_ui->profileCombo->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    m_ui->targetCombo->setPlaceholderText(QStringLiteral("—"));
    m_ui->folderEdit->setText(
        QDir::toNativeSeparators(m_settings.value(QStringLiteral("output/directory")).toString()));
    connect(m_ui->browseButton, &QPushButton::clicked, this, [this] {
        const auto path =
            QFileDialog::getExistingDirectory(this, tr("Choose output folder"), outputDirectory());
        if (!path.isEmpty())
            m_ui->folderEdit->setText(QDir::toNativeSeparators(path));
        updateConversion();
    });
    connect(m_ui->openButton, &QPushButton::clicked, this, [this] {
        const auto path = outputDirectory();
        if (path.isEmpty() || !QDesktopServices::openUrl(QUrl::fromLocalFile(path)))
            m_ui->planLabel->setText(tr("Cannot open the output folder."));
    });
    for (int hz :
         { 8000, 16000, 22050, 32000, 44100, 48000, 88200, 96000, 176400, 192000, 352800, 384000 })
        m_ui->audioRateCombo->addItem(QStringLiteral("%1 Hz").arg(hz), hz);
    for (int bits : { 16, 24, 32 })
        m_ui->audioBitsCombo->addItem(QStringLiteral("%1 bit").arg(bits), bits);
    const auto optionsChanged = [this] {
        m_stats = {};
        updateQueue();
    };
    connect(m_ui->targetCombo, &QComboBox::currentIndexChanged, this, optionsChanged);
    connect(m_ui->exposureBox, &QDoubleSpinBox::valueChanged, this, optionsChanged);
    connect(m_ui->encodingCombo, &QComboBox::currentIndexChanged, this, optionsChanged);
    connect(m_ui->lineEndingCombo, &QComboBox::currentIndexChanged, this, optionsChanged);
    connect(m_ui->toneCombo, &QComboBox::currentIndexChanged, this, optionsChanged);
    connect(m_ui->lutEdit, &QLineEdit::textChanged, this, optionsChanged);
    connect(m_ui->lutButton, &QPushButton::clicked, this, [this] {
        auto path =
            QFileDialog::getOpenFileName(this, tr("Choose a color lookup table"), {},
                                         tr("Color lookup tables (*.cube *.3dl *.spi1d *.spi3d)"));
        if (!path.isEmpty())
            m_ui->lutEdit->setText(QDir::toNativeSeparators(path));
    });
    connect(m_ui->audioRateCombo, &QComboBox::currentIndexChanged, this, optionsChanged);
    connect(m_ui->audioBitsCombo, &QComboBox::currentIndexChanged, this, optionsChanged);
    connect(m_ui->trackBox, &QSpinBox::valueChanged, this, optionsChanged);
    connect(m_ui->vectorDpiBox, &QSpinBox::valueChanged, this, optionsChanged);
    connect(m_ui->folderEdit, &QLineEdit::textChanged, this, optionsChanged);
    connect(m_ui->pagesEdit, &QLineEdit::textChanged, this, optionsChanged);
    connect(m_ui->profileCombo, &QComboBox::currentIndexChanged, this, optionsChanged);
    connect(m_ui->dpiBox, &QSpinBox::valueChanged, this, optionsChanged);
    connect(m_ui->tiffBox, &QSpinBox::valueChanged, this, optionsChanged);
    connect(m_ui->convertButton, &QPushButton::clicked, this, &MainWindow::startConversion);
    auto *shortcut = new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_Return), this);
    shortcut->setKeys(
        { QKeySequence(Qt::CTRL | Qt::Key_Return), QKeySequence(Qt::CTRL | Qt::Key_Enter) });
    connect(shortcut, &QShortcut::activated, m_ui->convertButton, &QPushButton::click);
    connect(m_ui->stopButton, &QPushButton::clicked, this, [this] {
        m_runner->cancel();
        updateConversion();
    });
    connect(m_runner, &ConversionRunner::updated, this, &MainWindow::applyResult);
    connect(m_runner, &ConversionRunner::progress, this, [this](int value) {
        if (m_runner->busy() && !m_runner->stopping())
            updateProgress(value);
    });
    m_ui->progressPercent->setMinimumWidth(
        m_ui->progressPercent->fontMetrics().horizontalAdvance(QStringLiteral("100%")));
    m_elapsedTimer.setTimerType(Qt::PreciseTimer);
    connect(&m_elapsedTimer, &QTimer::timeout, this, &MainWindow::updateElapsed);
    connect(m_runner, &ConversionRunner::finished, this, &MainWindow::finishConversion);
}

void MainWindow::updateProgress(int value)
{
    auto *bar = m_ui->batchProgress;
    const int maximum = m_stats.total * 100;
    // A result can arrive before a throttled progress event. Never move backwards
    // or show 100% before all successful results have been delivered.
    if (value <= 0 || value <= bar->value() || value > maximum
        || (value == maximum && m_runner->busy()))
        return;
    bar->setRange(0, maximum);
    bar->setValue(value);
    const int percent = value / m_stats.total;
    m_ui->progressPercent->setText(percent ? QStringLiteral("%1%").arg(percent)
                                          : QStringLiteral("<1%"));
    m_ui->progressPercent->show();
}

void MainWindow::updateElapsed()
{
    const auto seconds = m_timer.elapsed() / 1000;
    const auto clock = QStringLiteral("%1:%2:%3")
                           .arg(seconds / 3600, 2, 10, QChar('0'))
                           .arg(seconds / 60 % 60, 2, 10, QChar('0'))
                           .arg(seconds % 60, 2, 10, QChar('0'));
    m_ui->progressElapsed->setText(tr("Elapsed %1").arg(clock));
}

QString MainWindow::outputDirectory() const
{
    const auto path = QDir::fromNativeSeparators(m_ui->folderEdit->text().trimmed());
    if (path.isEmpty() || !QDir::isAbsolutePath(path) || path.startsWith(u':')
        || path.contains(QChar::Null))
        return {};
    const auto clean = QDir::cleanPath(path);
    return QFileInfo(clean).isDir() ? clean : QString{};
}

FileFormat MainWindow::targetFormat() const
{
    return FileFormat(m_ui->targetCombo->currentData().toInt());
}

void MainWindow::updateTargets()
{
    auto *combo = m_ui->targetCombo;
    const auto current = targetFormat();
    const auto formats = m_files->checkedTargets();
    const QSignalBlocker blocker(combo);
    combo->clear();
    for (const auto format : formats) {
        const auto label = format == FileFormat::Png16    ? tr("PNG (16-bit)")
                           : format == FileFormat::Tiff16 ? tr("TIFF (16-bit)")
                                                          : engineer::formatName(format);
        using F = FileFormat;
        const auto title = engineer::isSubtitle(format) && m_files->category() == Category::Video
                               ? tr("Extract %1").arg(engineer::formatName(format))
                           : format == F::AnimGif    ? tr("Animated GIF")
                           : format == F::AnimWebP   ? tr("Animated WebP")
                           : format == F::Av1        ? QStringLiteral("AV1 (IVF)")
                           : format == F::Alac || format == F::M4a ? QStringLiteral("ALAC (M4A)")
                           : format == F::Mp4        ? QStringLiteral("MP4 (VP9 + Opus)")
                           : format == F::Mov        ? QStringLiteral("MOV (MJPEG + PCM)")
                           : format == F::PdfMerge   ? tr("Merge into PDF")
                           : format == F::PdfExtract ? tr("Extract PDF pages")
                           : format == F::PdfSplit   ? tr("Split PDF")
                           : format == F::Extract    ? tr("Extract to folder")
                           : format == F::TiffPages  ? tr("Multipage TIFF")
                           : format == F::TiffSplit  ? tr("TIFF pages to PNG")
                           : format == F::Tiff32     ? tr("TIFF (32-bit float)")
                           : format == F::Pdf && m_files->category() == Category::Image
                               ? tr("PDF per image")
                               : label;
        combo->addItem(title, int(format));
    }
    if (!formats.isEmpty())
        combo->setCurrentIndex(qMax(0, combo->findData(int(current))));
    // Recalculate when the available operations or language change.
    combo->setMinimumWidth(qMax(100, combo->sizeHint().width()));
    m_formatsDirty = false;
}

void MainWindow::updateConversion()
{
    const bool busy = m_runner->busy();
    const bool idle = !busy && !m_importer->busy();
    m_ui->officeAction->setEnabled(idle);
    m_ui->studioAction->setEnabled(idle);
    m_ui->expansionAction->setEnabled(idle);
    if (idle && m_formatsDirty && (m_files->checkedCount() || !m_files->rowCount()))
        updateTargets();
    m_ui->targetCombo->setEnabled(idle && m_files->checkedCount() && m_ui->targetCombo->count());
    m_ui->optionsBar->setEnabled(idle);
    m_ui->colorBar->setEnabled(idle);
    m_ui->folderEdit->setEnabled(!busy);
    m_ui->browseButton->setEnabled(!busy);
    m_ui->stopButton->setVisible(busy);
    const bool success = idle && m_stats.total > 0 && m_stats.completed == m_stats.total
                         && !m_stats.failed;
    m_ui->progressPanel->setVisible(busy || success);
    m_ui->progressElapsed->setVisible(busy);
    if (busy || success)
        m_ui->progressCount->setText(
            tr("%1 of %2 processed").arg(m_stats.completed).arg(m_stats.total));
    m_ui->stopButton->setEnabled(!m_runner->stopping());
    m_ui->convertButton->setEnabled(false);
    const auto joiner = QStringLiteral(" · ");
    if (busy) {
        updateElapsed();
        m_ui->planLabel->setText(m_runner->stopping() ? tr("Canceling…") : tr("Converting…"));
        return;
    }

    const auto directory = outputDirectory();
    m_ui->openButton->setEnabled(!directory.isEmpty());
    const auto target = targetFormat();
    using F = FileFormat;
    const auto category = m_files->category();
    const bool tune = idle && category == Category::Audio && engineer::supportsAudioOptions(target)
                      && engineer::toolAvailable(engineer::Tool::ProAudio);
    if (tune) {
        const auto allow32 = target != F::Flac && target != F::Alac;
        const QSignalBlocker guard(m_ui->audioBitsCombo);
        if (!allow32 && m_ui->audioBitsCombo->count() == 4) {
            if (m_ui->audioBitsCombo->currentIndex() == 3)
                m_ui->audioBitsCombo->setCurrentIndex(0);
            m_ui->audioBitsCombo->removeItem(3);
        } else if (allow32 && m_ui->audioBitsCombo->count() == 3) {
            m_ui->audioBitsCombo->addItem(QStringLiteral("32 bit"), 32);
        }
    }
    const bool reencode =
        tune
        && (m_ui->audioRateCombo->currentIndex() > 0 || m_ui->audioBitsCombo->currentIndex() > 0);
    const bool textOptions = m_files->textOptionsFor(target);
    const bool rewriteText =
        textOptions
        && (m_ui->encodingCombo->currentIndex() > 0 || m_ui->lineEndingCombo->currentIndex() > 0);
    const bool image = category == Category::Image
                       && engineer::categoryOf(target) == Category::Image && target != F::Dng
                       && target != F::TiffSplit && target != F::TiffPages;
    const bool lut = idle && image && engineer::supportsImageLut(target)
                     && engineer::toolAvailable(engineer::Tool::Color);
    const bool applyLut = lut && !m_ui->lutEdit->text().trimmed().isEmpty();
    const bool linear = target == F::Exr || target == F::Hdr || target == F::Pfm
                        || target == F::BigTiff || target == F::Tiff32;
    const bool adjustHdr =
        image
        && (m_ui->exposureBox->value() != 0 || (!linear && m_ui->toneCombo->currentIndex() != 0));
    const auto plan = m_importer->busy()
                          ? FileTableModel::Plan{}
                          : m_files->plan(target, reencode || rewriteText || applyLut, adjustHdr);
    const bool hdr = image && plan.hasHdr;
    m_ui->colorBar->setVisible((hdr || lut) && (plan.copy || plan.convert));
    m_ui->exposureLabel->setVisible(hdr);
    m_ui->exposureBox->setVisible(hdr);
    m_ui->toneLabel->setVisible(hdr && !linear);
    m_ui->toneCombo->setVisible(hdr && !linear);
    m_ui->lutLabel->setVisible(lut);
    m_ui->lutEdit->setVisible(lut);
    m_ui->lutButton->setVisible(lut);
    const bool track =
        category == Category::Video && engineer::isSubtitle(target) && plan.tracks > 0;
    const bool vector =
        category == Category::Vector && engineer::categoryOf(target) == Category::Image;
    m_ui->audioBitsLabel->setVisible(tune);
    m_ui->audioBitsCombo->setVisible(tune);
    m_ui->audioRateLabel->setVisible(tune);
    m_ui->audioRateCombo->setVisible(tune);
    m_ui->vectorDpiLabel->setVisible(vector);
    m_ui->vectorDpiBox->setVisible(vector);
    m_ui->trackLabel->setVisible(track);
    m_ui->trackBox->setVisible(track);
    // The temporary empty plan during classification must not reset an existing
    // track or page selection if the user cancels the category dialog.
    const bool updateLimits = idle || !m_files->rowCount();
    if (updateLimits) {
        const QSignalBlocker guard(m_ui->trackBox);
        m_ui->trackBox->setMaximum(qMax(1, plan.tracks));
    }
    const bool hasWork = plan.convert > 0 || plan.copy > 0;
    const bool render = plan.hasPdf && (target == F::Png || target == F::Jpeg);
    const bool range = render || target == F::PdfSplit || target == F::PdfExtract;
    const bool dpi =
        render
        || (m_files->category() == Category::Image && (target == F::Pdf || target == F::PdfMerge));
    const bool profile = engineer::isPrecisionTarget(target);
    const bool tiffPage = plan.tiffPages > 1 && target != F::TiffSplit && plan.convert > 0;
    m_ui->optionsBar->setVisible(
        hasWork && (range || dpi || profile || tiffPage || tune || track || vector || textOptions));
    m_ui->encodingLabel->setVisible(textOptions);
    m_ui->encodingCombo->setVisible(textOptions);
    m_ui->lineEndingLabel->setVisible(textOptions);
    m_ui->lineEndingCombo->setVisible(textOptions);
    m_ui->rangeLabel->setVisible(range);
    m_ui->pagesEdit->setVisible(range);
    m_ui->dpiLabel->setVisible(dpi);
    m_ui->dpiBox->setVisible(dpi);
    m_ui->profileLabel->setVisible(profile);
    m_ui->profileCombo->setVisible(profile);
    m_ui->tiffLabel->setVisible(tiffPage);
    m_ui->tiffBox->setVisible(tiffPage);
    if (updateLimits) {
        const QSignalBlocker block(m_ui->tiffBox);
        m_ui->tiffBox->setMaximum(qMax(1, plan.tiffPages));
    }
    if (!m_files->rowCount()) {
        const QSignalBlocker block(m_ui->pagesEdit);
        m_ui->pagesEdit->clear();
        const QSignalBlocker lutBlock(m_ui->lutEdit), toneBlock(m_ui->toneCombo),
            evBlock(m_ui->exposureBox);
        m_ui->lutEdit->clear();
        m_ui->toneCombo->setCurrentIndex(0);
        const QSignalBlocker encodingBlock(m_ui->encodingCombo), endingBlock(m_ui->lineEndingCombo);
        m_ui->encodingCombo->setCurrentIndex(0);
        m_ui->lineEndingCombo->setCurrentIndex(0);
        m_ui->exposureBox->setValue(0);
    }
    const bool canConvert = !directory.isEmpty() && target != FileFormat::Unknown && hasWork;
    m_ui->convertButton->setEnabled(canConvert);
    QStringList notes;
    if (m_importer->busy()) {
        notes << tr("Checking files…");
    } else if (!m_files->rowCount()) {
        notes << tr(
            "The file extension determines the category. You can import one category at a time.");
    } else if (!m_files->checkedCount()) {
        notes << tr("Check files to see available output formats.");
    } else if (target == FileFormat::Unknown) {
        notes << (m_files->category() == Category::Document
                      ? tr("No shared output format. Check Settings → Office conversion or uncheck "
                           "some documents.")
                      : tr("No supported encoder is available."));
    } else if (m_stats.total) {
        if (m_stats.converted)
            notes << tr("%1 converted").arg(m_stats.converted);
        if (m_stats.copied)
            notes << tr("%1 copied").arg(m_stats.copied);
        if (m_stats.alreadyInFolder)
            notes << tr("%1 already in folder").arg(m_stats.alreadyInFolder);
        if (m_stats.failed)
            notes << tr("%1 failed").arg(m_stats.failed);
        if (m_stats.total > m_stats.completed)
            notes << tr("%1 canceled").arg(m_stats.total - m_stats.completed);
        notes << tr("%1 ms").arg(QLocale().toString(m_stats.elapsedMs));
        if (m_stats.failed)
            notes << tr("Hover over a failed row for details.");
        else if (m_stats.converted || m_stats.copied)
            notes << tr("Hover over a row for the saved path.");
    } else {
        if (plan.convert)
            notes << tr("%1 to convert").arg(plan.convert);
        if (plan.copy)
            notes << tr("%1 to copy without re-encoding").arg(plan.copy);
        if (m_files->category() == Category::Document && plan.copy && !plan.convert
            && target != FileFormat::Pdf && m_ui->targetCombo->count() == 1)
            notes << tr("For other formats, open Settings → Office conversion.");
        if (target == FileFormat::Dng && plan.convert)
            notes << tr("Lossless sensor data. Some camera metadata may be omitted.");
        if (engineer::isCombined(target))
            notes << tr("One file in the order shown. Click a column header to sort.");
        if (render || target == F::PdfSplit || target == F::TiffSplit || target == F::Extract)
            notes << tr("One new folder per input");
        if (applyLut)
            notes << tr("The selected LUT applies to every checked image.");
        if (hdr && adjustHdr)
            notes << tr("HDR adjustments apply to floating-point inputs.");
        if (target == F::Pfm)
            notes << tr("PFM stores linear RGB without alpha.");
        if (category == Category::Font && plan.convert)
            notes << tr("Original font outlines are preserved.");
        if (target == F::HaldPng)
            notes << tr("Export a Hald color lookup image.");
        if (target == F::Hdr)
            notes << tr("Radiance HDR exports RGB without alpha");
        if (target == F::Gzip || target == F::Xz)
            notes << tr("Single file only");
        if (plan.layers)
            notes << tr("Exports the composite image without layers");
        if (plan.multipleIcons)
            notes << tr("Uses the largest icon");
        if (plan.alpha && (target == FileFormat::Jpeg || target == FileFormat::Bmp))
            notes << tr("Transparency becomes white");
        if (target == FileFormat::Ico && plan.convert)
            notes << tr("One icon with 16, 32, 48 and 256 px sizes");
        if (track || (category == Category::Subtitle && plan.convert))
            notes << (target == F::Lrc ? tr("LRC keeps start times only.")
                                       : tr("Text and timing only. Formatting may change."));
        if (engineer::isAnimation(target) && plan.convert)
            notes << tr("Animation output has no sound.");
        if (reencode)
            notes << tr("Audio settings apply even when the format matches.");
        const bool silentVideo = target == F::Av1;
        if (silentVideo && plan.convert)
            notes << tr("Video only. Choose MP4 to include audio.");
        if (plan.extraStreams && !track && !engineer::isAnimation(target) && !silentVideo)
            notes << (m_files->category() == Category::Video
                          ? tr("First video and audio tracks only")
                          : tr("First audio track only. Cover art is omitted."));
        if (plan.stereo)
            notes << tr("Multichannel audio is mixed down to stereo");
        if (plan.mixedDocuments && category == Category::Document)
            notes << tr("Only formats shared by the checked documents are shown");
        if (rewriteText)
            notes << tr("Text settings apply even when the format matches.");
        if (plan.tableInput)
            notes << tr("The first row supplies field names. Cell values stay as text.");
        if (plan.tableOutput)
            notes << tr("Blank cells can mean null or missing data. Check formula-like text before "
                        "opening in a spreadsheet.");
        if (plan.structuredInput)
            notes << tr("Data only. Comments and layout may change.");
        if (target == FileFormat::Csv && plan.convert && !textOptions)
            notes << tr("CSV saves values from the first sheet only");
        if (plan.extractPdf)
            notes << tr("PDF text only. Scans require OCR.");
        else if (target == FileFormat::Txt && plan.convert && !textOptions)
            notes << tr("Plain text omits formatting and images");
        if (directory.isEmpty() && (hasWork || !m_ui->folderEdit->text().isEmpty()))
            notes << tr("Choose an existing output folder.");
    }
    m_ui->planLabel->setText(notes.join(joiner));
}

void MainWindow::startConversion()
{
    if (m_importer->busy() || m_runner->busy())
        return;
    m_stats = {};
    updateConversion();
    if (!m_ui->convertButton->isEnabled())
        return;
    m_batchDirectory = outputDirectory();
    const auto target = targetFormat();
    QHash<quint64, int> order;
    if (engineer::isCombined(target)) {
        const auto *model = m_ui->fileView->model();
        for (int i = 0; i < model->rowCount(); ++i)
            order.insert(model->index(i, 0).data(FileTableModel::IdRole).toULongLong(), i);
    }
    auto batch = m_files->beginBatch(target, m_batchDirectory);
    if (!order.isEmpty())
        std::sort(batch.jobs.begin(), batch.jobs.end(), [&](const auto &a, const auto &b) {
            return order.value(a.id) < order.value(b.id);
        });
    if (!m_ui->encodingCombo->isHidden()) {
        batch.options.encoding = engineer::TextEncoding(m_ui->encodingCombo->currentIndex());
        batch.options.lineEnding = engineer::LineEnding(m_ui->lineEndingCombo->currentIndex());
    }
    if (!m_ui->pagesEdit->isHidden())
        batch.options.pageRange = m_ui->pagesEdit->text().trimmed();
    batch.options.dpi = m_files->category() == Category::Vector ? m_ui->vectorDpiBox->value()
                                                                : m_ui->dpiBox->value();
    if (!m_ui->exposureBox->isHidden())
        batch.options.exposure = m_ui->exposureBox->value();
    if (!m_ui->toneCombo->isHidden())
        batch.options.toneMap = m_ui->toneCombo->currentIndex();
    if (!m_ui->lutEdit->isHidden())
        batch.options.lutPath = QDir::fromNativeSeparators(m_ui->lutEdit->text().trimmed());
    if (!m_ui->audioRateCombo->isHidden()) {
        batch.options.audioRate = m_ui->audioRateCombo->currentData().toInt();
        batch.options.audioBits = m_ui->audioBitsCombo->currentData().toInt();
    }
    if (!m_ui->trackBox->isHidden())
        batch.options.subtitleTrack = m_ui->trackBox->value() - 1;
    if (!m_ui->tiffBox->isHidden())
        batch.options.tiffPage = m_ui->tiffBox->value();
    if (engineer::isPrecisionTarget(target)) {
        static constexpr const char *profiles[] = { "", "srgb", "linear", "p3", "adobe-rgb" };
        batch.options.profile =
            QString::fromLatin1(profiles[qBound(0, m_ui->profileCombo->currentIndex(), 4)]);
    }
    m_stats.total = int(batch.jobs.size());
    m_ui->batchProgress->setRange(0, 0);
    m_ui->batchProgress->reset();
    m_ui->progressPercent->clear();
    m_ui->progressPercent->hide();
    m_timer.start();
    m_elapsedTimer.start(1000);
    m_runner->start(std::move(batch));
    updateImport();
}

void MainWindow::applyResult(const ConversionResult &result)
{
    m_files->apply(result);
    switch (result.state) {
    case ConversionState::Succeeded:
        ++m_stats.converted;
        break;
    case ConversionState::Copied:
        ++m_stats.copied;
        break;
    case ConversionState::AlreadyInFolder:
        ++m_stats.alreadyInFolder;
        break;
    case ConversionState::Failed:
        ++m_stats.failed;
        break;
    default:
        return;
    }
    ++m_stats.completed;
    m_ui->progressCount->setText(
        tr("%1 of %2 processed").arg(m_stats.completed).arg(m_stats.total));
    if (!m_runner->stopping())
        updateProgress(m_stats.completed * 100);
}

void MainWindow::finishConversion()
{
    m_elapsedTimer.stop();
    m_stats.elapsedMs = m_timer.elapsed();
    if (!m_stats.failed && m_stats.completed == m_stats.total)
        updateProgress(m_stats.total * 100);
    m_files->finishBatch();
    if (m_stats.converted || m_stats.copied || m_stats.alreadyInFolder) {
        m_settings.setValue(QStringLiteral("output/directory"), m_batchDirectory);
        m_settings.sync();
    }
    updateImport();
}

void MainWindow::fitNameColumn()
{
    // Reserve room for the check box and file names, even in a narrow window.
    auto *header = m_ui->fileView->horizontalHeader();
    const auto other = header->length() - header->sectionSize(FileTableModel::Name);
    const int width =
        qMax(header->fontMetrics().height() * 11, header->viewport()->width() - other);
    header->resizeSection(FileTableModel::Name, width);
}

void MainWindow::positionCheckAll()
{
    auto *header = m_ui->fileView->horizontalHeader();
    m_checkAll->move(header->sectionViewportPosition(FileTableModel::Name) + 3,
                     (header->viewport()->height() - m_checkAll->height()) / 2);
}

bool MainWindow::event(QEvent *event)
{
    const bool handled = QMainWindow::event(event);
    if (event->type() == QEvent::DevicePixelRatioChange)
        updateEmptyIcon();
    return handled;
}

void MainWindow::updateEmptyIcon()
{
    m_ui->emptyIcon->setPixmap(windowIcon().pixmap(QSize(72, 72), devicePixelRatioF()));
}

void MainWindow::changeEvent(QEvent *event)
{
    QMainWindow::changeEvent(event);
    if (event->type() == QEvent::LanguageChange)
        refreshLanguage();
}

static QMap<Category, QStringList> inputFilters(bool includeStudio)
{
    using namespace engineer;
    QMap<Category, QStringList> result;
    for (const auto category :
         { Category::Image, Category::Audio, Category::Video, Category::Document, Category::Archive,
           Category::Subtitle, Category::Vector, Category::Font, Category::Color,
           Category::Data }) {
        auto list = filePatterns(category, includeStudio);
        if (category == Category::Data)
            list.prepend(QStringLiteral("*.csv"));
        if (!list.isEmpty())
            result.insert(category, list);
    }
    return result;
}

void MainWindow::refreshLanguage()
{
    m_ui->retranslateUi(this);
    m_formatsDirty = true;
    m_files->retranslate();
    for (auto *action : m_ui->languageMenu->actions())
        action->setChecked(action->data().toString() == m_languages.currentId());
    m_ui->languageButton->setText(m_languages.nativeName(m_languages.currentId()));
    m_checkAll->setToolTip(tr("Check or uncheck all files"));
    m_checkAll->setAccessibleName(m_checkAll->toolTip());
    QStringList supported;
    const auto installed = inputFilters(engineer::toolAvailable(engineer::Tool::ProImaging));
    for (auto it = installed.cbegin(); it != installed.cend(); ++it)
        supported << CategoryDialog::categoryName(it.key()) + QStringLiteral("  ")
                         + it.value().join(u' ');
    if (installed.contains(Category::Subtitle) || installed.contains(Category::Vector)) {
        QStringList labels;
        for (const auto key : installed.keys())
            labels << CategoryDialog::categoryName(key);
        m_ui->emptyDescription->setText(labels.join(QStringLiteral(" · ")));
    }
    m_ui->emptyDescription->setToolTip(supported.join(u'\n'));
    m_ui->folderEdit->setToolTip(
        tr("Existing files are kept. New files are renamed automatically."));
    updateImport();
    updateDetails();
}

void MainWindow::chooseFiles()
{
    // Known Studio inputs must be selectable even before the package is installed.
    const auto installed = inputFilters(true);
    QStringList filters, all;
    for (auto it = installed.cbegin(); it != installed.cend(); ++it) {
        all << it.value();
        filters << QStringLiteral("%1 (%2)").arg(CategoryDialog::categoryName(it.key()),
                                                 it.value().join(u' '));
    }
    all.removeDuplicates();
    filters.prepend(tr("Supported files (%1)").arg(all.join(u' ')));
    filters << tr("All files (*)");
    const auto paths =
        QFileDialog::getOpenFileNames(this, tr("Add files"), {}, filters.join(QStringLiteral(";;")),
                                      nullptr, QFileDialog::DontResolveSymlinks);
    QList<QUrl> urls;
    urls.reserve(paths.size());
    for (const auto &path : paths)
        urls.append(QUrl::fromLocalFile(path));
    importUrls(urls);
}

bool MainWindow::blockDrop()
{
    if (m_runner->busy()) {
        m_ui->planLabel->setText(tr("Wait for conversion to finish before adding files."));
        return true;
    }
    return m_importer->busy();
}

void MainWindow::dragEnterEvent(QDragEnterEvent *event)
{
    if (blockDrop() || !(event->possibleActions() & Qt::CopyAction)
        || !event->mimeData()->hasUrls())
        return;

    const auto urls = event->mimeData()->urls();
    if (std::any_of(urls.cbegin(), urls.cend(), &FileImporter::isLocalInput)) {
        event->setDropAction(Qt::CopyAction);
        event->accept();
    }
}

void MainWindow::dropEvent(QDropEvent *event)
{
    if (blockDrop() || !(event->possibleActions() & Qt::CopyAction)
        || !event->mimeData()->hasUrls())
        return;

    event->setDropAction(Qt::CopyAction);
    event->accept();
    importUrls(event->mimeData()->urls());
}

void MainWindow::showOfficeStatus()
{
    using namespace engineer;
    QDialog dialog(this);
    dialog.setObjectName(QStringLiteral("officeStatusDialog"));
    dialog.setWindowTitle(tr("Office conversion"));
    dialog.setWindowFlag(Qt::WindowContextHelpButtonHint, false);
    auto *layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(20, 16, 20, 16);
    layout->setSpacing(16);
    auto *description = new QLabel(
        tr("Office conversion is built in. Proteus uses the desktop applications installed on this PC."),
        &dialog);
    description->setWordWrap(true);
    layout->addWidget(description);
    auto *rows = new QFormLayout;
    const bool libre = !installedLibreOffice().isEmpty();
    const bool worker = toolAvailable(Tool::MicrosoftOffice);
    const auto add = [&](const QString &label, DocumentKind kind, const QString &name) {
        QStringList providers;
        if (worker && microsoftOfficeAvailable(kind))
            providers << name;
        if (libre)
            providers << QStringLiteral("LibreOffice");
        rows->addRow(label, new QLabel(providers.isEmpty() ? tr("Unavailable") :
                                            providers.join(QStringLiteral(", ")), &dialog));
    };
    add(tr("Documents"), DocumentKind::Text, QStringLiteral("Word"));
    add(tr("Spreadsheets"), DocumentKind::Spreadsheet, QStringLiteral("Excel"));
    add(tr("Presentations"), DocumentKind::Presentation, QStringLiteral("PowerPoint"));
    layout->addLayout(rows);
    auto *note = new QLabel(worker
        ? tr("Use Word for documents, Excel for spreadsheets or PowerPoint for presentations. LibreOffice supports all three.")
        : tr("The Microsoft Office helper is missing or damaged. Extract the full Proteus ZIP again."), &dialog);
    note->setWordWrap(true);
    layout->addWidget(note);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    dialog.setMinimumWidth(qMax(400, fontMetrics().averageCharWidth() * 55));
    dialog.exec();
    refreshLanguage();
}

void MainWindow::openExpansions(std::optional<engineer::ExtensionKind> focus,
                                const QString &package, bool suggested)
{
    if (m_importer->busy() || m_runner->busy())
        return;
    const bool retry = m_suggestion == engineer::ExtensionKind::Studio;
    engineer::ExtensionDialog dialog(this, focus, package, suggested);
    dialog.exec();
    refreshLanguage();
    if (retry && engineer::toolAvailable(engineer::Tool::ProImaging))
        importUrls({}, true);
}

void MainWindow::updateExpansionHint()
{
    using namespace engineer;
    m_suggestion.reset();
    const auto &report = m_importer->report();
    if (!m_importer->busy() && !m_runner->busy() && !m_hintDismissed && !report.canceled) {
        if (report.studioSkipped && !toolAvailable(Tool::ProImaging)) {
            m_suggestion = ExtensionKind::Studio;
            m_ui->expansionHintLabel->setText(
                tr("Studio is needed for %1 skipped file(s). They will be retried automatically.")
                    .arg(report.studioSkipped));
        } else if (m_files->needsOfficeApplication()) {
            m_suggestion = ExtensionKind::Office;
            m_ui->expansionHintLabel->setText(
                tr("Some files need Word, Excel, PowerPoint or LibreOffice installed on this PC."));
        }
    }
    m_ui->expansionHint->setVisible(m_suggestion.has_value());
    if (m_suggestion == ExtensionKind::Office) {
        m_ui->installSuggestedButton->setText(tr("Check office applications…"));
    } else if (m_suggestion == ExtensionKind::Studio) {
        const auto state = extensionState(*m_suggestion, extensionsDirectory());
        const auto name = QStringLiteral("Studio");
        m_ui->installSuggestedButton->setText(
            state == ExtensionState::NotInstalled ? tr("Install %1…").arg(name)
            : state == ExtensionState::Disabled   ? tr("Enable %1…").arg(name)
                                                  : tr("Manage %1…").arg(name));
    }
}

void MainWindow::importUrls(const QList<QUrl> &urls, bool retryStudio)
{
    if ((!retryStudio && urls.isEmpty()) || blockDrop())
        return;
    if (urls.size() == 1 && FileImporter::isLocalInput(urls.first())
        && urls.first().fileName().endsWith(u".prex", Qt::CaseInsensitive)) {
        openExpansions({}, urls.first().toLocalFile());
        return;
    }
    const auto selected = retryStudio ? m_importer->report().selected : Category::Unknown;
    const auto choose =
        [this, selected](
            const FileImporter::Categories &groups) -> std::optional<FileImporter::Selection> {
        const auto current = m_files->category();
        auto allowed = current;
        const bool mixed = groups.size() > 1;
        if (mixed) {
            CategoryDialog dialog(groups, current, this);
            if (dialog.exec() != QDialog::Accepted)
                return std::nullopt;
            allowed = dialog.selection();
        } else if (!groups.isEmpty()
                   && (current == Category::Unknown || groups.firstKey() == selected
                       || (groups.firstKey() == Category::Data && m_files->canJoinData()))) {
            allowed = groups.firstKey();
        }
        m_hintDismissed = false;
        m_replaceOnFirstItem = current != Category::Unknown && allowed != current
                               && !(allowed == Category::Data && m_files->canJoinData());
        m_ui->detailsButton->setChecked(false);
        m_ui->issueDetails->clear();
        return FileImporter::Selection{ m_replaceOnFirstItem ? QSet<QString>{}
                                                             : m_files->identities(),
                                        allowed, current != Category::Unknown && !mixed };
    };
    if (retryStudio)
        m_importer->retryStudio(choose);
    else
        m_importer->start(urls, choose);
}

void MainWindow::removeChecked()
{
    m_files->removeChecked();
    if (m_files->rowCount() == 0)
        m_importer->reset();
}

void MainWindow::updateQueue()
{
    const int total = m_files->rowCount();
    const int checked = m_files->checkedCount();
    const bool idle = !m_importer->busy() && !m_runner->busy();
    switch (m_files->category()) {
    case Category::Image:
        m_ui->titleLabel->setText(tr("Image converter"));
        break;
    case Category::Audio:
        m_ui->titleLabel->setText(tr("Audio converter"));
        break;
    case Category::Video:
        m_ui->titleLabel->setText(tr("Video converter"));
        break;
    case Category::Font:
        m_ui->titleLabel->setText(tr("Font converter"));
        break;
    case Category::Color:
        m_ui->titleLabel->setText(tr("Color lookup table converter"));
        break;
    case Category::Vector:
        m_ui->titleLabel->setText(tr("Vector graphics converter"));
        break;
    case Category::Subtitle:
        m_ui->titleLabel->setText(tr("Subtitle converter"));
        break;
    case Category::Archive:
        m_ui->titleLabel->setText(tr("Archive converter"));
        break;
    case Category::Data:
        m_ui->titleLabel->setText(tr("Data converter"));
        break;
    case Category::Document:
        m_ui->titleLabel->setText(m_files->onlyCsv() ? tr("Data converter")
                                                     : tr("Document converter"));
        break;
    case Category::Unknown:
        m_ui->titleLabel->setText(tr("File converter"));
        break;
    }
    m_ui->emptyState->setVisible(total == 0 && idle);
    m_ui->clearAction->setEnabled(total > 0 && idle);
    m_ui->removeAction->setEnabled(checked > 0 && !m_runner->busy());

    m_checkAll->setEnabled(total > 0 && !m_runner->busy());
    m_checkAll->setCheckState(checked == 0       ? Qt::Unchecked
                              : checked == total ? Qt::Checked
                                                 : Qt::PartiallyChecked);

    const auto message =
        total == 0
            ? tr("0 files")
            : tr("%1 of %2 checked").arg(QLocale().toString(checked), QLocale().toString(total));
    statusBar()->showMessage(m_languages.warning().isEmpty() ? message : m_languages.warning());
    updateExpansionHint();
    updateConversion();
}

void MainWindow::updateImport()
{
    const bool busy = m_importer->busy();
    if (!busy)
        m_replaceOnFirstItem = false;
    const auto &report = m_importer->report();
    const QLocale locale;
    m_ui->addAction->setEnabled(!busy && !m_runner->busy());
    m_ui->cancelButton->setVisible(busy);
    m_ui->cancelButton->setEnabled(!report.canceled);
    m_ui->importProgress->setVisible(busy);
    if (busy) {
        m_ui->importProgress->setText(report.canceled ? tr("Canceling…")
                                                      : tr("Importing %1 of %2")
                                                            .arg(locale.toString(report.inspected),
                                                                 locale.toString(report.total)));
    }

    const bool showNotice = !busy && (!report.details.isEmpty() || report.canceled);
    m_ui->noticePanel->setVisible(showNotice);
    if (showNotice) {
        const auto counts =
            tr("Added %1 · Duplicates %2 · Skipped %3")
                .arg(locale.toString(report.added), locale.toString(report.duplicates),
                     locale.toString(report.skipped));
        auto message = report.canceled ? tr("Import canceled · %1").arg(counts) : counts;
        const auto has = [&](ImportIssue issue) {
            return std::any_of(report.details.cbegin(), report.details.cend(),
                               [=](const auto &item) { return item.issue == issue; });
        };
        if (has(ImportIssue::ExpansionPackage))
            message += QStringLiteral(" · ") + issueText(ImportIssue::ExpansionPackage);
        else if (has(ImportIssue::CategoryLocked))
            message += QStringLiteral(" · ") + tr("Clear the list to switch categories.");
        else if (has(ImportIssue::OtherCategory))
            message += QStringLiteral(" · ") + tr("Other categories were skipped.");
        else if (has(ImportIssue::UnknownSuffix))
            message += QStringLiteral(" · ") + tr("Unknown file extension");
        m_ui->noticeLabel->setText(message);
        m_ui->detailsButton->setVisible(!report.details.isEmpty());
    } else {
        m_ui->detailsButton->setChecked(false);
    }
    updateQueue();
}

void MainWindow::updateDetails()
{
    const bool expanded = m_ui->detailsButton->isChecked();
    m_ui->issueDetails->setVisible(expanded);
    if (!expanded) {
        m_ui->issueDetails->clear();
        return;
    }

    const auto &details = m_importer->report().details;
    QMap<ImportIssue, int> counts;
    for (const auto &item : details)
        ++counts[item.issue];
    QStringList summary;
    for (auto it = counts.cbegin(); it != counts.cend(); ++it)
        summary << tr("%1 (%2)").arg(issueText(it.key()), QLocale().toString(it.value()));

    QStringList lines;
    lines << summary.join(QStringLiteral(" · "));
    for (const auto &item : details) {
        const auto path =
            item.issue == ImportIssue::NonLocal ? item.path : QDir::toNativeSeparators(item.path);
        lines << tr("%1 — %2").arg(issueText(item.issue), path);
    }
    m_ui->issueDetails->setPlainText(lines.join('\n'));
}

QString MainWindow::issueText(ImportIssue issue)
{
    switch (issue) {
    case ImportIssue::Duplicate:
        return tr("Already in the queue");
    case ImportIssue::Directory:
        return tr("Choose individual files");
    case ImportIssue::Unreadable:
        return tr("Unable to read the file");
    case ImportIssue::Unsupported:
        return tr("Unsupported format");
    case ImportIssue::Corrupt:
        return tr("Invalid or incomplete file");
    case ImportIssue::MultipleImages:
        return tr("Animation or multiple images");
    case ImportIssue::TooLarge:
        return tr("File exceeds the supported limits");
    case ImportIssue::MissingStudio:
        return tr("Install or enable Studio in the Expansion Center to open this file.");
    case ImportIssue::ExpansionPackage:
        return tr("Drop one .prex package separately to install it.");
    case ImportIssue::UnsupportedFont:
        return tr("Unsupported font data, outline type or collection");
    case ImportIssue::UnsupportedColor:
        return tr("Unsupported LUT data, color range or grid");
    case ImportIssue::UnsupportedVector:
        return tr("Unsupported drawing commands or external resources");
    case ImportIssue::UnsupportedSubtitle:
        return tr("Check the subtitle format, time codes and UTF-8 or UTF-16 encoding.");
    case ImportIssue::UnsupportedProImage:
        return tr("Unsupported camera, compression or image mode");
    case ImportIssue::MissingComposite:
        return tr("Full composite missing. Save the artwork with compatibility enabled.");
    case ImportIssue::MissingDecoder:
        return tr("Unsupported codec in this build");
    case ImportIssue::Changed:
        return tr("File changed during import");
    case ImportIssue::NonLocal:
        return tr("Only local files are supported");
    case ImportIssue::UnknownSuffix:
        return tr("Unknown file extension");
    case ImportIssue::OtherCategory:
        return tr("Outside the chosen category");
    case ImportIssue::CategoryLocked:
        return tr("Different category. Clear the list first.");
    case ImportIssue::ContentMismatch:
        return tr("File contents do not match the extension");
    case ImportIssue::MissingTool:
        return tr("Required component unavailable");
    case ImportIssue::ProtectedDocument:
        return tr("Protected document");
    case ImportIssue::UnsupportedArchive:
        return tr("Encrypted, unsafe or unsupported archive");
    case ImportIssue::UnsupportedDocument:
        return tr("Unsupported document structure, macros or linked resources");
    case ImportIssue::InvalidData:
        return tr(
            "Invalid data or unsupported structure. Check syntax, column names and row widths.");
    case ImportIssue::InvalidText:
        return tr("Expected UTF-8 or UTF-16 text with a byte order mark");
    case ImportIssue::ToolFailed:
        return tr("Cannot read the file contents");
    case ImportIssue::TimedOut:
        return tr("File check timed out");
    case ImportIssue::Canceled:
        return tr("Import canceled");
    case ImportIssue::None:
        return {};
    }
    return {};
}
