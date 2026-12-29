#pragma once

#include "app/FileImporter.h"
#include "ui/LanguageManager.h"
#include "ui/models/FileTableModel.h"
#include "ui/windows/MainWindow.h"

#include <QApplication>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QMimeData>
#include <QSettings>
#include <QTableView>
#include <QTemporaryDir>

namespace fixtures {

using namespace Qt::StringLiterals;
using namespace engineer;

struct Session {
    QTemporaryDir dir;
    QSettings settings{ dir.filePath(u"settings.ini"_s), QSettings::IniFormat };
    LanguageManager languages{ settings };
    MainWindow window{ languages, settings };
    QTableView *view = window.findChild<QTableView *>("fileView");
    FileImporter *importer = window.findChild<FileImporter *>();
    FileTableModel *source = window.findChild<FileTableModel *>();
    QAbstractItemModel *model = view->model();

    Session()
    {
        window.setAttribute(Qt::WA_DontShowOnScreen);
        window.show();
        QCoreApplication::processEvents();
    }

    QString path(const QString &file) const
    {
        return dir.filePath(file);
    }
    QUrl url(const QString &file) const
    {
        return QUrl::fromLocalFile(path(file));
    }

    bool drop(const QList<QUrl> &urls, QWidget *target = nullptr,
              Qt::DropActions actions = Qt::CopyAction | Qt::MoveAction)
    {
        if (!target)
            target = view->viewport();

        QMimeData mime;
        mime.setUrls(urls);
        const QPointF pos = target->rect().center();
        // A move request must never lead Explorer to delete files after a drop.
        QDragEnterEvent enter(pos, actions, &mime, Qt::LeftButton, Qt::ShiftModifier);
        QApplication::sendEvent(target, &enter);
        if (!enter.isAccepted() || enter.dropAction() != Qt::CopyAction)
            return false;
        QDropEvent drop(pos, actions, &mime, Qt::LeftButton, Qt::ShiftModifier);
        QApplication::sendEvent(target, &drop);
        return drop.isAccepted() && drop.dropAction() == Qt::CopyAction;
    }
};

// Exercise Qt file and category dialogs without opening visible modal windows.
class DialogGuard final : public QObject {
public:
    DialogGuard()
    {
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        qApp->installEventFilter(this);
    }

    ~DialogGuard() override
    {
        qApp->removeEventFilter(this);
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, false);
    }

    bool eventFilter(QObject *object, QEvent *event) override
    {
        if (event->type() == QEvent::Polish) {
            if (auto *dialog = qobject_cast<QDialog *>(object))
                dialog->setAttribute(Qt::WA_DontShowOnScreen);
        }
        return false;
    }
};

} // namespace fixtures
