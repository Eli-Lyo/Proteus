// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#include "ui/LanguageManager.h"
#include "ui/windows/MainWindow.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QIcon>
#include <QImageReader>
#include <QScreen>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTimer>

#include <optional>

namespace {
// Exercise the packaged Qt plugins and embedded catalogs without opening a user file.
int portableCheck(MainWindow &window, LanguageManager &languages, const QTemporaryDir &profile)
{
    if (QGuiApplication::windowIcon().pixmap(32, 32).isNull())
        return 24;
    for (const auto &id : LanguageManager::languageIds()) {
        languages.setLanguage(id);
        if (languages.currentId() != id || !languages.warning().isEmpty())
            return 21;
    }
    const auto image = window.grab().toImage();
    if (image.isNull())
        return 22;
    const auto sample = image.scaledToWidth(96);
    for (const auto *format : { "png", "jpeg", "webp", "tiff" }) {
        const auto file = profile.filePath(QStringLiteral("sample.") + QString::fromLatin1(format));
        if (!sample.save(file, format) || QImage(file).size() != sample.size())
            return 23;
    }
    return 0;
}
} // namespace

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QImageReader::setAllocationLimit(512);
    QCoreApplication::setApplicationName(QStringLiteral("Proteus"));
    QCoreApplication::setApplicationVersion(QStringLiteral(ENGINEER_VERSION));
    QGuiApplication::setApplicationDisplayName(QCoreApplication::applicationName());

    std::optional<QTemporaryDir> testProfile;
    QString directory;
    if (qEnvironmentVariable("PROTEUS_PORTABLE_TEST") == QStringLiteral("1")) {
        if (!testProfile.emplace().isValid())
            return 20;
        directory = testProfile->path();
        QCoreApplication::setLibraryPaths({ QCoreApplication::applicationDirPath() });
    } else {
        directory = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    }
    const auto path = QDir(directory).filePath(QStringLiteral("settings.ini"));
    // Preserve the original language and output folder without replacing either profile.
    if (!testProfile && !directory.isEmpty() && !QFileInfo::exists(path)) {
        const QDir current(directory);
        for (const auto &legacy : { QStringLiteral("../Proreus/settings.ini"),
                                    QStringLiteral("../engineer_sample/settings.ini") }) {
            const auto previous = QDir::cleanPath(current.filePath(legacy));
            if (QFileInfo(previous).isFile()) {
                if (QDir().mkpath(directory))
                    QFile::copy(previous, path);
                break;
            }
        }
    }
    QSettings settings(path, QSettings::IniFormat);
    LanguageManager languages(settings);
    MainWindow window(languages, settings);
    QGuiApplication::setWindowIcon(window.windowIcon());
    window.resize(window.size().boundedTo(window.screen()->availableSize() * 0.9));
    if (testProfile) {
        window.setAttribute(Qt::WA_DontShowOnScreen);
        QTimer::singleShot(0, &window, [&] {
            QCoreApplication::exit(portableCheck(window, languages, *testProfile));
        });
    }
    window.show();
    return app.exec();
}
