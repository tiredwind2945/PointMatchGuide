#pragma once
#include "pointmatch/stationremotecheck/core/stationautoprojection.h"
#include "pointmatch/stationremotecheck/models/stationautomodel.h"
#include "pointmatch/stationremotecheck/store/stationremotecheckrepository.h"
#include "pointmatch/stationremotecheck/core/stationautoyx.h"
#include <QFutureWatcher>
#include <QLockFile>
#include <memory>

class ImportPageState;
class BackendVerificationState;
class StationRemoteAutoState final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QAbstractItemModel* table READ table CONSTANT)
    Q_PROPERTY(bool ready READ ready NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool running READ running NOTIFY changed)
    Q_PROPERTY(bool paused READ paused NOTIFY changed)
    Q_PROPERTY(bool pausing READ pausing NOTIFY changed)
    Q_PROPERTY(bool finishing READ finishing NOTIFY changed)
    Q_PROPERTY(bool interrupting READ interrupting NOTIFY changed)
    Q_PROPERTY(bool canStart READ canStart NOTIFY changed)
    Q_PROPERTY(bool saveFailed READ saveFailed NOTIFY changed)
    Q_PROPERTY(bool completed READ completed NOTIFY changed)
    Q_PROPERTY(bool hasCurrentRun READ hasCurrentRun NOTIFY changed)
    Q_PROPERTY(bool canConfigure READ canConfigure NOTIFY changed)
    Q_PROPERTY(bool problemsOnly READ problemsOnly NOTIFY changed)
    Q_PROPERTY(int currentPointId READ currentPointId NOTIFY changed)
    Q_PROPERTY(int intervalMs READ intervalMs NOTIFY changed)
    Q_PROPERTY(bool strictSoeEnabled READ strictSoeEnabled NOTIFY changed)
    Q_PROPERTY(int soeToleranceMs READ soeToleranceMs NOTIFY changed)
    Q_PROPERTY(bool needsLogVerification READ needsLogVerification NOTIFY changed)
    Q_PROPERTY(bool logPromptPending READ logPromptPending NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(QString startHint READ startHint NOTIFY changed)
    Q_PROPERTY(QString phase READ phase NOTIFY changed)
    Q_PROPERTY(QString progressText READ progressText NOTIFY changed)
    Q_PROPERTY(QVariantMap nextAction READ nextAction NOTIFY changed)
    Q_PROPERTY(QVariantMap statistics READ statistics NOTIFY changed)
    Q_PROPERTY(QString detail READ detail NOTIFY changed)
public:
    StationRemoteAutoState(ImportPageState *,BackendVerificationState *,PointMatchTransport *,QObject *parent);
    ~StationRemoteAutoState()override;
    QAbstractItemModel *table(){return &m_filter;}
    bool ready()const{return !m_loading && m_snapshot.error.isEmpty() && !m_snapshot.masterRows.isEmpty();}
    bool busy()const{return m_preparing || running() || m_engine.hasUnsettledUpdate() || m_saving || m_saveFailed || m_finishPending || m_settingsSaving || m_childSaving;}
    bool running()const{return m_engine.active();}
    bool paused()const{return m_engine.paused();}
    bool pausing()const{return m_engine.pausing();}
    bool finishing()const{return m_engine.finishing();}
    bool interrupting()const{return m_engine.interrupting();}
    bool canStopServicesWhileUnsettled()const;
    bool canStart()const;
    bool saveFailed()const{return m_saveFailed;}
    bool completed()const;
    bool hasCurrentRun()const;
    bool hasData()const{return ready();}
    bool canConfigure()const;
    bool problemsOnly()const{return m_filter.problemsOnly();}
    int currentPointId()const{return m_currentPointId;}
    int intervalMs()const;
    bool strictSoeEnabled()const{return m_strictSoeEnabled;}
    int soeToleranceMs()const{return m_soeToleranceMs;}
    bool needsLogVerification()const;
    bool logPromptPending()const{return m_logPromptPending;}
    QString message()const;
    QString startHint()const;
    QString phase()const;
    QString progressText()const;
    QVariantMap nextAction()const;
    QVariantMap statistics()const{return m_model.statistics();}
    QString detail()const{return m_detail;}
    Q_INVOKABLE void start(int intervalMs=0);
    Q_INVOKABLE void saveInterval(int intervalMs);
    Q_INVOKABLE void saveSettings(int intervalMs,bool strictSoe,int toleranceMs);
    Q_INVOKABLE void dismissLogPrompt(){if(m_logPromptPending){m_logPromptPending=false;emit changed();}}
    Q_INVOKABLE void pause(){m_engine.pause();}
    Q_INVOKABLE void resume();
    Q_INVOKABLE void finishSending();
    Q_INVOKABLE void stop();
    void stop(const QString &reason);
    Q_INVOKABLE void retrySave();
    Q_INVOKABLE void clear();
    Q_INVOKABLE void filter(const QString &search,bool problemsOnly){m_filter.filter(search,problemsOnly);emit changed();}
    Q_INVOKABLE int visibleRowForPoint(int masterId)const;
    Q_INVOKABLE void showDetails(int row);
    Q_INVOKABLE void selectChild(int row, int choice);
    void reload();
    void waitForWrites();
signals:
    void changed();
    void currentPointDispatched(int masterId);
private:
    void refreshRows();
    bool matchesCurrentRun() const;
    void updateRows(QVector<StationAutoRow> rows);
    void updateReadiness(QVector<StationAutoRow> &rows) const;
    void refreshReadiness();
    void refreshLiveConnection();
    QString pendingStartError() const;
    void flushResults();
    void completeSave();
    void finishCapture();
    ImportPageState *m_imports;
    BackendVerificationState *m_backend;
    PointMatchTransport *m_transport;
    StationAutoYx m_engine;
    StationAutoModel m_model;
    StationAutoFilter m_filter;
    StationAutoProjection m_projection;
    StationRemoteCheckSnapshot m_snapshot;
    QFutureWatcher<StationRemoteCheckSnapshot> m_reader;
    QFutureWatcher<BackendVerificationSnapshot> m_starter;
    QFutureWatcher<QString> m_saver;
    QFutureWatcher<QString> m_settingsSaver;
    QFutureWatcher<QString> m_childSaver;
    QVector<StationAutoYxPoint> m_prepared;
    QVector<PointMappingRecord> m_executableTargets;
    QHash<int,int> m_preparedIndex;
    QVector<int> m_startChannels;
    QVariantList m_startReceivers;
    QVector<StationAutoYxResult> m_pending, m_writing;
    QHash<int,QString> m_dispatched;
    std::unique_ptr<QLockFile> m_lock;
    QString m_message,m_detail,m_finishReason,m_startCancelReason,m_liveDirectory;
    quint64 m_generation=0,m_readGeneration=0;
    int m_interval=200;
    int m_pendingInterval=200,m_liveRunId=0,m_promptedRunId=0;
    int m_currentPointId=0;
    int m_soeToleranceMs=0,m_pendingSoeToleranceMs=0;
    bool m_strictSoeEnabled=false,m_pendingStrictSoeEnabled=false;
    bool m_loading=false,m_preparing=false,m_saving=false,m_saveFailed=false,m_finishPending=false,m_finishCompleted=false;
    bool m_startCancelled=false;
    bool m_settingsSaving=false,m_childSaving=false,m_logPromptPending=false;
    bool m_displayCleared=false;
    bool m_allPointsPassed=false;
    bool m_hasCurrentRun=false,m_hasReadableTarget=false;
    bool m_liveConnected=false;
    QVector<int> m_liveChannels;
    int m_clearedRunId=-1,m_clearedHistoryRevisionId=0,m_clearedCheckRevisionId=0;
};
