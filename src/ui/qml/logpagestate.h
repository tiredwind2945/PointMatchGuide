#pragma once
#include "logging/logrecord.h"
#include <QAbstractListModel>
#include <QSortFilterProxyModel>
#include <QPointer>
#include <QQueue>
#include <powercomm/logging/LogManager.h>

class LogExportState;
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
class LogPageState final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QAbstractItemModel* table READ table CONSTANT)
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY changed)
    Q_PROPERTY(bool storageHealthy READ storageHealthy NOTIFY changed)
    Q_PROPERTY(QString storageError READ storageError NOTIFY changed)
    Q_PROPERTY(int count READ count NOTIFY changed)
    Q_PROPERTY(int visibleCount READ visibleCount NOTIFY changed)
    Q_PROPERTY(int dropped READ dropped NOTIFY changed)
    Q_PROPERTY(int kind READ kind WRITE setKind NOTIFY changed)
    Q_PROPERTY(QVariantList counts READ counts NOTIFY changed)
    Q_PROPERTY(int anomalyCount READ anomalyCount NOTIFY changed)
    Q_PROPERTY(bool paused READ paused WRITE setPaused NOTIFY changed)
    Q_PROPERTY(qint64 pendingCount READ pendingCount NOTIFY changed)
    Q_PROPERTY(QVariantMap selected READ selected NOTIFY selectionChanged)
public:
    explicit LogPageState(QObject *parent = nullptr);
    void attach(PowerComm::Logging::LogManager *logger);
    bool available() const { return m_logger && m_logger->isInstalled(); }
    bool active() const { return m_active; }
    void setActive(bool active);
    bool storageHealthy() const { return !m_logger || m_logger->storageHealthy(); }
    QString storageError() const { return m_logger ? m_logger->storageError() : QString(); }
    QAbstractItemModel *table() { return &m_filter; }
    int count() const { return m_model.count(m_kind); }
    int visibleCount() const { return m_filter.rowCount(); }
    int dropped() const { return m_model.dropped(m_kind); }
    int kind() const { return m_kind; }
    void setKind(int kind);
    QVariantList counts() const;
    int anomalyCount() const { return m_model.anomalies(m_kind); }
    bool paused() const { return m_paused; }
    void setPaused(bool paused);
    qint64 pendingCount() const { return m_pending; }
    QVariantMap selected() const { return m_selected; }
    Q_INVOKABLE void filter(int level, const QString &category, const QString &search,
                            const QString &protocol = {}, const QString &channel = {},
                            const QString &direction = {}, bool anomaliesOnly = false);
    Q_INVOKABLE void selectRow(int row);
    Q_INVOKABLE void clear();
    Q_INVOKABLE void copyVisible() const;
    Q_INVOKABLE void copySelected() const;
    Q_INVOKABLE void prepareCsv(LogExportState *state, const QString &criteria) const;
    QString visibleText() const;
    QVector<LogRecord> visibleRecords() const;
signals:
    void changed();
    void selectionChanged();
private:
    QPointer<PowerComm::Logging::LogManager> m_logger;
    quint64 m_clearedSequence = 0;
    void bufferEntry(const PowerComm::Logging::LogManager::LogEntry &entry);
    void rebuildModel();
    void clearBuffer();
    LogListModel m_model;
    QQueue<PowerComm::Logging::LogManager::LogEntry> m_entries[3];
    qint64 m_bytes[3] = {};
    int m_dropped[3] = {};
    LogViewFilter m_filter;
    QVariantMap m_selected;
    int m_kind = 0;
    qint64 m_pending = 0;
    bool m_paused = false;
    bool m_active = true;
};
