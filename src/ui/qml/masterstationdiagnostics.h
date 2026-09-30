#pragma once
#include <QAbstractListModel>
#include <QSortFilterProxyModel>
#include <QDateTime>
#include <deque>

class ImportPageState;
class NetworkPageState;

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
class MasterStationDiagnostics final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QAbstractItemModel* table READ table CONSTANT)
    Q_PROPERTY(int count READ count NOTIFY changed)
    Q_PROPERTY(int dropped READ dropped NOTIFY changed)
public:
    explicit MasterStationDiagnostics(ImportPageState *imports, QObject *parent);
    QAbstractItemModel *table() { return &m_filter; }
    int count() const { return m_model.rowCount(); }
    int dropped() const { return m_model.dropped(); }
    Q_INVOKABLE void filter(const QString &kind, const QString &search);
    Q_INVOKABLE void clear();
signals:
    void changed();
private:
    bool supported() const;
    void synchronize();
    ImportPageState *m_imports;
    NetworkPageState *m_network;
    MasterStationLogModel m_model;
    MasterStationLogFilter m_filter;
    QString m_session;
};
