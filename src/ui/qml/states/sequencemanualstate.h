#pragma once
#include "pointmatch/sequenceforwarding/store/sequencemanualrepository.h"
#include "pointmatch/sequenceforwarding/core/sequenceforwardingengine.h"
#include "pointmatch/sequenceforwarding/core/sequenceforwardingmapping.h"
#include "pointmatch/common/models/pointmatchtablemodel.h"
#include <QFutureWatcher>
#include <QLockFile>
#include <QPair>
#include <QTimer>
#include <memory>
class ImportPageState;
class QmlPointMatchTransport;
class SequenceManualState final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QAbstractItemModel* table READ table CONSTANT)
    Q_PROPERTY(bool ready READ ready NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool active READ active NOTIFY changed)
    Q_PROPERTY(bool executing READ executing NOTIFY changed)
    Q_PROPERTY(bool sending READ sending NOTIFY changed)
    Q_PROPERTY(bool canStart READ canStart NOTIFY changed)
    Q_PROPERTY(QString startHint READ startHint NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(QString counts READ counts NOTIFY changed)
    Q_PROPERTY(int pointCount READ pointCount NOTIFY changed)
    Q_PROPERTY(int succeededCount READ succeededCount NOTIFY changed)
    Q_PROPERTY(int failedCount READ failedCount NOTIFY changed)
    Q_PROPERTY(int exceptionCount READ exceptionCount NOTIFY changed)
    Q_PROPERTY(bool failuresOnly READ failuresOnly NOTIFY changed)
    Q_PROPERTY(QString confirmation READ confirmation NOTIFY changed)
    Q_PROPERTY(double offset READ offset NOTIFY changed)
public:
    explicit SequenceManualState(ImportPageState* imports, PointMatchTransport* transport = nullptr);
    ~SequenceManualState() override;
    QAbstractItemModel* table() { return &m_filter; }
    bool ready() const { return m_ready; }
    bool busy() const { return m_loading || m_writing || active() || sending() || m_engine.hasUnsettledUpdate(); }
    bool executing() const { return m_writing || active() || m_engine.isRunning() || m_engine.hasUnsettledUpdate(); }
    bool active() const { return m_runId > 0; }
    bool sending() const { return m_writing || m_engine.isRunning(); }
    bool canStart() const;
    QString startHint() const;
    bool hasData() const;
    QString message() const { return m_message; }
    QString counts() const;
    int pointCount() const;
    int succeededCount() const;
    int failedCount() const;
    int exceptionCount() const;
    bool failuresOnly() const { return m_failuresOnly; }
    QString confirmation() const { return m_confirmation; }
    double offset() const { return m_config.ycValueOffset; }
    Q_INVOKABLE void reload();
    Q_INVOKABLE void start();
    Q_INVOKABLE void send(int row, int column);
    Q_INVOKABLE void selectChild(int row, int choice);
    Q_INVOKABLE void setOffset(double value);
    Q_INVOKABLE void finish(bool confirmed = false);
    Q_INVOKABLE void cancelConfirmation();
    Q_INVOKABLE void stopServices();
    Q_INVOKABLE void clearDisplay();
    Q_INVOKABLE void filter(int type, const QString& search, bool failuresOnly);
signals:
    void changed();
    void resultsSaved();

private:
    bool supported() const;
    SequenceForwardingConfig executionConfig() const;
    void populate();
    void updateRow(int id);
    void write(SequenceManualWrite request);
    void completeWrite();
    void dispatch();
    void interrupt(const QString& state);
    void closeRun(const QString& state);
    void checkBatchConnections();
    bool expectedIedDisconnection(const QString& ied, const QString& leg = {}) const;
    QPair<int, int> updateCounts() const;
    PointMappingRecord effective(int id) const;
    SequenceForwardingItem item(int id) const;
    ImportPageState* m_imports;
    PointMatchTransport* m_transport;
    QmlPointMatchTransport* m_protocol;
    SequenceForwardingEngine m_engine;
    PointMatchTableModel m_model;
    PointMatchTableFilter m_filter;
    SequenceManualSnapshot m_snapshot;
    SequenceForwardingMapping::ScdIndex m_scdIndex;
    QHash<int, RcdPointRecord> m_points;
    QHash<int, PointMappingRecord> m_mappings;
    QHash<int, QVector<QString>> m_rowsByRcd;
    QHash<int, int> m_queue, m_attemptNumbers;
    QHash<int, QVariant> m_values;
    QHash<int, SequenceForwardingAcceptanceProgress> m_batchAcceptance;
    QVector<SequenceForwardingResultRecord> m_results;
    QVector<SequenceForwardingAttemptRecord> m_attempts, m_currentAttempts;
    SequenceForwardingResultRecord m_currentResult;
    SequenceForwardingItem m_currentItem;
    SequenceForwardingConfig m_config;
    QFutureWatcher<SequenceManualSnapshot> m_reader;
    QFutureWatcher<SequenceManualCompletion> m_writer;
    SequenceManualWrite m_request;
    std::unique_ptr<QLockFile> m_lock;
    QTimer m_readinessTimer;
    QSet<int> m_blocked;
    QVector<SequenceForwardingItem> m_connectionItems;
    QHash<QString, QPair<QString, int>> m_observedIeds;
    QHash<QString, QPair<QString, QString>> m_observedSessions;
    bool m_observedReceiver = false;
    int m_runId = 0;
    int m_pointType = PointType::YX;
    quint64 m_generation = 0, m_readGeneration = 0;
    bool m_ready = false, m_loading = false, m_writing = false, m_stopServices = false;
    bool m_failuresOnly = false;
    bool m_displayCleared = false;
    QString m_message, m_confirmation, m_endState, m_filterSearch, m_interruptReason;
};
