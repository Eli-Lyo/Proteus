// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#pragma once

#include "core/FileSource.h"

#include <QFutureWatcher>
#include <QList>
#include <QMap>
#include <QObject>
#include <QSet>
#include <QThreadPool>
#include <QUrl>

#include <functional>
#include <optional>

namespace engineer {

struct ImportReport {
    int total = 0;
    int inspected = 0;
    int added = 0;
    int duplicates = 0;
    int skipped = 0;
    bool canceled = false;
    QList<Rejection> details;
    int studioSkipped = 0;
    Category selected = Category::Unknown;
};

class FileImporter final : public QObject {
    Q_OBJECT

public:
    explicit FileImporter(QObject *parent = nullptr);
    ~FileImporter() override;

    struct Selection {
        QSet<QString> knownFiles;
        Category allowed;
        bool categoryLocked;
    };
    using Categories = QMap<Category, int>;
    // Called on the GUI thread after classification. No selection keeps the previous queue.
    using Choose = std::function<std::optional<Selection>(const Categories &)>;
    bool start(QList<QUrl> urls, Choose choose);
    bool retryStudio(Choose choose);
    static QMap<Category, int> categories(const QList<QUrl> &urls);
    static bool isLocalInput(const QUrl &url);
    void cancel();
    void reset();
    bool busy() const;
    const ImportReport &report() const;

signals:
    void sourcesReady(const QList<FileSource> &sources);
    void stateChanged();

private:
    struct Candidate {
        QString path;
        FileFormat format;
        bool local;
    };

    struct Classification {
        Categories groups;
        QList<Candidate> candidates;
    };

    struct Chunk {
        QList<FileSource> sources;
        QList<Rejection> rejected;
    };

    static Classification classify(const QList<QUrl> &urls, const std::function<bool()> &canceled);
    static void inspect(QPromise<Chunk> &promise, const QList<Candidate> &candidates,
                        Selection selection);
    void beginInspection(QList<Candidate> candidates, Selection selection);
    void acceptChunk(const Chunk &chunk);
    void finish();

    QThreadPool m_pool;
    QFutureWatcherBase *m_watcher = nullptr;
    ImportReport m_report;
};

} // namespace engineer
