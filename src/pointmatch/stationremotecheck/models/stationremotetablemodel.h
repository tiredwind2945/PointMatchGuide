#pragma once
#include <QAbstractTableModel>
#include <QSortFilterProxyModel>
#include <QSet>
#include "store/pointdata/pointdatarecords.h"
#include "pointmatch/common/core/ptmtypes.h"

class StationRemoteTableModel final : public QAbstractTableModel
{
    Q_OBJECT
public:
    explicit StationRemoteTableModel(QObject *parent = nullptr);
    int rowCount(const QModelIndex &parent = {}) const override;
    int columnCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &, int role = Qt::DisplayRole) const override;
    QVariant headerData(int, Qt::Orientation, int = Qt::DisplayRole) const override;
    QHash<int,QByteArray> roleNames() const override;
    void load(QVector<PointMappingRecord> rows);
    void selectRow(int row, bool selected);
    bool selected(int row) const;
    const PointMappingRecord &row(int index) const;
    void apply(const PtmResult &result);
    void clearSessionResults();
    void beginSession(const QVector<int> &mappingIds);
    void setCurrentMapping(int mappingId);
    void endSession();
private:
    QVector<PointMappingRecord> m_rows;
    QSet<int> m_selected;
    QHash<int,int> m_byMapping;
    QSet<int> m_sessionIds;
    int m_currentMapping = 0;
    bool m_hasSession = false;
    bool m_sessionEnded = false;
    QHash<int,PtmResult> m_results;
};
class StationRemoteFilter final : public QSortFilterProxyModel
{
    Q_OBJECT
public:
    explicit StationRemoteFilter(QObject *parent = nullptr);
    void filter(int type, const QString &scope, const QString &search, bool failedOnly);
    void setColumnFilter(int column, const QString &text);
    QString columnFilter(int column) const;
    void clearColumnFilters();
protected:
    bool filterAcceptsRow(int, const QModelIndex &) const override;
private:
    int m_type = 1;
    QString m_scope, m_search;
    bool m_failed = false;
    QHash<int, QString> m_columnFilters;
};
