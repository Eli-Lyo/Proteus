// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#pragma once

#include <QHash>
#include <QObject>
#include <QString>
#include <QStringList>

class QSettings;
class QTranslator;

class LanguageManager final : public QObject {
    Q_OBJECT

public:
    explicit LanguageManager(QSettings &settings);

    static QStringList languageIds();
    QString nativeName(const QString &id) const;
    QString currentId() const;
    QString warning() const;
    void setLanguage(const QString &id);

signals:
    void languageChanged();

private:
    void apply(const QString &id);

    QSettings &m_settings;
    QHash<QString, QTranslator *> m_catalogs;
    QString m_currentId;
    QString m_warning;
};
