// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#include "FilePublish.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#else
#include <cerrno>
#include <unistd.h>
#endif

namespace engineer {

#ifdef Q_OS_WIN
static QString nativePath(const QString &path)
{
    const auto native = QDir::toNativeSeparators(path);
    if (native.startsWith(QStringLiteral("\\\\?\\")))
        return native;
    if (native.startsWith(QStringLiteral("\\\\")))
        return QStringLiteral("\\\\?\\UNC\\") + native.mid(2);
    return QStringLiteral("\\\\?\\") + native;
}
#endif

PublishResult publishNewFile(const QString &stage, const QString &destination)
{
    const auto parent = QFileInfo(stage).absolutePath();
    const auto target = QFileInfo(destination).absolutePath();
    if (parent != target) {
        // External encoders create a new file inside a private child of the output directory.
        const QFileInfo work(parent);
        if (work.absolutePath() != target
            || !work.fileName().startsWith(QStringLiteral(".engineer-")) || !work.isDir()
            || work.isSymLink() || work.isJunction())
            return PublishResult::Failure;
    }
#ifdef Q_OS_WIN
    // Neither replacement nor cross-volume copy is permitted, even after a lost race.
    if (MoveFileExW(nativePath(stage).toStdWString().c_str(),
                    nativePath(destination).toStdWString().c_str(), MOVEFILE_WRITE_THROUGH))
        return PublishResult::Success;
    const auto error = GetLastError();
    if (error == ERROR_FILE_EXISTS || error == ERROR_ALREADY_EXISTS
        || QFileInfo::exists(destination))
        return PublishResult::Conflict;
#else
    if (::link(QFile::encodeName(stage).constData(), QFile::encodeName(destination).constData())
        == 0) {
        QFile::remove(stage);
        return PublishResult::Success;
    }
    if (errno == EEXIST)
        return PublishResult::Conflict;
#endif
    return PublishResult::Failure;
}

} // namespace engineer
