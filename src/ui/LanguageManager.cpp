// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#include "LanguageManager.h"

#include <QCoreApplication>
#include <QLocale>
#include <QSettings>
#include <QTranslator>

namespace {
const auto kLanguageKey = QStringLiteral("ui/language");
const auto kEnglish = QStringLiteral("en");

//: Use the native name of the catalog's language. It stays the same across UI languages.
constexpr auto kNativeName = QT_TRANSLATE_NOOP("LanguageManager", "English");
} // namespace

LanguageManager::LanguageManager(QSettings &settings)
    : m_settings(settings)
{
    for (const auto &id : languageIds()) {
        if (id == kEnglish)
            continue;

        auto *catalog = new QTranslator(this);
        if (catalog->load(QStringLiteral(":/i18n/app_%1.qm").arg(id)) && catalog->language() == id
            && !catalog->translate("LanguageManager", kNativeName).isEmpty()) {
            m_catalogs.insert(id, catalog);
        }
    }
    apply(m_settings.value(kLanguageKey, kEnglish).toString());
}

QStringList LanguageManager::languageIds()
{
    return { QStringLiteral("zh_CN"), QStringLiteral("zh_TW"), kEnglish };
}

QString LanguageManager::nativeName(const QString &id) const
{
    if (id == kEnglish)
        return QString::fromLatin1(kNativeName);

    const auto *catalog = m_catalogs.value(id);
    return catalog ? catalog->translate("LanguageManager", kNativeName) : id;
}

QString LanguageManager::currentId() const
{
    return m_currentId;
}

QString LanguageManager::warning() const
{
    return m_warning;
}

void LanguageManager::setLanguage(const QString &id)
{
    apply(id);
    if (m_currentId == id) {
        m_settings.setValue(kLanguageKey, id);
        m_settings.sync();
        if (m_settings.status() != QSettings::NoError)
            m_warning = tr("Could not save the language for the next launch.");
    }
    emit languageChanged();
}

void LanguageManager::apply(const QString &id)
{
    m_warning.clear();
    if (id == m_currentId && !m_currentId.isEmpty())
        return;

    if (auto *previous = m_catalogs.value(m_currentId))
        QCoreApplication::removeTranslator(previous);

    m_currentId = kEnglish;
    if (id != kEnglish) {
        auto *catalog = m_catalogs.value(id);
        if (catalog && QCoreApplication::installTranslator(catalog))
            m_currentId = id;
        else
            m_warning = tr("The selected language is unavailable. Using English.");
    }
    QLocale::setDefault(QLocale(m_currentId));
}
