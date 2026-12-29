// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#include "ToolProcess.h"
#include "ExtensionInstaller.h"
#include "FFmpegLibraries.h"
#include "OfficeTools.h"
#include "OfficeWorkerDigest.h"

#include <QCryptographicHash>
#include <QFile>

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QScopeGuard>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

using namespace Qt::StringLiterals;

namespace engineer {

static std::optional<ExtensionKind> extensionFor(Tool tool)
{
    switch (tool) {
    case Tool::ProImaging:
    case Tool::ProAudio:
    case Tool::ProAudioProbe:
    case Tool::ProVideo:
    case Tool::VideoProbe:
    case Tool::Subtitle:
    case Tool::Vector:
    case Tool::Fonts:
    case Tool::Color:
        return ExtensionKind::Studio;
    default:
        return {};
    }
}

QString toolPath(Tool tool)
{
    // Tests register the build's matching deployment with QDir::setSearchPaths.
    // The application never resolves programs through PATH or an input directory.
    const auto roots = QDir::searchPaths(u"engineerTools"_s);
    const auto base = roots.isEmpty() ? QCoreApplication::applicationDirPath() + u"/tools/"_s
                                      : roots.first() + u'/';
    switch (tool) {
    case Tool::Probe:
        return base + u"ffmpeg/ffprobe.exe"_s;
    case Tool::Transcode:
        return base + u"ffmpeg/ffmpeg.exe"_s;
    case Tool::MicrosoftOffice:
        return base + u"office/engineer_office.exe"_s;
    case Tool::LibreOffice:
        return installedLibreOffice();
    case Tool::ProImaging:
        return extensionsDirectory() + u"/studio/engineer_pro_imaging.exe"_s;
    case Tool::ProAudio:
    case Tool::ProVideo:
        return extensionsDirectory() + u"/studio/ffmpeg.exe"_s;
    case Tool::ProAudioProbe:
    case Tool::VideoProbe:
        return extensionsDirectory() + u"/studio/ffprobe.exe"_s;
    case Tool::Fonts:
        return extensionsDirectory() + u"/studio/engineer_fonts.exe"_s;
    case Tool::Color:
        return extensionsDirectory() + u"/studio/engineer_color.exe"_s;
    case Tool::Subtitle:
        return extensionsDirectory() + u"/studio/engineer_subtitle.exe"_s;
    case Tool::Vector:
        return extensionsDirectory() + u"/studio/engineer_vector.exe"_s;
    case Tool::Archive:
        return base + u"archive/engineer_archive.exe"_s;
    case Tool::Pdf:
        return base + u"pdf/engineer_pdf.exe"_s;
    }
    return {};
}

bool toolAvailable(Tool tool)
{
    const QFileInfo file(toolPath(tool));
    if (!file.isAbsolute() || !file.isFile())
        return false;
    // Reject an incomplete deployment before Windows tries to resolve an
    // absent library from another installation or displays a loader dialog.
    if (tool == Tool::Probe || tool == Tool::Transcode) {
        const auto dir = file.dir();
        for (const auto *name : ffmpegLibraries) {
            const QFileInfo dll(dir, QString::fromLatin1(name));
            if (!dll.isFile() || dll.size() <= 0)
                return false;
        }
    }
    if (const auto kind = extensionFor(tool))
        return validInstallation(*kind, file.absolutePath());
    if (tool == Tool::Archive)
        return QFileInfo(file.dir(), u"archive.dll"_s).isFile();
    if (tool == Tool::Pdf)
        return QFileInfo(file.dir(), u"pdfium.dll"_s).isFile();
    if (tool == Tool::MicrosoftOffice) {
        QFile worker(file.absoluteFilePath());
        QCryptographicHash hash(QCryptographicHash::Sha256);
        return !file.isSymLink() && worker.open(QIODevice::ReadOnly) && hash.addData(&worker)
               && hash.result().toHex() == officeWorkerSha256;
    }
    return true;
}

ToolResult runTool(Tool tool, const QStringList &arguments, int timeoutMs,
                   const CancelCheck &canceled, const OutputSink &sink)
{
    if (canceled && canceled())
        return { ToolStatus::Canceled };
    if (!toolAvailable(tool))
        return { ToolStatus::Missing };
    QProcess process;
    const auto program = toolPath(tool);
    const auto directory = QFileInfo(program).absolutePath();
    process.setWorkingDirectory(directory);
    const bool microsoft = tool == Tool::MicrosoftOffice;
    if (!microsoft)
        process.setStandardInputFile(QProcess::nullDevice());
    process.setStandardErrorFile(QProcess::nullDevice());
    auto env = QProcessEnvironment::systemEnvironment();
    for (const auto &key : { u"FFREPORT"_s, u"URE_BOOTSTRAP"_s, u"UNO_PATH"_s, u"PYTHONHOME"_s,
                             u"PYTHONPATH"_s, u"UserInstallation"_s })
        env.remove(key);
    const auto windows = env.value(u"SystemRoot"_s);
    env.insert(u"PATH"_s,
               QDir::toNativeSeparators(directory + u';' + windows + u"/System32;"_s + windows));
    if (const auto kind = extensionFor(tool);
        kind && !validStudioWorker(directory, QFileInfo(toolPath(tool)).fileName()))
        return { ToolStatus::Missing };
    if (microsoft) {
        // The portable build keeps the common x64 runtime beside the host.
        const auto roots = QDir::searchPaths(u"engineerTools"_s);
        const auto host = roots.isEmpty() ? QCoreApplication::applicationDirPath()
                                          : QFileInfo(roots.first()).absolutePath();
        env.insert(u"PATH"_s, env.value(u"PATH"_s) + u';' + QDir::toNativeSeparators(host));
    }
    const bool qtExtension = tool == Tool::ProImaging || tool == Tool::Subtitle
                             || tool == Tool::Vector || tool == Tool::Fonts || tool == Tool::Color;
    if (qtExtension || tool == Tool::Pdf || tool == Tool::Archive) {
        // The separate x64 process reuses the application's Qt and image codecs.
        // Tests may point at a deployment while using a temporary extension root.
        const auto roots = QDir::searchPaths(u"engineerTools"_s);
        auto runtime = roots.isEmpty() ? QCoreApplication::applicationDirPath()
                                       : QFileInfo(roots.first()).absolutePath();
        auto plugins = runtime;
        QString binaries = runtime;
#ifdef QT_DEBUG
        // The optional package is always Release. Developer Debug builds only
        // deploy Qt*d.dll and can borrow the release Qt runtime from their kit.
        if (qtExtension) {
            binaries += u';' + QString::fromUtf8(ENGINEER_QT_RELEASE_BIN);
            plugins = QString::fromUtf8(ENGINEER_QT_RELEASE_BIN) + u"/../plugins"_s;
        }
#endif
        env.remove(u"QT_QPA_PLATFORM_PLUGIN_PATH"_s);
        env.remove(u"QT_IMAGEIO_MAXALLOC"_s);
        env.insert(u"QT_PLUGIN_PATH"_s, QDir::toNativeSeparators(plugins));
        env.insert(u"PATH"_s, QDir::toNativeSeparators(binaries) + u';' + env.value(u"PATH"_s));
    }
    env.insert(u"SAL_DISABLE_OPENCL"_s, u"1"_s);
    env.insert(u"SAL_DISABLESKIA"_s, u"1"_s);
    process.setProcessEnvironment(env);
#ifdef Q_OS_WIN
    // Assign the entire process tree at creation, before soffice can start a child.
    HANDLE job = CreateJobObjectW(nullptr, nullptr);
    if (!job)
        return {};
    const auto closeJob = qScopeGuard([&] { CloseHandle(job); });
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags =
        JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_JOB_MEMORY;
    limits.JobMemoryLimit =
        SIZE_T(tool == Tool::Probe || tool == Tool::Pdf ? 1536 : 4096) * 1024 * 1024;
    if (!SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof(limits)))
        return {};
    SIZE_T size = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
    if (!size)
        return {};
    QByteArray storage(qsizetype(size), Qt::Uninitialized);
    auto *attrs = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
    if (!InitializeProcThreadAttributeList(attrs, 1, 0, &size))
        return {};
    const auto release = qScopeGuard([&] { DeleteProcThreadAttributeList(attrs); });
    if (!UpdateProcThreadAttribute(attrs, 0, PROC_THREAD_ATTRIBUTE_JOB_LIST, &job, sizeof(job),
                                   nullptr, nullptr))
        return {};
    STARTUPINFOEXW startup{};
    process.setCreateProcessArgumentsModifier([&](QProcess::CreateProcessArguments *args) {
        startup.StartupInfo = *args->startupInfo;
        startup.StartupInfo.cb = sizeof(startup);
        startup.StartupInfo.dwFlags |= STARTF_USESHOWWINDOW;
        startup.StartupInfo.wShowWindow = SW_HIDE;
        startup.lpAttributeList = attrs;
        args->startupInfo = &startup.StartupInfo;
        args->flags |= CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT;
    });
#endif
    QElapsedTimer elapsed;
    elapsed.start();
    auto parameters = arguments;
    if (microsoft)
        parameters << u"--managed"_s;
    process.start(program, parameters, microsoft ? QIODevice::ReadWrite : QIODevice::ReadOnly);
    if (!process.waitForStarted(5000))
        return {};
    ToolResult result;
    bool waitingForOffice = microsoft;
    bool stop = false;
    for (;;) {
        const bool done = process.waitForFinished(60) || process.state() == QProcess::NotRunning;
        const auto data = process.readAllStandardOutput();
        if (sink && !data.isEmpty())
            sink(data);
        else
            result.output += data;
        stop = stop || (canceled && canceled());
        const bool timedOut = elapsed.elapsed() >= timeoutMs;
        if (waitingForOffice && !done && !timedOut) {
            // Windows starts a local COM server outside the worker's job. On
            // an early cancel let the worker claim and close that instance
            // before exiting. It cannot open the document without our signal.
            if (stop && elapsed.elapsed() < 10000) {
                process.closeWriteChannel();
                continue;
            }
            if (!stop && (result.output.startsWith("PID=") || data.startsWith("PID="))) {
                waitingForOffice = false;
                process.write("1", 1);
                process.closeWriteChannel();
            }
        }
        if (stop || timedOut || result.output.size() > 1024 * 1024) {
            if (!done) {
#ifdef Q_OS_WIN
                TerminateJobObject(job, 1);
#else
                process.kill();
#endif
                process.waitForFinished(3000);
            }
            result.status = stop       ? ToolStatus::Canceled
                            : timedOut ? ToolStatus::TimedOut
                                       : ToolStatus::Failed;
            return result;
        }
        if (done)
            break;
    }
    result.exitCode = process.exitCode();
    if (process.exitStatus() == QProcess::NormalExit && result.exitCode == 0)
        result.status = ToolStatus::Ok;
    return result;
}

ImportIssue probeFailure(ToolStatus status)
{
    switch (status) {
    case ToolStatus::Ok:
        return ImportIssue::None;
    case ToolStatus::Missing:
        return ImportIssue::MissingTool;
    case ToolStatus::TimedOut:
        return ImportIssue::TimedOut;
    case ToolStatus::Canceled:
        return ImportIssue::Canceled;
    case ToolStatus::Failed:
        return ImportIssue::ToolFailed;
    }
    return ImportIssue::ToolFailed;
}

ConversionError toolFailure(ToolStatus status)
{
    switch (status) {
    case ToolStatus::Ok:
    case ToolStatus::Canceled:
        return ConversionError::None;
    case ToolStatus::Missing:
        return ConversionError::MissingTool;
    case ToolStatus::TimedOut:
        return ConversionError::TimedOut;
    case ToolStatus::Failed:
        return ConversionError::ToolFailed;
    }
    return ConversionError::ToolFailed;
}

} // namespace engineer
