// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#pragma once

#include "core/FileSource.h"

#include <QDialog>
#include <QMap>

class QButtonGroup;

namespace engineer {

class CategoryDialog final : public QDialog {
    Q_OBJECT
public:
    CategoryDialog(const QMap<Category, int> &counts, Category current, QWidget *parent);
    Category selection() const;
    static QString categoryName(Category category);

private:
    QButtonGroup *m_choices;
};

} // namespace engineer
