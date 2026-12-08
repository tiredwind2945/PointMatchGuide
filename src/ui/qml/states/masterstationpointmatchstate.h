#pragma once
#include "pointmatch/masterstationpointmatch/store/masterstationrepository.h"
#include "pointmatch/masterstationpointmatch/core/masterstationpointmatchengine.h"
#include "pointmatch/common/models/pointmatchtablemodel.h"
#include <QFutureWatcher>
#include <QLockFile>
#include <QSet>
#include <memory>
class ImportPageState;
class QmlPointMatchTransport;
class MasterStationPointMatchState final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QAbstractItemModel* table READ table CONSTANT)
    Q_PROPERTY(bool ready READ ready NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool executing READ executing NOTIFY changed)
    Q_PROPERTY(bool running READ running NOTIFY changed)
    Q_PROPERTY(bool paused READ paused NOTIFY changed)
    Q_PROPERTY(bool stopping READ stopping NOTIFY changed)
    Q_PROPERTY(bool canStart READ canStart NOTIFY changed)
    Q_PROPERTY(bool canResume READ canResume NOTIFY changed)
    Q_PROPERTY(QString startHint READ startHint NOTIFY changed)
    Q_PROPERTY(bool canStop READ canStop NOTIFY changed)
    Q_PROPERTY(bool persistenceFailed READ persistenceFailed NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(QString counts READ counts NOTIFY changed)
    Q_PROPERTY(int exceptionCount READ exceptionCount NOTIFY changed)
    Q_PROPERTY(bool failuresOnly READ failuresOnly NOTIFY changed)
    Q_PROPERTY(QVariantList bayOptions READ bayOptions NOTIFY bayOptionsChanged)
    Q_PROPERTY(int selectedBay READ selectedBay NOTIFY changed)
    Q_PROPERTY(QVariantList resumableRuns READ resumableRuns NOTIFY changed)
    Q_PROPERTY(QString taskSummary READ taskSummary NOTIFY changed)
    Q_PROPERTY(int taskType READ taskType NOTIFY changed)
    Q_PROPERTY(int firstIoa READ firstIoa NOTIFY changed)
    Q_PROPERTY(int lastIoa READ lastIoa NOTIFY changed)
public:
    explicit MasterStationPointMatchState(ImportPageState* imports, PointMatchTransport* transport = nullptr);
    ~MasterStationPointMatchState() override;
    QAbstractItemModel* table() { return &m_filter; }
    bool ready() const { return m_ready; }
    bool busy() const { return m_loading || m_writing || m_bindingWriting || m_runId > 0 || running() || m_engine.hasUnsettledUpdate(); }
    bool executing() const { return m_writing || m_resumeRequested > 0 || m_runId > 0 || running() || m_engine.hasUnsettledUpdate(); }
    bool running() const { return m_engine.isRunning(); }
    bool paused() const { return m_engine.isPaused(); }
    bool stopping() const { return m_stopping || m_engine.isStopping(); }
    bool canStart() const;
    bool canResume() const { return startBlockReason(true).isEmpty(); }
    QString startHint() const;
    bool canStop() const { return (m_runId > 0 && m_persistenceFailed && !m_writing)
        || (!stopping() && (running() || (m_runId > 0 && !m_writing))); }
    bool persistenceFailed() const { return m_persistenceFailed; }
    QString message() const { return m_message; }
    QString counts() const;
    int exceptionCount() const;
    bool failuresOnly() const { return m_failuresOnly; }
    QVariantList bayOptions() const { return m_filter.bayOptions(); }
    int selectedBay() const { return m_filter.bay(); }
    Q_INVOKABLE void setBayFilter(int bayId);
    Q_INVOKABLE void reload();
    Q_INVOKABLE void start();
    Q_INVOKABLE void pause();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void clear();
    Q_INVOKABLE void stopServices();
    Q_INVOKABLE void filter(int type, const QString& search, bool failuresOnly);
    Q_INVOKABLE int visibleRowForPoint(int masterPointId) const;
    Q_INVOKABLE void selectChild(int row, int choice);
    Q_INVOKABLE void configureTask(int type, int firstIoa, int lastIoa);
    Q_INVOKABLE void resumeTask(int runId);
    Q_INVOKABLE void retryPoint(int row);
    Q_INVOKABLE bool canRetryPoint(int row) const;
    Q_INVOKABLE int masterPointIdAtRow(int row) const;
    Q_INVOKABLE bool canRetryMasterPoint(int masterPointId) const;
    Q_INVOKABLE void retryMasterPoint(int masterPointId);
    Q_INVOKABLE bool canResumeTask(int runId) const;
    QVariantList resumableRuns() const;
    QString taskSummary() const;
    int taskType() const { return m_taskType; }
    int firstIoa() const { return m_firstIoa; }
    int lastIoa() const { return m_lastIoa; }
signals:
    void bayOptionsChanged();
    void changed();
    void pointReceived(int masterPointId);
    void resultsSaved();

private:
    QString startBlockReason(bool forResume = false) const;
    void populate();
    void refreshReadiness();
    bool apply(const MasterStationPointMatchResult& result);
    void countResult(const MasterStationPointMatchResult& result);
    void flush();
    bool supported() const;
    QVector<MasterStationTaskPoint> selectedTaskPoints() const;
    void beginTaskWrite(bool resume);
    void activateTask(const MasterStationPointMatchRunRecord& run);
    void recordTaskEvent(const QString& action, const QString& reason = {});
    QString taskFinishState() const;
    QString taskOperator() const;
    void updateTaskRun(const MasterStationPointMatchRunRecord& run);
    void updateTaskStatus(const MasterStationPointMatchRunStatus& status);
    void retrySavedPoint(int masterPointId, quint64 sequence);
    bool canStartWithDisabledCommunication(bool forResume) const;
    ImportPageState* m_imports;
    PointMatchTransport* m_transport;
    QmlPointMatchTransport* m_protocol;
    MasterStationPointMatchEngine m_engine;
    PointMatchTableModel m_model;
    PointMatchTableFilter m_filter;
    QVector<PointMatchTableRow> m_rowsBeforeStart;
    MasterStationSnapshot m_snapshot;
    QHash<QString, QStringList> m_rowsByAddress;
    QHash<int, int> m_sourceRowByMasterId;
    MasterStationWrite m_request;
    QFutureWatcher<MasterStationSnapshot> m_reader;
    QFutureWatcher<MasterStationWriteResult> m_writer;
    QFutureWatcher<QString> m_bindingWriter;
    QVector<MasterStationPointMatchResult> m_pending;
    QVector<MasterStationTaskEvent> m_pendingEvents;
    MasterStationPointMatchRunRecord m_task;
    MasterStationPointMatchRunRecord m_taskBeforeStart;
    QHash<int, MasterStationPointMatchResult> m_latestTaskResults;
    QHash<int, MasterStationPointMatchResult> m_savedTaskResults;
    QSet<int> m_taskPointIds;
    std::unique_ptr<QLockFile> m_lock;
    QSet<int> m_receivedPointIds;
    QSet<int> m_receivedPointIdsBeforeStart;
    int m_runId = 0, m_received = 0;
    int m_receivedBeforeStart = 0;
    int m_taskType = 0, m_firstIoa = 0, m_lastIoa = 0, m_resumeRequested = 0;
    int m_filterType = PointType::YX;
    int m_projectedCommonAddress = 0;
    quint64 m_generation = 0, m_readGeneration = 0;
    bool m_ready = false, m_loading = false, m_writing = false, m_bindingWriting = false,
         m_starting = false, m_stopServices = false,
         m_stopping = false, m_persistenceFailed = false, m_failuresOnly = false,
         m_104Interrupted = false;
    QString m_message, m_finishState;
};
