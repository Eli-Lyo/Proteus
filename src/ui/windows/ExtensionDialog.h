// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#pragma once

#include "platform/ExtensionInstaller.h"

#include <QDialog>
#include <QFutureWatcher>

#include <atomic>
#include <variant>

class QLabel;
class QProgressBar;
class QPushButton;
class QVBoxLayout;

namespace engineer {

class ExtensionDialog final : public QDialog {
    Q_OBJECT
public:
    explicit ExtensionDialog(QWidget *parent, std::optional<ExtensionKind> focus = {},
                             const QString &package = {}, bool suggested = false);
    ~ExtensionDialog() override;
    void reject() override;

protected:
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private:
    enum class Operation { Install, Enable, Disable, Uninstall };
    using Result = std::variant<InstallResult, MaintenanceResult>;
    struct Entry {
        ExtensionKind kind;
        QLabel *title;
        QLabel *state;
        QPushButton *install;
        QPushButton *toggle;
        QPushButton *uninstall;
        ExtensionState status = ExtensionState::NotInstalled;
    };
    void addEntry(QVBoxLayout *layout, ExtensionKind kind);
    void refresh();
    void choose(std::optional<ExtensionKind> kind = {});
    void prepare(const QString &path, bool confirm, std::optional<ExtensionKind> expected = {});
    void start(ExtensionKind kind, Operation operation, const QString &path = {});
    void finished();
    void message(const QString &text);

    QList<Entry> m_entries;
    QLabel *m_summary;
    QLabel *m_message;
    QPushButton *m_choose;
    QPushButton *m_close;
    QProgressBar *m_progress;
    QFutureWatcher<Result> m_worker;
    std::atomic_bool m_stop = false;
    std::optional<ExtensionKind> m_pending;
    QString m_package;
    std::optional<ExtensionKind> m_requested;
    bool m_busy = false;
    Operation m_operation = Operation::Install;
};

} // namespace engineer
