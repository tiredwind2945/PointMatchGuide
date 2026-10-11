#pragma once
#include <QAbstractListModel>
#include <QSortFilterProxyModel>
#include <QDateTime>
#include <deque>

class MasterStationLogModel final : public QAbstractListModel
{
public:
    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    void append(const QString &kind, const QString &text);
    void clear();
    int dropped() const { return m_dropped; }
private:
    struct Entry { QString time, kind, text; };
    std::deque<Entry> m_entries;
    int m_dropped = 0;
};
class MasterStationLogFilter final : public QSortFilterProxyModel
{
public:
    void filter(const QString &kind, const QString &search);
protected:
    bool filterAcceptsRow(int row, const QModelIndex &parent) const override;
private:
    QString m_kind, m_search;
};
