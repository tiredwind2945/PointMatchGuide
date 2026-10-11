#pragma once
#include "logging/logrecord.h"
#include <QAbstractListModel>
#include <QSortFilterProxyModel>

class LogListModel final : public QAbstractListModel
{
public:
    enum Role { Time = Qt::UserRole + 1, Level, Category, Message, RecordId, Kind, Protocol,
                Channel, Direction, ByteCount, Event, Summary };
    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    void append(const QDateTime &time, int level, const QString &category, const QString &message);
    void append(LogRecord row);
    void replace(const LogListModel &other);
    void replaceRecords(QVector<LogRecord> rows, const int dropped[3]);
    void clear();
    int count(int kind) const;
    int anomalies(int kind) const;
    int dropped(int kind = -1) const;
    const LogRecord &record(int row) const { return m_rows.at(row); }
private:
    QVector<LogRecord> m_rows;
    int m_dropped[3] = {};
    qint64 m_bytes[3] = {};
    quint64 m_nextId = 0;
};
class LogViewFilter final : public QSortFilterProxyModel
{
public:
    void setCriteria(int level, const QString &category, const QString &search,
                     const QString &protocol = {}, const QString &channel = {},
                     const QString &direction = {}, bool anomaliesOnly = false);
    void setKind(int kind);
protected:
    bool filterAcceptsRow(int row, const QModelIndex &parent) const override;
private:
    int m_level = -1, m_kind = 0;
    QString m_category, m_search, m_protocol, m_channel, m_direction;
    bool m_anomaliesOnly = false;
};
