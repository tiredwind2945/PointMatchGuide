#pragma once
#include <QAbstractListModel>
#include <QSortFilterProxyModel>
#include <QDateTime>
#include <QPointer>
#include <deque>
#include <powercomm/logging/LogManager.h>

// Pure presentation data: file writing and cross-thread batching remain in LogManager.
class LogListModel final : public QAbstractListModel
{
public:
    enum Role { Time = Qt::UserRole + 1, Level, Category, Message };
    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    void append(const QDateTime &time, int level, const QString &category, const QString &message);
    void clear();
    int dropped() const { return m_dropped; }
private:
    std::deque<PowerComm::Logging::LogManager::LogEntry> m_rows;
    int m_dropped = 0;
};
class LogViewFilter final : public QSortFilterProxyModel
{
public:
    void setCriteria(int level, const QString &category, const QString &search);
protected:
    bool filterAcceptsRow(int row, const QModelIndex &parent) const override;
private:
    int m_level = -1;
    QString m_category, m_search;
};
class LogPageState final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QAbstractItemModel* table READ table CONSTANT)
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(int count READ count NOTIFY changed)
    Q_PROPERTY(int visibleCount READ visibleCount NOTIFY changed)
    Q_PROPERTY(int dropped READ dropped NOTIFY changed)
public:
    explicit LogPageState(QObject *parent = nullptr);
    void attach(PowerComm::Logging::LogManager *logger);
    bool available() const { return m_logger && m_logger->isInstalled(); }
    QAbstractItemModel *table() { return &m_filter; }
    int count() const { return m_model.rowCount(); }
    int visibleCount() const { return m_filter.rowCount(); }
    int dropped() const { return m_model.dropped(); }
    Q_INVOKABLE void filter(int level, const QString &category, const QString &search);
    Q_INVOKABLE void clear();
    Q_INVOKABLE void copyVisible() const;
    QString visibleText() const;
signals:
    void changed();
private:
    QPointer<PowerComm::Logging::LogManager> m_logger;
    QDateTime m_clearedAt;
    LogListModel m_model;
    LogViewFilter m_filter;
};
