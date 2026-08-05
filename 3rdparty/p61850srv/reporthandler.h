#ifndef REPORTHANDLER_H
#define REPORTHANDLER_H

#include <QObject>
#include "p6datahandler.h"
#include "p6data.h"
#include <QTimer>
#include <QList>
#include <QPair>
#include <QEvent>
#include <QSet>


enum ReoprtOptFields{
OPTFLDS_RESERVED,
OPTFLDS_SEQUENCE_NUMBER,
OPTFLDS_TIMESTAMP,
OPTFLDS_REASON_FOR_INCLUSION,
OPTFLDS_DATA_SET_NAME,
OPTFLDS_DATA_REFERENCE,
OPTFLDS_BUFFER_OVERFLOW,
OPTFLDS_ENTRYID	,
OPTFLDS_CONFREGV,
OPTFLDS_SEGMENTATION
};

struct DS_VarData
{
    P6Data* val;
    P6Data* ref;
    P6Data* reason;
    DS_VarData(){
        val=0;
        ref=0;
        reason=0;
    }
};

struct ReportEntry
{
    MMSVarVal timeStamp;
    quint64 entryID;
    MMSVarVal inc;
    MMSVarVal SegmentationNum;
    MMSVarVal SegmentationContinue;

    QList<MMSVarVal> ref;
    QList<MMSVarVal> data;
    QList<MMSVarVal> reason;
    bool isGI;
    ReportEntry(){
        entryID=0;
        isGI=false;
    }
};

const QEvent::Type EVENT_GI = (QEvent::Type)(QEvent::User+2);


class ReportHandler : public P6DataHandler
{
    Q_OBJECT
public:
    explicit ReportHandler(QObject *parent = 0);
    virtual int WriteValue(P6Data *data, const QVariant &v, void *clientID, bool &update);
    void InitVars();

    void MarkChange(int index,int reason);
    void Start();
    void Stop();

    QString GetRef();
protected:
    void customEvent(QEvent *e);
    void AddToBuffer(const ReportEntry& re);
    bool SendReportIn(int reason, const QDateTime &tm);
    void SendReport(const ReportEntry& re);
    void SendReport(int reason);
    quint64 GetEntryID();
    void UpdateEntryID();
    void SendChange();
    void StartBufTmTimer();

    void UpdateSqNum(bool reset=false);

    void StartGI();
private slots:
    void DisConnected(void* client);
    void IntgTimerOut();
    void BufTmTimerOut();
public:
    P6Data* m_report;
    void* m_client;
    P6Data* m_RptEna;
    P6Data* m_RptID;
    P6Data* m_SqNum;
    P6Data* m_DatSet;
    P6Data* m_ConfRev;
    P6Data* m_EntryID;
    P6Data* m_IntgPd;
    P6Data* m_GI;
    P6Data* m_TrgOps;
    P6Data* m_PurgeBuf;
    P6Data* m_BufTm;
    P6Data* m_OptFlds;
    P6Data* m_TimeofEntry;
    P6Data* m_Resv;
    bool m_buffered;
    QString m_name;
private:
    P6Data* m_SegmentationNum;
    P6Data* m_SegmentationContinue;
    P6Data* m_TimeStamp;
    P6Data* m_includ;
    P6Data* m_BufOverFlow;
    QList<DS_VarData> m_lstVars;
    QTimer* m_timer;
    QList<ReportEntry> m_lstReportBuffer;
    quint64 m_ReqEntryID;
    int m_maxBufferCount;
    int m_startIndex;
    int m_maxDataPerReport;
    QTimer* m_bufTmTimer;
    QMap<int,MMSVarVal> m_mapBufEvent;
    bool m_gi_posted;
    bool m_init_ok;
    bool m_hasStarted;
    quint32 m_recvCleint;
};

#endif // REPORTHANDLER_H
