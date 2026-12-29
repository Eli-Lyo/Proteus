// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#pragma once

#include "core/Conversion.h"

#include <QFutureWatcher>
#include <QThreadPool>

#include <atomic>

namespace engineer {

class OutputManager;

class ConversionRunner final : public QObject {
    Q_OBJECT

public:
    explicit ConversionRunner(QObject *parent = nullptr);
    ~ConversionRunner() override;
    bool busy() const;
    bool stopping() const;
    void start(ConversionBatch batch);
    void cancel();

signals:
    void updated(const engineer::ConversionResult &result);
    void progress(int value);
    void finished();

private:
    static void runImages(const ConversionBatch &batch, int workers, OutputManager &output,
                          const std::atomic_bool &stop, QPromise<ConversionResult> &promise);
    QThreadPool m_pool;
    QFutureWatcher<ConversionResult> *m_watcher = nullptr;
    std::atomic_bool m_stop = false;
};

} // namespace engineer
