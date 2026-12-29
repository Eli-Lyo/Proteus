// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#pragma once

#include "platform/ToolProcess.h"

#include <optional>

namespace engineer {

enum class ExtensionKind { Office, Studio };
enum class InstallResult { Installed, AlreadyInstalled, InvalidPackage, WriteError, Canceled };
enum class ExtensionState { NotInstalled, Enabled, Disabled, Legacy, Invalid };
enum class MaintenanceResult { Success, Unsafe, Failed };

QString extensionName(ExtensionKind kind);
QString extensionVersion(ExtensionKind kind);
// Lightweight queries for the UI. Installation and maintenance verify the payload separately.
std::optional<ExtensionKind> packageKind(const QString &path);
ExtensionState extensionState(ExtensionKind kind, const QString &extensionsDir,
                              QString *version = nullptr);
MaintenanceResult setExtensionEnabled(ExtensionKind kind, const QString &extensionsDir,
                                      bool enabled);
MaintenanceResult uninstallExtension(ExtensionKind kind, const QString &extensionsDir);
bool validInstallation(ExtensionKind kind, const QString &folder, bool verifyContents = false,
                       QString *installedVersion = nullptr);
bool validStudioWorker(const QString &folder, const QString &worker);
InstallResult installExtension(ExtensionKind kind, const QString &zipFile,
                               const QString &extensionsDir, const CancelCheck &canceled = {},
                               const ProgressCallback &progress = {});

} // namespace engineer
