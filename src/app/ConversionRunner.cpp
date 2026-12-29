// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#include "ConversionRunner.h"

#include "ImageSchedule.h"
#include "OutputManager.h"

#include <QElapsedTimer>
#include <QThread>
#include <QtConcurrentRun>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

#include <bit>
#include <condition_variable>
#include <mutex>

namespace engineer {
namespace {
int availableCpus()
{
    int cpus = QThread::idealThreadCount();
#ifdef Q_OS_WIN
    DWORD_PTR processMask = 0, systemMask = 0;
    if (GetProcessAffinityMask(GetCurrentProcess(), &processMask, &systemMask) && processMask)
        cpus = qMin(cpus, std::popcount(processMask));
#endif
    return cpus;
}

qint64 memoryBudget()
{
#ifdef Q_OS_WIN
    MEMORYSTATUSEX memory{};
    memory.dwLength = sizeof(memory);
    if (GlobalMemoryStatusEx(&memory))
        return imageSchedule::budget(qint64(qMin(memory.ullAvailPhys, memory.ullAvailPageFile)));
#endif
    return 256 * imageSchedule::MiB;
}
} // namespace

ConversionRunner::ConversionRunner(QObject *parent)
    : QObject(parent)
{
    m_pool.setMaxThreadCount(1);
}

ConversionRunner::~ConversionRunner()
{
    cancel();
    m_pool.waitForDone();
}

bool ConversionRunner::busy() const
{
    return m_watcher != nullptr;
}

bool ConversionRunner::stopping() const
{
    return busy() && m_stop;
}

void ConversionRunner::cancel()
{
    // Keep receiving the result of any file that was already published.
    m_stop = true;
}

void ConversionRunner::runImages(const ConversionBatch &batch, int workers, OutputManager &output,
                                 const std::atomic_bool &stop, QPromise<ConversionResult> &promise)
{
    // Admission and progress are serialized. Decoding, encoding and verification are independent.
    std::mutex mutex;
    std::condition_variable available;
    qsizetype next = 0;
    int progress = 0;
    qint64 active = 0;
    qint64 limit = memoryBudget();
    QElapsedTimer sampled;
    sampled.start();
    const auto worker = [&] {
        for (;;) {
            std::unique_lock lock(mutex);
            qint64 bytes = 0;
            available.wait(lock, [&] {
                if (stop || next == batch.jobs.size())
                    return true;
                if (sampled.elapsed() >= 250) {
                    limit = memoryBudget();
                    sampled.restart();
                }
                bytes = imageSchedule::cost(batch.jobs.at(next).source, batch.target);
                return imageSchedule::fits(active, bytes, limit);
            });
            if (stop || next == batch.jobs.size())
                return;
            const auto &job = batch.jobs.at(next++);
            active += bytes;
            ConversionResult result;
            result.id = job.id;
            result.state = ConversionState::Running;
            promise.addResult(result);
            int reported = 0;
            try {
                const auto reserved = output.reserveImage(job.source, stop);
                lock.unlock();
                result = output.convertImpl(
                    job, stop,
                    [&](int percent) {
                        std::lock_guard guard(mutex);
                        const int value = qBound(reported, percent, 99);
                        progress += value - reported;
                        reported = value;
                        promise.setProgressValue(progress);
                    },
                    reserved);
            } catch (const std::bad_alloc &) {
                result.state = ConversionState::Failed;
                result.error = ConversionError::LimitExceeded;
            }
            if (!lock.owns_lock())
                lock.lock();
            active -= bytes;
            promise.addResult(result);
            if (result.state != ConversionState::Canceled) {
                progress += 100 - reported;
                promise.setProgressValue(progress);
            }
            lock.unlock();
            available.notify_all();
        }
    };

    // The coordinator does useful work too. No nested waits on Qt's global thread pool.
    QThreadPool helpers;
    helpers.setMaxThreadCount(workers - 1);
    for (int i = 1; i < workers; ++i)
        helpers.start(worker);
    worker();
    helpers.waitForDone();
}

void ConversionRunner::start(ConversionBatch batch)
{
    if (busy() || batch.jobs.isEmpty())
        return;
    m_stop = false;
    auto *watcher = new QFutureWatcher<ConversionResult>(this);
    m_watcher = watcher;
    connect(watcher, &QFutureWatcherBase::progressValueChanged, this, &ConversionRunner::progress);
    connect(watcher, &QFutureWatcherBase::resultReadyAt, this,
            [this, watcher](int i) { emit updated(watcher->resultAt(i)); });
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher] {
        m_watcher = nullptr;
        watcher->deleteLater();
        emit finished();
    });
    watcher->setFuture(QtConcurrent::run(
        &m_pool, [batch = std::move(batch), stop = &m_stop](QPromise<ConversionResult> &promise) {
            OutputManager output(batch);
            const auto total = int(batch.jobs.size());
            promise.setProgressRange(0, total * 100);
            int completed = 0;
            if (isCombined(batch.target)) {
                // There is one publication point. Every participating row receives
                // the same success, error or cancellation even if Stop races a rename.
                for (const auto &job : batch.jobs) {
                    ConversionResult running;
                    running.id = job.id;
                    running.state = ConversionState::Running;
                    promise.addResult(running);
                }
                auto result = output.convert(batch.jobs.first(), *stop, [&](int percent) {
                    promise.setProgressValue(total * percent);
                });
                for (const auto &job : batch.jobs) {
                    result.id = job.id;
                    promise.addResult(result);
                }
                if (result.state != ConversionState::Canceled)
                    promise.setProgressValue(total * 100);
                return;
            }
            const int workers = imageSchedule::workers(batch, availableCpus());
            if (workers > 1) {
                runImages(batch, workers, output, *stop, promise);
                return;
            }
            for (const auto &job : batch.jobs) {
                if (*stop)
                    break;
                ConversionResult running;
                running.id = job.id;
                running.state = ConversionState::Running;
                promise.addResult(running);
                const auto result = output.convert(job, *stop, [&](int percent) {
                    promise.setProgressValue(completed * 100 + percent);
                });
                promise.addResult(result);
                if (result.state != ConversionState::Canceled)
                    promise.setProgressValue(++completed * 100);
            }
        }));
}

} // namespace engineer
