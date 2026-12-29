// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#include "CategoryDialog.h"

#include <QButtonGroup>
#include <QDialogButtonBox>
#include <QLabel>
#include <QLocale>
#include <QPushButton>
#include <QRadioButton>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

namespace engineer {

QString CategoryDialog::categoryName(Category category)
{
    switch (category) {
    case Category::Data:
        return tr("Data files");
    case Category::Subtitle:
        return tr("Subtitles");
    case Category::Font:
        return tr("Fonts");
    case Category::Color:
        return tr("Color and LUTs");
    case Category::Vector:
        return tr("Vector graphics");
    case Category::Image:
        return tr("Images");
    case Category::Audio:
        return tr("Audio");
    case Category::Video:
        return tr("Video");
    case Category::Archive:
        return tr("Archives");
    case Category::Document:
        return tr("Office documents");
    default:
        return {};
    }
}

CategoryDialog::CategoryDialog(const QMap<Category, int> &counts, Category current, QWidget *parent)
    : QDialog(parent)
    , m_choices(new QButtonGroup(this))
{
    setObjectName(u"categoryDialog"_s);
    setWindowTitle(tr("Choose one category"));
    setWindowFlag(Qt::WindowContextHelpButtonHint, false);
    auto *layout = new QVBoxLayout(this);
    const int line = fontMetrics().height();
    layout->setContentsMargins(line, line, line, line);
    layout->setSpacing(qMax(8, line / 2));
    setMinimumWidth(line * 23);
    auto *description = new QLabel(
        tr("Choose one category to import. Other files will be skipped this time."), this);
    description->setWordWrap(true);
    layout->addWidget(description);
    layout->addSpacing(line / 4);
    for (auto it = counts.cbegin(); it != counts.cend(); ++it) {
        const auto category = it.key();
        const auto title =
            tr("%1 (%2)").arg(categoryName(category), QLocale().toString(it.value()));
        auto *button = new QRadioButton(title, this);
        button->setObjectName(u"category%1"_s.arg(int(category)));
        m_choices->addButton(button, int(category));
        layout->addWidget(button);
    }
    auto *notice = new QLabel(this);
    notice->setObjectName(u"replacementNotice"_s);
    notice->setWordWrap(true);
    layout->addWidget(notice);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    auto *confirm = buttons->button(QDialogButtonBox::Ok);
    confirm->setObjectName(u"confirmCategory"_s);
    layout->addSpacing(line / 3);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_choices, &QButtonGroup::idToggled, this, [=](int id, bool checked) {
        if (!checked)
            return;
        const bool replacing = current != Category::Unknown && current != Category(id);
        notice->setVisible(replacing);
        if (replacing)
            notice->setText(tr("This will replace the current list (%1) after the first valid file "
                               "is added. Files on disk are kept.")
                                .arg(categoryName(current)));
        confirm->setText(replacing ? tr("Replace list and import") : tr("Import"));
    });
    const auto initial = counts.contains(current) ? current : counts.firstKey();
    auto *first = m_choices->button(int(initial));
    first->setChecked(true);
    first->setFocus();
}

Category CategoryDialog::selection() const
{
    return Category(m_choices->checkedId());
}

} // namespace engineer
