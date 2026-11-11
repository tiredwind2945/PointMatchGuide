#pragma once
#include "pointmatch/stationremotecheck/models/backendverificationmodel.h"
#include "pointmatch/stationremotecheck/ui/backendverificationtask.h"
#include <QFutureWatcher>
#include <QUrl>
#include <QVariantMap>
#include <QTimer>
#include <QSet>
#include "pointmatch/common/core/pointmatchtransport.h"
#include "pointmatch/stationremotecheck/core/stationautoyx.h"
class ImportPageState;
class StationRemoteCheckEngine;
class BackendVerificationState final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QAbstractItemModel* table READ table CONSTANT)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool capturing READ capturing NOTIFY changed)
    Q_PROPERTY(bool canImport READ canImport NOTIFY changed)
    Q_PROPERTY(bool canVerify READ canVerify NOTIFY changed)
    Q_PROPERTY(bool canExport READ canExport NOTIFY changed)
    Q_PROPERTY(bool strictSoe READ strictSoe NOTIFY changed)
    Q_PROPERTY(bool persistenceFailed READ persistenceFailed NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(QString summary READ summary NOTIFY changed)
    Q_PROPERTY(QString source READ source NOTIFY changed)
    Q_PROPERTY(QString detail READ detail NOTIFY changed)
    Q_PROPERTY(QVariantList revisions READ revisions NOTIFY changed)
    Q_PROPERTY(int selectedRevision READ selectedRevision NOTIFY changed)
    Q_PROPERTY(bool historical READ historical NOTIFY changed)
    Q_PROPERTY(QVariantMap revisionSummary READ revisionSummary NOTIFY changed)
    Q_PROPERTY(QVariantMap logImportSummary READ logImportSummary NOTIFY changed)
    Q_PROPERTY(QVariantMap resultSummary READ resultSummary NOTIFY changed)
public:
    explicit BackendVerificationState(ImportPageState *imports,QObject *parent);
    ~BackendVerificationState()override;
    QAbstractItemModel* table(){return &m_model;}
    bool busy()const{return m_working||m_reading||m_captureWriting;}
    bool executing()const{return m_working || m_capturing || m_captureFailed || m_captureWriting || m_finishPending;}
    bool strictSoe()const{return m_snapshot.checkKind=="SOE";}
    const BackendVerificationSnapshot &snapshot()const{return m_snapshot;}
    void beginAutomaticCapture(const BackendVerificationSnapshot &snapshot);
    void markAutomaticDispatch(int masterId);
    void acceptAutomaticSample(const PointMatchSoeSample &sample,const QString &stage);
    void applyAutomaticResults(const QVector<StationAutoYxResult> &results);
    void finishAutomaticCapture(bool completed,const QString &reason);
    bool persistenceFailed()const{return m_captureFailed;}
    bool capturing()const{return m_capturing;}
    bool canImport()const;
    bool canVerify()const{return canImport()&&(strictSoe()?!m_snapshot.sourceFile.isEmpty():!m_snapshot.history.isEmpty());}
    bool canExport()const;
    QString message()const{return m_message;}
    QString summary()const;
    QString source()const;
    QString detail()const{return m_detail;}
    QVariantList revisions()const;
    QVariantMap revisionSummary()const;
    QVariantMap logImportSummary()const;
    QVariantMap resultSummary()const;
    int selectedRevision()const{return m_selectedRevision;}
    bool historical()const{return m_selectedRevision>0;}
    void attachEngine(StationRemoteCheckEngine *engine);
    void attachTransport(PointMatchTransport *transport);
    QString beginSoeCapture(const BackendVerificationContext &context);
    void setCaptureStage(const QString &stage){m_stage=stage;}
    void finishSoeCapture(bool completed,const QString &reason);
    void waitForCaptureWrites();
    Q_INVOKABLE void reload();
    Q_INVOKABLE void selectPreAcceptanceRun(int runId);
    Q_INVOKABLE void selectRevision(int id);
    Q_INVOKABLE void importLog(const QUrl &source);
    Q_INVOKABLE void importAndVerifyLog(const QUrl &source,double threshold=1.0,int windowSeconds=60);
    Q_INVOKABLE void verify(double threshold,int windowSeconds);
    Q_INVOKABLE void verifySoe(double threshold,int windowSeconds,int toleranceMs);
    Q_INVOKABLE void retryCaptureSave();
    Q_INVOKABLE void exportResults(const QUrl &destination);
    Q_INVOKABLE void filter(int view,const QString &search,bool problemsOnly);
    Q_INVOKABLE void showDetails(int row);
signals:
    void changed();
    void snapshotChanged();
    void automaticResultsApplied(const QVector<BackendLifecycleEvent> &events);
    void captureAppended(const QVector<MasterStationYxEvent> &events);
    void captureFailed();
private:
    void beginCapture();
    void acceptEvent(quint32,bool,quint8,const QDateTime&,const QDateTime&);
    void finishCapture(bool completed=true,const QString &reason={});
    void acceptSoeSample(const PointMatchSoeSample &sample);
    void appendSample(const PointMatchSoeSample &sample,const QString &stage);
    void savePendingCapture();
    void completeCaptureWrite(const BackendCaptureWriteResult &);
    void failCapture(const QString &reason);
    void publish();
    ImportPageState *m_imports;
    BackendVerificationModel m_model;
    BackendVerificationSnapshot m_snapshot;
    QFutureWatcher<BackendVerificationSnapshot> m_reader;
    QFutureWatcher<BackendVerificationCompletion> m_worker;
    QFutureWatcher<BackendCaptureWriteResult> m_captureSaver;
    QTimer m_captureFlushTimer;
    BackendCaptureWrite m_captureRequest;
    QSet<int> m_captureChannels;
    QSet<quint32> m_captureIoas;
    QHash<int,quint32> m_automaticMasterIoas;
    QHash<quint32,QDateTime> m_automaticDispatchTimes;
    bool m_captureWriting=false;
    QString m_message,m_detail,m_importNotice;
    quint64 m_generation=0,m_readGeneration=0;
    bool m_working=false,m_reading=false,m_reloadPending=false,m_capturing=false,m_captureFailed=false,m_operationFailed=false,m_exporting=false;
    QString m_stage,m_finishReason;
    QDateTime m_captureStartedAt;
    QVector<MasterStationYxEvent> m_pendingEvents;
    bool m_finishPending=false,m_finishCompleted=false;
    bool m_automaticFinishReady=false;
    int m_selectedRevision=0;
};
