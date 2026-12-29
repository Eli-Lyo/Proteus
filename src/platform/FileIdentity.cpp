// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#include "FileIdentity.h"

#include <QFile>
#include <QFileInfo>

#ifdef Q_OS_WIN
#include <io.h>
#include <qt_windows.h>
#endif

namespace engineer {

QString fileIdentity(QFile &file, const QFileInfo &info)
{
#ifdef Q_OS_WIN
    const int fd = file.handle();
    if (fd >= 0) {
        const auto handle = reinterpret_cast<HANDLE>(_get_osfhandle(fd));
        BY_HANDLE_FILE_INFORMATION details{};
        if (GetFileInformationByHandle(handle, &details)
            && (details.nFileIndexHigh || details.nFileIndexLow)) {
            return QStringLiteral("id:%1:%2:%3")
                .arg(details.dwVolumeSerialNumber)
                .arg(details.nFileIndexHigh)
                .arg(details.nFileIndexLow);
        }
    }
#else
    Q_UNUSED(file)
#endif
    auto path = info.canonicalFilePath();
    if (path.isEmpty())
        path = info.absoluteFilePath();
#ifdef Q_OS_WIN
    path = path.toCaseFolded();
#endif
    return QStringLiteral("path:") + path;
}

} // namespace engineer
