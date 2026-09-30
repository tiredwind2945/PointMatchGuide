#pragma once
#include "pointmatch/stationremotecheck/models/backendverificationmodel.h"
#include "pointmatch/stationremotecheck/ui/backendverificationtask.h"
#include <QFutureWatcher>
#include <QUrl>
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
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(QString summary READ summary NOTIFY changed)
    Q_PROPERTY(QString source READ source NOTIFY changed)
    Q_PROPERTY(QString detail READ detail NOTIFY changed)
public:
    explicit BackendVerificationState(ImportPageState *imports,QObject *parent);
    ~BackendVerificationState()override;
    QAbstractItemModel* table(){return &m_model;}
    bool busy()const{return m_working;}
    bool capturing()const{return m_capturing;}
    bool canImport()const;
    bool canVerify()const{return canImport()&&!m_snapshot.history.isEmpty();}
    bool canExport()const{return canImport()&&!m_snapshot.results.isEmpty();}
    QString message()const{return m_message;}
    QString summary()const;
    QString source()const;
    QString detail()const{return m_detail;}
    void attachEngine(StationRemoteCheckEngine *engine);
    Q_INVOKABLE void reload();
    Q_INVOKABLE void importLog(const QUrl &source);
    Q_INVOKABLE void verify(double threshold,int windowSeconds);
    Q_INVOKABLE void exportResults(const QUrl &destination);
    Q_INVOKABLE void filter(int view,const QString &search,bool problemsOnly);
    Q_INVOKABLE void showDetails(int row);
signals:
    void changed();
private:
    void beginCapture();
    void acceptEvent(quint32,bool,quint8,const QDateTime&,const QDateTime&);
    void finishCapture();
    void publish();
    ImportPageState *m_imports;
    BackendVerificationModel m_model;
    BackendVerificationSnapshot m_snapshot;
    QFutureWatcher<BackendVerificationSnapshot> m_reader;
    QFutureWatcher<BackendVerificationCompletion> m_worker;
    QString m_message,m_detail;
    quint64 m_generation=0,m_readGeneration=0;
    bool m_working=false,m_reading=false,m_reloadPending=false,m_capturing=false,m_captureFailed=false;
};
