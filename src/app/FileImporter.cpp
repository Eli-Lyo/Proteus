// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#include "FileImporter.h"

#include "engines/FileEngine.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QPromise>
#include <QtConcurrentRun>

#include <utility>

namespace engineer {

static bool studioCandidate(const Rejection &item)
{
    if (item.issue == ImportIssue::MissingStudio)
        return true;
    if (item.issue != ImportIssue::MultipleImages)
        return false;
    const auto format = formatForPath(item.path);
    return format == FileFormat::Gif || format == FileFormat::WebP || format == FileFormat::Png
           || format == FileFormat::Tiff;
}

FileImporter::FileImporter(QObject *parent)
    : QObject(parent)
{
    m_pool.setMaxThreadCount(1);
}

FileImporter::~FileImporter()
{
    if (m_watcher)
        m_watcher->cancel();
}

FileImporter::Categories FileImporter::categories(const QList<QUrl> &urls)
{
    return classify(urls, {}).groups;
}

FileImporter::Classification FileImporter::classify(const QList<QUrl> &urls,
                                                    const std::function<bool()> &canceled)
{
    Classification batch;
    auto &counts = batch.groups;
    batch.candidates.reserve(urls.size());
    int csv = 0;
    // One snapshot per drop. Tool execution always performs its own integrity checks.
    const bool animations = toolAvailable(Tool::ProVideo);
    for (const auto &url : urls) {
        if (canceled && canceled())
            return {};
        if (!isLocalInput(url)) {
            batch.candidates.append({ url.toDisplayString(QUrl::RemoveUserInfo | QUrl::RemoveQuery
                                                          | QUrl::RemoveFragment),
                                      FileFormat::Unknown, false });
            continue;
        }
        const auto path = url.toLocalFile();
        const auto format = importFormat(path, animations);
        batch.candidates.append({ path, format, true });
        csv += format == FileFormat::Csv;
        const auto category = categoryOf(format);
        if (category != Category::Unknown)
            ++counts[category];
    }
    // Exclude directories masquerading as another category without opening files again.
    if (counts.size() > 1) {
        for (const auto &item : std::as_const(batch.candidates)) {
            if (canceled && canceled())
                return {};
            const auto category = categoryOf(item.format);
            if (category == Category::Unknown || !QFileInfo(item.path).isDir())
                continue;
            csv -= item.format == FileFormat::Csv;
            if (--counts[category] == 0)
                counts.remove(category);
        }
    }
    // CSV can join either workflow. Only offer an Office branch when a document needs it.
    if (csv && counts.contains(Category::Data)) {
        counts[Category::Data] += csv;
        if (counts.value(Category::Document) == csv)
            counts.remove(Category::Document);
    }
    return batch;
}

bool FileImporter::start(QList<QUrl> urls, Choose choose)
{
    if (busy() || urls.isEmpty() || !choose)
        return false;

    auto *watcher = new QFutureWatcher<Classification>(this);
    m_watcher = watcher;
    connect(watcher, &QFutureWatcher<Classification>::finished, this,
            [this, watcher, choose = std::move(choose), previous = std::move(m_report)]() mutable {
                if (m_report.canceled) {
                    finish();
                    return;
                }
                auto batch = watcher->result();
                auto selection = choose(batch.groups);
                if (!selection || m_report.canceled) {
                    if (!m_report.canceled)
                        m_report = std::move(previous);
                    finish();
                    return;
                }
                m_report.selected = selection->allowed;
                watcher->deleteLater();
                beginInspection(std::move(batch.candidates), std::move(*selection));
            });
    m_report = {};
    m_report.total = int(urls.size());
    watcher->setFuture(
        QtConcurrent::run(&m_pool, [urls = std::move(urls)](QPromise<Classification> &promise) {
            auto batch = classify(urls, [&] { return promise.isCanceled(); });
            if (!promise.isCanceled())
                promise.addResult(std::move(batch));
        }));
    emit stateChanged();
    return true;
}

bool FileImporter::retryStudio(Choose choose)
{
    if (busy() || m_report.canceled || !m_report.studioSkipped || !choose)
        return false;

    // Keep the successes and all other rejections from the original drop. Only
    // candidates from the selected category can have a missing Studio issue.
    QList<QUrl> urls;
    auto retained = m_report;
    retained.details.removeIf([&](const Rejection &item) {
        if (!studioCandidate(item))
            return false;
        urls.append(QUrl::fromLocalFile(item.path));
        return true;
    });
    retained.inspected -= retained.studioSkipped;
    retained.skipped -= retained.studioSkipped;
    retained.studioSkipped = 0;
    return start(std::move(urls),
                 [this, choose = std::move(choose),
                  retained = std::move(retained)](const Categories &groups) mutable {
                     auto selection = choose(groups);
                     if (selection)
                         m_report = std::move(retained);
                     return selection;
                 });
}

void FileImporter::beginInspection(QList<Candidate> candidates, Selection selection)
{
    auto *watcher = new QFutureWatcher<Chunk>(this);
    m_watcher = watcher;
    watcher->setPendingResultsLimit(3);
    connect(watcher, &QFutureWatcher<Chunk>::resultReadyAt, this, [this, watcher](int index) {
        if (!m_report.canceled)
            acceptChunk(watcher->resultAt(index));
    });
    connect(watcher, &QFutureWatcher<Chunk>::finished, this, &FileImporter::finish);
    watcher->setFuture(QtConcurrent::run(&m_pool, &FileImporter::inspect, std::move(candidates),
                                         std::move(selection)));
}

void FileImporter::finish()
{
    m_watcher->deleteLater();
    m_watcher = nullptr;
    emit stateChanged();
}

bool FileImporter::isLocalInput(const QUrl &url)
{
    if (!url.isLocalFile() || !url.host().isEmpty())
        return false;
    const auto path = QDir::fromNativeSeparators(url.toLocalFile());
    return QDir::isAbsolutePath(path) && !path.startsWith(QStringLiteral("//"))
           && !path.contains(QChar::Null);
}

void FileImporter::cancel()
{
    if (busy() && !m_report.canceled) {
        m_report.canceled = true;
        m_watcher->cancel();
        emit stateChanged();
    }
}

void FileImporter::reset()
{
    if (!busy()) {
        m_report = {};
        emit stateChanged();
    }
}

bool FileImporter::busy() const
{
    return m_watcher != nullptr;
}

const ImportReport &FileImporter::report() const
{
    return m_report;
}

void FileImporter::inspect(QPromise<Chunk> &promise, const QList<Candidate> &candidates,
                           Selection selection)
{
    QElapsedTimer timer;
    timer.start();
    Chunk chunk;
    for (const auto &item : candidates) {
        if (promise.isCanceled())
            return;

        if (!item.local) {
            chunk.rejected.append({ item.path, ImportIssue::NonLocal });
        } else if (item.format == FileFormat::Unknown
                   && item.path.endsWith(u".prex", Qt::CaseInsensitive)) {
            chunk.rejected.append({ item.path, ImportIssue::ExpansionPackage });
        } else {
            auto result = inspectSource(
                item.path, selection.allowed, [&] { return promise.isCanceled(); },
                selection.knownFiles, item.format);
            if (promise.isCanceled())
                return;
            if (selection.categoryLocked && result.issue == ImportIssue::OtherCategory)
                result.issue = ImportIssue::CategoryLocked;
            auto &source = result.source;
            if (result.issue != ImportIssue::None) {
                chunk.rejected.append({ source.path, result.issue });
            } else {
                selection.knownFiles.insert(source.identity);
                chunk.sources.append(std::move(source));
            }
        }
        if (chunk.sources.size() + chunk.rejected.size() >= 64 || timer.elapsed() >= 75) {
            if (!promise.addResult(std::move(chunk)))
                return;
            chunk = {};
            timer.restart();
        }
    }

    if (!promise.isCanceled() && (!chunk.sources.isEmpty() || !chunk.rejected.isEmpty()))
        promise.addResult(std::move(chunk));
}

void FileImporter::acceptChunk(const Chunk &chunk)
{
    m_report.added += int(chunk.sources.size());
    m_report.inspected += int(chunk.sources.size() + chunk.rejected.size());
    for (const auto &item : chunk.rejected) {
        if (studioCandidate(item))
            ++m_report.studioSkipped;
        if (item.issue == ImportIssue::Duplicate)
            ++m_report.duplicates;
        else
            ++m_report.skipped;
        m_report.details.append(item);
    }
    if (!chunk.sources.isEmpty())
        emit sourcesReady(chunk.sources);
    emit stateChanged();
}

} // namespace engineer
