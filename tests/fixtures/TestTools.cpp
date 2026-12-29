#include <QCoreApplication>
#include <QDir>

static void registerTestTools()
{
    QDir::setSearchPaths(QStringLiteral("engineerTools"), { QStringLiteral(ENGINEER_TEST_TOOLS) });
    // Default test runs never start an installed Office suite or use a real
    // extension directory. Integration tests opt into either source separately.
    const auto isolated = QCoreApplication::applicationDirPath() + QStringLiteral("/absent");
    const auto program = qEnvironmentVariable("ENGINEER_TEST_LIBREOFFICE_PROGRAM");
    if (!program.isEmpty())
        QDir::setSearchPaths(QStringLiteral("engineerOfficeRoots"),
                             { QDir::fromNativeSeparators(program) });
    else if (qEnvironmentVariable("ENGINEER_TEST_LOCAL_OFFICE") != QStringLiteral("1"))
        QDir::setSearchPaths(QStringLiteral("engineerOfficeRoots"), { isolated });
    const auto extension = qEnvironmentVariable("ENGINEER_TEST_EXTENSIONS");
    QDir::setSearchPaths(
        QStringLiteral("engineerExtensions"),
        { extension.isEmpty() ? isolated : QDir::fromNativeSeparators(extension) });
}

Q_COREAPP_STARTUP_FUNCTION(registerTestTools)
