// Proteus by Eli-Lyo (https://github.com/Eli-Lyo). GPLv3 section 7(b) and (c) terms in AUTHORS.md.
#pragma once

#include "core/Conversion.h"

#include <QAbstractTableModel>
#include <QList>
#include <QSet>

namespace engineer {

class FileTableModel final : public QAbstractTableModel {
    Q_OBJECT

public:
    enum Column { Name, Format, Dimensions, InputSize, OutputSize, Status, ColumnCount };
    enum Role { SortRole = Qt::UserRole + 1, PathRole, IdRole, OutputPathRole, StateRole };

    explicit FileTableModel(QObject *parent = nullptr);
    int rowCount(const QModelIndex &parent = {}) const override;
    int columnCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation,
                        int role = Qt::DisplayRole) const override;
    Qt::ItemFlags flags(const QModelIndex &index) const override;
    bool setData(const QModelIndex &index, const QVariant &value, int role) override;

    QSet<QString> identities() const;
    Category category() const;
    bool onlyCsv() const;
    bool canJoinData() const;
    bool textOptionsFor(FileFormat target) const;
    QList<FileFormat> checkedTargets() const;
    bool needsOfficeApplication() const;
    int checkedCount() const;
    void setAllChecked(bool checked);
    void append(const QList<FileSource> &sources);
    void removeChecked();
    void clear();
    void retranslate();
    struct Plan {
        int convert = 0;
        int copy = 0;
        bool alpha = false;
        bool layers = false;
        bool multipleIcons = false;
        bool extraStreams = false;
        bool stereo = false;
        bool hasPdf = false;
        bool hasHdr = false;
        bool tableInput = false;
        bool tableOutput = false;
        bool structuredInput = false;
        int tiffPages = 0;
        int tracks = 0;
        bool extractPdf = false;
        bool mixedDocuments = false;
    };
    Plan plan(FileFormat target, bool reencode = false, bool adjustHdr = false) const;
    ConversionBatch beginBatch(FileFormat target, const QString &directory);
    void apply(const ConversionResult &result);
    void finishBatch();

signals:
    void countsChanged();

private:
    struct Row {
        quint64 id;
        FileSource source;
        bool checked = true;
        ConversionResult result;
    };

    QList<Row> m_rows;
    quint64 m_nextId = 1;
    // CSV follows the first non-CSV source because it works with both Office and Data.
    Category m_primary = Category::Unknown;
    int m_checked = 0;
    bool m_locked = false;
    static QString statusText(const Row &row);
    static QString errorText(ConversionError error);
};

} // namespace engineer
