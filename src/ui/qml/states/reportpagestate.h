#pragma once
#include "pointmatch/report/pointmatchreportreader.h"
#include "pointmatch/report/pointmatchreportmodel.h"
#include "pointmatch/report/pointmatchreportexport.h"
#include <QFutureWatcher>
#include <QVariantMap>
#include <QUrl>
class ImportPageState;
class ReportPageState final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QAbstractItemModel* table READ table CONSTANT)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool exporting READ exporting NOTIFY changed)
    Q_PROPERTY(bool canExport READ canExport NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(QVariantList runs READ runs NOTIFY changed)
    Q_PROPERTY(int selectedRun READ selectedRun NOTIFY changed)
    Q_PROPERTY(QVariantMap summary READ summary NOTIFY changed)
    Q_PROPERTY(QString detail READ detail NOTIFY changed)
    Q_PROPERTY(QString exportedPath READ exportedPath NOTIFY changed)
public:
    explicit ReportPageState(ImportPageState *imports);
    ~ReportPageState() override;
    QAbstractItemModel *table(){return &m_model;}
    bool exporting()const{return m_working;}
    bool busy()const{return m_reading||m_working;}
    bool canExport()const;
    bool hasData()const{return m_snapshot.error.isEmpty() && (m_snapshot.data.total > 0 || !m_snapshot.data.rows.isEmpty());}
    QString message()const{return m_message;}
    QVariantMap summary()const;
    QVariantList runs()const;
    int selectedRun()const{return m_selectedRun;}
    Q_INVOKABLE void selectRun(int id);
    QString detail()const{return m_detail;}
    QString exportedPath()const{return m_exportedPath;}
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void setActive(bool active);
    Q_INVOKABLE void exportReport(const QUrl &destination, int scope = 0);
    Q_INVOKABLE void verifyReport(const QUrl &path);
    Q_INVOKABLE void filter(int status,const QString &type,const QString &search);
    Q_INVOKABLE void showDetails(int row);
    Q_INVOKABLE void showSoeDetails();
private:
    void invalidate();
    void publish();
    QString configPath()const;
    ImportPageState *m_imports;
    PointMatchReportModel m_model;
    PointMatchReportSnapshot m_snapshot;
    QFutureWatcher<PointMatchReportSnapshot> m_reader;
    QFutureWatcher<PointMatchReportExportResult> m_worker;
    quint64 m_generation=0,m_readGeneration=0;
    bool m_active=false,m_reading=false,m_working=false,m_pending=false,m_simulationBusy=false;
    bool m_importWasActive=false;
    QString m_message,m_detail,m_exportedPath;
    int m_selectedRun=0;
signals:
    void changed();
};
