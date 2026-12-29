// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#include "OfficeTools.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QSettings>

using namespace Qt::StringLiterals;

namespace engineer {
namespace {

QString registryValue(const QString &path, QSettings::Format view = QSettings::NativeFormat)
{
    QSettings key(path, view);
    key.setFallbacksEnabled(false);
    return QDir::fromNativeSeparators(key.value(u"."_s).toString().trimmed());
}

bool registeredServer(const QString &clsid, const QString &exe)
{
    auto command = registryValue(u"HKEY_CLASSES_ROOT\\CLSID\\"_s + clsid + u"\\LocalServer32"_s);
    // LocalServer32 can contain an unquoted path with spaces and /Automation.
    const auto index = command.indexOf(u'/' + exe, 0, Qt::CaseInsensitive);
    if (index < 0)
        return false;
    const auto end = index + 1 + exe.size();
    if (end < command.size() && !command[end].isSpace() && command[end] != u'"')
        return false;
    const QFileInfo server(command.first(end).remove(u'"'));
    return server.isAbsolute() && server.isFile();
}

} // namespace

bool microsoftOfficeAvailable(DocumentKind kind)
{
    // Test executables can substitute an isolated installation directory without
    // starting a user's apps. This search path is never populated by the app.
    if (!QDir::searchPaths(u"engineerOfficeRoots"_s).isEmpty())
        return false;
    switch (kind) {
    case DocumentKind::Text:
        return registeredServer(u"{000209FF-0000-0000-C000-000000000046}"_s, u"WINWORD.EXE"_s);
    case DocumentKind::Spreadsheet:
        return registeredServer(u"{00024500-0000-0000-C000-000000000046}"_s, u"EXCEL.EXE"_s);
    case DocumentKind::Presentation:
        return registeredServer(u"{91493441-5A91-11CF-8700-00AA0060263B}"_s, u"POWERPNT.EXE"_s);
    default:
        return false;
    }
}

QString installedLibreOffice()
{
    QStringList paths = QDir::searchPaths(u"engineerOfficeRoots"_s);
    if (paths.isEmpty()) {
        for (auto view : { QSettings::Registry64Format, QSettings::Registry32Format }) {
            for (const auto &root :
                 { u"HKEY_LOCAL_MACHINE\\SOFTWARE\\"_s, u"HKEY_CURRENT_USER\\SOFTWARE\\"_s }) {
                const auto uno = registryValue(root + u"LibreOffice\\UNO\\InstallPath"_s, view);
                if (!uno.isEmpty())
                    paths << uno;
                const auto app = registryValue(
                    root + u"Microsoft\\Windows\\CurrentVersion\\App Paths\\soffice.exe"_s, view);
                if (!app.isEmpty())
                    paths << QFileInfo(QString(app).remove(u'"')).path();
            }
        }
        for (const auto *variable : { "ProgramFiles", "ProgramFiles(x86)" }) {
            const auto root = QDir::fromNativeSeparators(qEnvironmentVariable(variable));
            if (!root.isEmpty())
                paths << root + u"/LibreOffice/program"_s;
        }
    }
    for (const auto &path : std::as_const(paths)) {
        const QDir dir(path);
        // Ignore stale registrations pointing at a retired, bundled runtime.
        const auto program = dir.canonicalPath();
        const auto root = QDir(extensionsDirectory()).canonicalPath();
        if (program.isEmpty() || (!root.isEmpty() && program.startsWith(root + u'/', Qt::CaseInsensitive)))
            continue;
        if (dir.isAbsolute() && QFileInfo(dir, u"soffice.com"_s).isFile()
            && QFileInfo(dir, u"soffice.bin"_s).isFile())
            return dir.absoluteFilePath(u"soffice.com"_s);
    }
    return {};
}

QString extensionsDirectory()
{
    const auto paths = QDir::searchPaths(u"engineerExtensions"_s);
    return paths.isEmpty() ? QCoreApplication::applicationDirPath() + u"/extensions"_s
                           : paths.first();
}

QList<Tool> officeTools(DocumentKind kind)
{
    if (kind == DocumentKind::Pdf || kind == DocumentKind::Unknown)
        return {};
    QList<Tool> tools;
    if (microsoftOfficeAvailable(kind) && toolAvailable(Tool::MicrosoftOffice))
        tools << Tool::MicrosoftOffice;
    if (!installedLibreOffice().isEmpty())
        tools << Tool::LibreOffice;
    return tools;
}

} // namespace engineer
