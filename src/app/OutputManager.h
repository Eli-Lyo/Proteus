// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#pragma once

#include "core/Conversion.h"
#include "engines/image/ImageEncoder.h"

#include <QDir>
#include <QHash>
#include <QMutex>

#include <atomic>

namespace engineer {

// A batch shares its name reservations. Only independent image tasks run concurrently.
class OutputManager {
public:
    using Encoder = decltype(&encodeImage);
    explicit OutputManager(const ConversionBatch &batch, Encoder encoder = encodeImage);
    ConversionResult convert(const ConversionJob &job, const std::atomic_bool &stop,
                             const ProgressCallback &progress = {});

private:
    friend class ConversionRunner;
    // Only the scheduler can supply pre-reserved names, in input order.
    QString reserveImage(const FileSource &source, const std::atomic_bool &stop);
    ConversionResult convertImpl(const ConversionJob &job, const std::atomic_bool &stop,
                                 const ProgressCallback &progress, const QString &reserved);
    ConversionError write(const FileSource &source, const std::atomic_bool &stop,
                          ConversionResult &result, const ProgressCallback &progress,
                          const QString &reserved);
    QString nextPath(const QString &stem, const QString &suffix, const std::atomic_bool &stop);
    ConversionError publish(const QString &stage, QString path, const QString &stem,
                            const QString &suffix, qint64 bytes, bool copying,
                            const std::atomic_bool &stop, ConversionResult &result);

    ConversionError writeSpecial(const QList<ConversionJob> &jobs, const std::atomic_bool &stop,
                                 ConversionResult &result, const ProgressCallback &progress);
    ConversionOptions m_options;
    QList<ConversionJob> m_combined;
    std::optional<ConversionResult> m_sharedResult;
    const QString m_directory;
    FileFormat m_target;
    QMutex m_names;
    QSet<QString> m_reserved;
    QHash<QString, int> m_counters;
    Encoder m_encode;
    bool m_validDirectory;
};

} // namespace engineer
