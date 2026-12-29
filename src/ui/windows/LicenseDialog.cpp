// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#include "LicenseDialog.h"

#include <QComboBox>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QFile>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScreen>
#include <QTextBrowser>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

LicenseDialog::LicenseDialog(QWidget *parent) : QDialog(parent)
{
    setObjectName(u"licenseDialog"_s);
    setWindowTitle(tr("Third-party licenses"));
    auto *layout = new QVBoxLayout(this);
    auto *list = new QComboBox(this);
    list->setAccessibleName(tr("Document"));
    list->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    list->addItem(tr("Component inventory"), u"THIRD_PARTY_NOTICES.md"_s);
    list->addItem(tr("License review (Simplified Chinese)"), u"docs/LICENSING.zh-CN.md"_s);
    list->addItem(tr("Attribution and origin"), u"AUTHORS.md"_s);
    list->addItem(u"GPL 3.0  ·  Proteus / FFmpeg"_s, u"LICENSE"_s);
    list->addItem(u"LGPL 3.0  ·  Qt / libheif"_s,
                  u"third_party/ffmpeg/FFmpeg-COPYING.LGPLv3.txt"_s);
    list->addItem(u"LGPL 2.1  ·  LibRaw"_s, u"third_party/pro-raw/LibRaw-LICENSE.LGPL.txt"_s);
    list->addItem(u"LibRaw  ·  COPYRIGHT"_s, u"third_party/pro-raw/LibRaw-COPYRIGHT.txt"_s);
    list->addItem(u"LGPL 2.1  ·  FFmpeg"_s, u"third_party/ffmpeg/FFmpeg-COPYING.LGPLv2.1.txt"_s);
    list->addItem(u"GNU Library GPL 2.0  ·  LAME"_s, u"third_party/ffmpeg/lame-COPYING.txt"_s);
    list->addItem(u"FFmpeg  ·  LICENSE.md"_s, u"third_party/ffmpeg/FFmpeg-LICENSE.md"_s);
    list->addItem(u"libvpx  ·  PATENTS"_s, u"third_party/ffmpeg/libvpx-PATENTS.txt"_s);
    list->addItem(u"dav1d  ·  PATENTS"_s, u"third_party/ffmpeg/dav1d-PATENTS.txt"_s);
    list->addItem(u"GCC Runtime Library Exception 3.1"_s,
                  u"third_party/ffmpeg/GCC-COPYING.RUNTIME.txt"_s);
    list->addItem(u"LGPL 2.1  ·  libiconv"_s, u"third_party/ffmpeg/libiconv-COPYING.LIB.txt"_s);
    layout->addWidget(list);
    auto *row = new QHBoxLayout;
    auto *query = new QLineEdit(this);
    query->setPlaceholderText(tr("Search this document"));
    query->setClearButtonEnabled(true);
    auto *next = new QPushButton(tr("Find next"), this);
    row->addWidget(query);
    row->addWidget(next);
    layout->addLayout(row);
    auto *view = new QTextBrowser(this);
    view->setOpenLinks(false);
    layout->addWidget(view);
    auto *status = new QLabel(this);
    status->setWordWrap(true);
    layout->addWidget(status);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);
    const auto hint = tr("Documents are stored offline. Web links open in your browser.");
    const auto load = [=, this] {
        status->setText(hint);
        const auto name = list->currentData().toString();
        QFile file(u":/legal/"_s + name);
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
            view->setPlainText(tr("Document unavailable."));
            return;
        }
        const auto text = QString::fromUtf8(file.readAll());
        if (name.endsWith(u".md"_s))
            view->setMarkdown(text);
        else
            view->setPlainText(text);
        view->moveCursor(QTextCursor::Start);
    };
    connect(view, &QTextBrowser::anchorClicked, this, [=, this](const QUrl &url) {
        if (url.scheme() == u"https"_s && !url.host().isEmpty()) {
            QDesktopServices::openUrl(url);
            return;
        }
        for (int i = 0; i < list->count(); ++i) {
            if (list->itemData(i).toString().section(u'/', -1) == url.fileName()) {
                list->setCurrentIndex(i);
                return;
            }
        }
        status->setText(tr("See the corresponding file in the source package."));
    });
    connect(list, &QComboBox::currentIndexChanged, this, load);
    connect(query, &QLineEdit::textChanged, this, [=] {
        view->moveCursor(QTextCursor::Start);
        status->setText(hint);
        next->setEnabled(!query->text().isEmpty());
    });
    next->setEnabled(false);
    connect(next, &QPushButton::clicked, this, [=, this] {
        status->setText(hint);
        if (!view->find(query->text())) {
            view->moveCursor(QTextCursor::Start);
            if (!view->find(query->text()))
                status->setText(tr("No match in this document."));
        }
    });
    connect(query, &QLineEdit::returnPressed, next, &QPushButton::click);
    next->setAutoDefault(false);
    load();
    resize(QSize(760, 560).boundedTo(screen()->availableSize() * 0.9));
}
