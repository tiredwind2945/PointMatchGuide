#pragma once
#include "pointmatch/stationremotecheck/models/stationremotetablemodel.h"
#include "pointmatch/stationremotecheck/store/stationremotecheckrepository.h"
#include "pointmatch/stationremotecheck/core/stationremotecheckengine.h"
#include <QFutureWatcher>
#include <QPointer>
#include <QLockFile>
#include "pointmatch/stationremotecheck/core/stationsequence.h"
#include "pointmatch/stationremotecheck/core/yxbatch.h"
class ImportPageState;
class QmlPointMatchTransport;
class BackendVerificationState;
class StationRemoteAutoState;
class SimulationPageState final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList compositePoints READ compositePoints NOTIFY changed)
    Q_PROPERTY(QVariantList strategyBatches READ strategyBatches NOTIFY changed)
    Q_PROPERTY(bool strategyActive READ strategyActive NOTIFY changed)
    Q_PROPERTY(bool strategySaveFailed READ strategySaveFailed NOTIFY changed)
    Q_PROPERTY(QObject* backend READ backend CONSTANT)
    Q_PROPERTY(QObject* automatic READ automatic CONSTANT)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QAbstractItemModel* table READ table CONSTANT)
    Q_PROPERTY(bool loading READ loading NOTIFY changed)
    Q_PROPERTY(bool running READ running NOTIFY changed)
    Q_PROPERTY(bool paused READ paused NOTIFY changed)
    Q_PROPERTY(bool ready READ ready NOTIFY changed)
    Q_PROPERTY(bool supported READ supported NOTIFY changed)
    Q_PROPERTY(bool channel104Ready READ channel104Ready NOTIFY changed)
    Q_PROPERTY(bool serverReady READ serverReady NOTIFY changed)
    Q_PROPERTY(bool receiverReady READ receiverReady NOTIFY changed)
    Q_PROPERTY(bool canStart READ canStart NOTIFY changed)
    Q_PROPERTY(bool requiresTestValue READ requiresTestValue NOTIFY changed)
    Q_PROPERTY(QString startHint READ startHint NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(QString counts READ counts NOTIFY changed)
    Q_PROPERTY(QVariantMap statistics READ statistics NOTIFY changed)
    Q_PROPERTY(bool failuresOnly READ failuresOnly NOTIFY changed)
    Q_PROPERTY(QVariantList bayOptions READ bayOptions NOTIFY changed)
    Q_PROPERTY(int selectedBay READ selectedBay NOTIFY changed)
    Q_PROPERTY(int currentRow READ currentRow NOTIFY changed)
    Q_PROPERTY(QVariantMap columnFilters READ columnFilters NOTIFY changed)
    Q_PROPERTY(int visibleSelectionState READ visibleSelectionState NOTIFY changed)
    Q_PROPERTY(QString progress READ progress NOTIFY changed)
    Q_PROPERTY(QString details READ details NOTIFY changed)
    Q_PROPERTY(QStringList events READ events NOTIFY changed)
public:
    explicit SimulationPageState(ImportPageState *imports, QObject *parent = nullptr, PointMatchTransport *transport = nullptr);
    ~SimulationPageState() override;
    void waitForSequenceWrites();
    QAbstractItemModel *table() { return &m_filter; }
    QObject *backend() const;
    QObject *automatic() const;
    StationRemoteAutoState *automaticState() const {return m_automatic;}
    bool busy() const;
    bool loading() const { return m_loading; }
    QVariantList compositePoints() const { return m_compositePointOptions; }
    QVariantList strategyBatches() const { return m_strategyBatches; }
    bool strategyActive() const { return (m_strategy && m_strategy->active()) || (m_sequence && m_sequence->active()); }
    bool strategySaveFailed() const { return (m_strategy && m_strategy->failedSave()) || (m_sequence && m_sequence->failedSave()); }
    bool running() const;
    bool paused() const { return m_engine && m_engine->isRunning() && m_engine->isPaused(); }
    bool ready() const { return m_ready; }
    bool supported() const;
    bool channel104Ready() const;
    bool serverReady() const;
    bool receiverReady() const;
    bool canStart() const;
    bool hasData() const;
    bool requiresTestValue() const;
    QString startHint() const;
    QString message() const { return m_message; }
    QString counts() const;
    QVariantMap statistics() const { return m_model.statistics(m_filter.pointType()); }
    bool failuresOnly() const { return m_filter.failuresOnly(); }
    QVariantList bayOptions() const;
    int selectedBay() const { return m_filter.bay(); }
    Q_INVOKABLE void setBayFilter(int bayId);
    int currentRow() const;
    int visibleSelectionState() const;
    QVariantMap columnFilters() const;
    QString progress() const;
    QString details() const { return m_details; }
    QStringList events() const { return m_events; }
    Q_INVOKABLE void filter(int type, const QString &scope, const QString &search, bool failedOnly);
    Q_INVOKABLE void setColumnFilter(int column, const QString &text);
    Q_INVOKABLE void clearColumnFilters();
    Q_INVOKABLE void selectRow(int row, bool selected);
    Q_INVOKABLE void selectVisible(bool selected);
    Q_INVOKABLE void clearSelection();
    Q_INVOKABLE void toggleVisible();
    Q_INVOKABLE void showDetails(int row);
    Q_INVOKABLE void start(const QString &testValue, int intervalMs);
    Q_INVOKABLE void startSequence(const QString& kind, int holdMs, int timeoutMs, double offset, double tolerance, const QString& runId = {});
    Q_INVOKABLE void startComposite(int mappingId, int holdMs, int timeoutMs);
    Q_INVOKABLE void startStrategy(int holdMs, int timeoutMs, bool resume = false);
    Q_INVOKABLE void startAutoReset(int holdMs, int timeoutMs, int delayMs, int toleranceMs, int skewMs, bool resume = false);
    Q_INVOKABLE void retryStrategySave();
    Q_INVOKABLE void resumeStrategyBatch(const QString& runId);
    Q_INVOKABLE void pause();
    Q_INVOKABLE void resume();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void reload();
    Q_INVOKABLE void clearResults();
    Q_INVOKABLE int visibleRowForMapping(int mappingId) const;
    Q_INVOKABLE void stopServices();
signals:
    void changed();
    void pointStarted(int mappingId);
private:
    void completeSequenceSave();
    QString captureSoeCheckpoint(const QString &sourceKind,const QVariantMap &batch);
    QVariantList buildCompositeOptions() const;
    void startStrategyImpl(int holdMs, int timeoutMs, bool resume, const QVariantMap& autoResetSettings, const QString& batchId = {}, int compositeId = 0);
    void event(const QString &text);
    QVector<int> selectedMappingIds() const;
    BackendVerificationState *m_backend;
    StationRemoteAutoState *m_automatic=nullptr;
    ImportPageState *m_imports;
    PointMatchTransport *m_transport;
    QmlPointMatchTransport *m_protocol = nullptr;
    StationRemoteTableModel m_model;
    StationRemoteFilter m_filter;
    StationRemoteCheckSnapshot m_snapshot;
    QFutureWatcher<StationRemoteCheckSnapshot> m_loader;
    QFuture<QString> m_sequenceSaveFuture;
    QPointer<QFutureWatcher<QString>> m_sequenceSaveWatcher;
    StationSequence::SaveFinished m_sequenceSaveFinished;
    QVariantMap m_sequenceSavingSnapshot;
    QString m_preparedSoeSourceKind, m_preparedSoeRunId;
    std::unique_ptr<StationRemoteCheckEngine> m_engine;
    std::unique_ptr<YxBatch> m_strategy;
    std::unique_ptr<StationSequence> m_sequence;
    QVariantList m_strategyBatches, m_compositePointOptions;
    bool m_stopServicesWanted = false;
    std::unique_ptr<QLockFile> m_lock;
    QString m_message, m_progress, m_details;
    QStringList m_events;
    bool m_loading = false, m_ready = false;
    quint64 m_generation = 0, m_readGeneration = 0;
    int m_pass = 0, m_fail = 0;
    int m_roundTotal = 0;
};
