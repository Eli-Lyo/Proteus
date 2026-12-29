// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#include "ExtensionDialog.h"

#include "app/FileImporter.h"
#include "platform/OfficeTools.h"

#include <QDialogButtonBox>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QMimeData>
#include <QProgressBar>
#include <QPushButton>
#include <QVBoxLayout>
#include <QtConcurrentRun>

using namespace Qt::StringLiterals;

namespace engineer {
namespace {
QString name(ExtensionKind kind)
{
    return kind == ExtensionKind::Studio ? u"Studio"_s : u"Office"_s;
}

QString droppedPackage(const QMimeData *data)
{
    const auto urls = data->urls();
    if (urls.size() != 1 || !FileImporter::isLocalInput(urls.first()))
        return {};
    const auto path = urls.first().toLocalFile();
    return path.endsWith(u".prex", Qt::CaseInsensitive) ? path : QString{};
}

QLabel *label(QWidget *parent, const QString &text = {})
{
    auto *result = new QLabel(text, parent);
    result->setTextFormat(Qt::PlainText);
    result->setWordWrap(true);
    return result;
}
} // namespace

ExtensionDialog::ExtensionDialog(QWidget *parent, std::optional<ExtensionKind> focus,
                                 const QString &package, bool suggested)
    : QDialog(parent)
{
    setWindowTitle(tr("Expansion Center"));
    setWindowFlag(Qt::WindowContextHelpButtonHint, false);
    setAcceptDrops(true);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(18, 16, 18, 14);
    layout->setSpacing(12);
    auto *heading = new QHBoxLayout;
    m_summary = new QLabel(this);
    auto font = m_summary->font();
    font.setBold(true);
    font.setPointSizeF(font.pointSizeF() * 1.2);
    m_summary->setFont(font);
    heading->addWidget(m_summary, 1);
    m_choose = new QPushButton(tr("Install from file…"), this);
    m_choose->setObjectName(u"installLocalButton"_s);
    heading->addWidget(m_choose);
    connect(m_choose, &QPushButton::clicked, this, [this] { choose(); });
    layout->addLayout(heading);

    if (suggested)
        m_requested = focus;
    addEntry(layout, ExtensionKind::Studio);
    if (extensionState(ExtensionKind::Office, extensionsDirectory()) != ExtensionState::NotInstalled)
        addEntry(layout, ExtensionKind::Office);

    auto *location = new QHBoxLayout;
    auto *pathLabel = new QLabel(tr("Installation folder"), this);
    auto *path = new QLineEdit(QDir::toNativeSeparators(extensionsDirectory()), this);
    path->setReadOnly(true);
    path->setAcceptDrops(false);
    path->setCursorPosition(0);
    path->setToolTip(path->text());
    pathLabel->setBuddy(path);
    location->addWidget(pathLabel);
    location->addWidget(path, 1);
    layout->addLayout(location);
    layout->addWidget(label(this, tr("Drop one .prex package here or choose a local file. "
                                     "Compatible Studio ZIPs are also supported.")));

    m_message = label(this);
    m_message->setObjectName(u"expansionMessage"_s);
    m_message->hide();
    layout->addWidget(m_message);
    m_progress = new QProgressBar(this);
    m_progress->setAccessibleName(tr("Package verification and installation"));
    m_progress->hide();
    layout->addWidget(m_progress);
    auto *buttons = new QDialogButtonBox(this);
    m_close = buttons->addButton(tr("Close"), QDialogButtonBox::RejectRole);
    layout->addWidget(buttons);
    connect(m_close, &QPushButton::clicked, this, &ExtensionDialog::reject);
    connect(&m_worker, &QFutureWatcherBase::progressValueChanged, m_progress,
            &QProgressBar::setValue);
    connect(&m_worker, &QFutureWatcherBase::finished, this, &ExtensionDialog::finished);
    refresh();
    if (!package.isEmpty()) {
        prepare(package, true);
    } else if (focus) {
        for (const auto &entry : std::as_const(m_entries)) {
            if (entry.kind == focus && entry.install)
                (entry.install->isEnabled() ? entry.install : entry.toggle)->setFocus();
        }
        if (suggested && *focus == ExtensionKind::Studio)
            message(tr("Enable or install Studio to retry the skipped files automatically."));
    }
    const int width = qMax(560, fontMetrics().averageCharWidth() * 73);
    setMinimumSize(width, layout->totalHeightForWidth(width));
    resize(minimumSize());
}

ExtensionDialog::~ExtensionDialog()
{
    m_stop = true;
    m_worker.waitForFinished();
}

void ExtensionDialog::addEntry(QVBoxLayout *layout, ExtensionKind kind)
{
    const bool studio = kind == ExtensionKind::Studio;
    const auto id = name(kind);
    auto *frame = new QFrame(this);
    frame->setFrameShape(QFrame::StyledPanel);
    auto *body = new QVBoxLayout(frame);
    body->setContentsMargins(12, 10, 12, 10);
    auto *header = new QHBoxLayout;
    auto *title = new QLabel(frame);
    auto font = title->font();
    font.setBold(true);
    title->setFont(font);
    auto *status = new QLabel(frame);
    status->setObjectName(extensionName(kind) + u"State"_s);
    header->addWidget(title, 1);
    header->addWidget(status);
    body->addLayout(header);
    body->addWidget(
        label(frame, studio ? tr("RAW, DNG, layered images, HDR, professional audio and "
                                 "video, animation, subtitles, vector graphics, fonts and LUTs.")
                            : tr("Office conversion is built in. This old expansion is unused and can be removed.")));
    auto *row = new QHBoxLayout;
    if (studio)
        row->addWidget(label(frame, tr("Package %1 MiB, installed %2 MiB")
                                       .arg(u"12.3"_s, u"31.4"_s)), 1);
    else
        row->addStretch();
    const auto button = [&](const QString &key, const QString &text) {
        auto *result = new QPushButton(text, frame);
        result->setObjectName(key + id + u"Button"_s);
        result->setAutoDefault(false);
        row->addWidget(result);
        return result;
    };
    auto *install = studio ? button(u"install"_s, tr("Install…")) : nullptr;
    auto *toggle = studio ? button(u"toggle"_s, tr("Disable")) : nullptr;
    auto *uninstall = button(u"uninstall"_s, tr("Uninstall…"));
    body->addLayout(row);
    layout->addWidget(frame);
    m_entries.append({ kind, title, status, install, toggle, uninstall });
    if (studio) {
        connect(install, &QPushButton::clicked, this, [this, kind] {
            if (m_pending == kind)
                start(kind, Operation::Install, m_package);
            else
                choose(kind);
        });
        connect(toggle, &QPushButton::clicked, this, [this, kind] {
            const auto state = extensionState(kind, extensionsDirectory());
            if (state == ExtensionState::Disabled || state == ExtensionState::Enabled)
                start(kind, state == ExtensionState::Disabled ? Operation::Enable : Operation::Disable);
            else
                refresh();
        });
    }
    connect(uninstall, &QPushButton::clicked, this, [this, kind] {
        if (QMessageBox::question(
                this, tr("Uninstall %1?").arg(name(kind)),
                tr("Remove this expansion from this copy of Proteus? "
                   "Your source files, results and original package will be kept."),
                QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel)
            == QMessageBox::Yes)
            start(kind, Operation::Uninstall);
    });
}

void ExtensionDialog::refresh()
{
    int count = 0;
    int available = 0;
    const auto root = extensionsDirectory();
    m_choose->setEnabled(!m_busy);
    for (auto &entry : m_entries) {
        QString version;
        entry.status = extensionState(entry.kind, root, &version);
        const bool missing = entry.status == ExtensionState::NotInstalled;
        const bool enabled = entry.status == ExtensionState::Enabled;
        if (entry.kind == ExtensionKind::Office) {
            const bool legacy = entry.status == ExtensionState::Legacy;
            entry.title->parentWidget()->setVisible(!missing);
            entry.title->setText(tr("Old Office expansion") + u"  "_s + version);
            entry.state->setText(legacy ? tr("Unused") : tr("Check installation folder"));
            entry.uninstall->setEnabled(!m_busy && legacy);
            continue;
        }
        const bool retired = entry.status == ExtensionState::Legacy;
        const bool installed = enabled || entry.status == ExtensionState::Disabled;
        ++available;
        count += installed;
        if (version.isEmpty())
            version = extensionVersion(entry.kind);
        entry.title->setText(name(entry.kind) + u"  "_s + version);
        entry.state->setText(missing   ? tr("Not installed")
                             : enabled   ? tr("Enabled")
                             : installed ? tr("Disabled")
                             : retired   ? tr("Remove this old version before installing the new Studio.")
                                         : tr("Check installation folder"));
        entry.install->setVisible(!installed && !retired);
        entry.install->setEnabled(!m_busy && missing);
        entry.install->setText(m_pending == entry.kind ? tr("Install") : tr("Install…"));
        entry.toggle->setText(enabled ? tr("Disable") : tr("Enable"));
        entry.toggle->setVisible(installed);
        entry.uninstall->setVisible(installed || retired);
        entry.toggle->setEnabled(!m_busy && installed);
        entry.uninstall->setEnabled(!m_busy && (installed || retired));
    }
    m_summary->setText(tr("%1 of %2 installed").arg(count).arg(available));
}

void ExtensionDialog::message(const QString &text)
{
    m_message->setText(text);
    m_message->show();
    // A dropped package adds a confirmation to an already visible dialog.
    // Qt's plain minimumSizeHint does not account for the wrapped descriptions.
    if (isVisible()) {
        layout()->invalidate();
        setMinimumHeight(layout()->totalHeightForWidth(minimumWidth()));
    }
}

void ExtensionDialog::choose(std::optional<ExtensionKind> kind)
{
    if (m_busy)
        return;
    const auto path = QFileDialog::getOpenFileName(this, tr("Select extension package"), {},
                                                   tr("Expansion packages (*.prex *.zip)"));
    if (path.isEmpty())
        return;
    prepare(path, false, kind);
}

void ExtensionDialog::dragEnterEvent(QDragEnterEvent *event)
{
    if (!m_busy && event->possibleActions().testFlag(Qt::CopyAction)
        && !droppedPackage(event->mimeData()).isEmpty()) {
        event->setDropAction(Qt::CopyAction);
        event->accept();
    }
}

void ExtensionDialog::dropEvent(QDropEvent *event)
{
    const auto path = droppedPackage(event->mimeData());
    if (m_busy || !event->possibleActions().testFlag(Qt::CopyAction) || path.isEmpty())
        return;
    event->setDropAction(Qt::CopyAction);
    event->accept();
    prepare(path, true);
}

void ExtensionDialog::prepare(const QString &path, bool confirm,
                              std::optional<ExtensionKind> expected)
{
    m_pending.reset();
    m_package.clear();
    refresh();
    const bool local = FileImporter::isLocalInput(QUrl::fromLocalFile(path));
    const bool supported = path.endsWith(u".prex", Qt::CaseInsensitive)
                           || path.endsWith(u".zip", Qt::CaseInsensitive);
    const auto kind = local && supported ? packageKind(path) : std::nullopt;
    if (!kind) {
        message(tr("Unrecognized or incompatible package. No files were installed."));
        return;
    }
    if (expected && kind != expected) {
        message(tr("Select a compatible %1 package.").arg(name(*expected)));
        return;
    }
    if (extensionState(*kind, extensionsDirectory()) != ExtensionState::NotInstalled) {
        message(tr("%1 already has an installation folder. No files were overwritten.")
                    .arg(name(*kind)));
        return;
    }
    if (!confirm) {
        start(*kind, Operation::Install, path);
        return;
    }
    m_package = path;
    m_pending = kind;
    message(tr("Install %1 from %2? Click Install on the matching row to confirm.")
                .arg(name(*kind), QFileInfo(path).fileName()));
    refresh();
}

void ExtensionDialog::start(ExtensionKind kind, Operation operation, const QString &path)
{
    if (m_busy)
        return;
    m_busy = true;
    m_operation = operation;
    m_stop = false;
    const bool installing = operation == Operation::Install;
    m_progress->setRange(0, installing ? 100 : 0);
    m_progress->setValue(0);
    m_progress->show();
    m_close->setText(installing ? tr("Cancel") : tr("Close"));
    m_close->setEnabled(installing);
    message(installing ? tr("Checking and installing the extension…")
                       : tr("Checking installed files…"));
    refresh();
    m_worker.setFuture(QtConcurrent::run(
        [this, root = extensionsDirectory(), kind, operation, path](QPromise<Result> &promise) {
            if (operation == Operation::Install) {
                promise.setProgressRange(0, 100);
                const auto result = installExtension(
                    kind, path, root, [this] { return m_stop.load(); },
                    [&](int value) { promise.setProgressValue(value); });
                promise.addResult(Result{ result });
            } else {
                const auto result =
                    operation == Operation::Uninstall
                        ? uninstallExtension(kind, root)
                        : setExtensionEnabled(kind, root, operation == Operation::Enable);
                promise.addResult(Result{ result });
            }
        }));
}

void ExtensionDialog::reject()
{
    if (!m_busy) {
        QDialog::reject();
        return;
    }
    if (m_operation == Operation::Install) {
        m_stop = true;
        m_close->setEnabled(false);
        message(tr("Canceling…"));
    }
}

void ExtensionDialog::finished()
{
    const auto result = m_worker.result();
    m_busy = false;
    m_progress->hide();
    m_close->setText(tr("Close"));
    m_close->setEnabled(true);
    const bool prompted = m_pending.has_value();
    m_pending.reset();
    m_package.clear();
    refresh();
    if (const auto *status = std::get_if<InstallResult>(&result)) {
        switch (*status) {
        case InstallResult::Installed:
            message(tr("Installation complete."));
            break;
        case InstallResult::AlreadyInstalled:
            message(tr("The destination already exists. No files were overwritten."));
            return;
        case InstallResult::InvalidPackage:
            message(tr("Package verification failed. Check the package version and contents."));
            return;
        case InstallResult::WriteError:
            message(tr("Cannot install the extension. Check free space and write access."));
            return;
        case InstallResult::Canceled:
            message(tr("Installation canceled."));
            return;
        }
    } else {
        switch (std::get<MaintenanceResult>(result)) {
        case MaintenanceResult::Unsafe:
            message(tr("Unexpected or changed files found. Check the installation folder before "
                       "trying again."));
            return;
        case MaintenanceResult::Failed:
            message(tr(
                "Cannot change this expansion. Close programs using it and check write access."));
            return;
        case MaintenanceResult::Success:
            message(m_operation == Operation::Enable    ? tr("Expansion enabled.")
                    : m_operation == Operation::Disable ? tr("Expansion disabled.")
                                                        : tr("Expansion uninstalled."));
            break;
        }
    }
    if ((prompted && m_operation == Operation::Install)
        || (m_requested
            && extensionState(*m_requested, extensionsDirectory()) == ExtensionState::Enabled))
        accept();
}

} // namespace engineer
