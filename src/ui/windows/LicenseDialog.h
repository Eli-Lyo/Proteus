// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#pragma once

#include <QDialog>

class LicenseDialog final : public QDialog {
    Q_OBJECT

public:
    explicit LicenseDialog(QWidget *parent);
};
