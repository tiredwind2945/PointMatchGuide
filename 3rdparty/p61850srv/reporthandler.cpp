#if _MSC_VER >= 1600
#pragma execution_character_set("utf-8")
#endif

#include "reporthandler.h"
#include "p61850server.h"
#include <QtDebug>
#include "p6ln.h"
#include <QCoreApplication>
#include <QBitArray>
#include <QDateTime>
#include "p6ld.h"
#include "p61850handler.h"
#include "subscribehandler.h"
#include "toolapi.h"


#define INVALID_ENTRY_ID 0xffffffffffffffff

ReportHandler::ReportHandler(QObject *parent) :
    P6DataHandler(parent)
{
    this->m_client=0;
    this->m_DatSet=0;
    this->m_report=0;
    this->m_RptEna=0;
    this->m_RptID=0;
    this->m_SqNum=0;

    this->m_DatSet=0;
    this->m_ConfRev=0;
    this->m_EntryID=0;
    this->m_IntgPd=0;
    this->m_GI=0;
    this->m_TrgOps=0;
    this->m_PurgeBuf=0;
    this->m_BufTm=0;
    this->m_OptFlds=0;
    this->m_TimeofEntry=0;
    this->m_Resv=0;

    this->m_SegmentationContinue = new P6Data(this);
    this->m_SegmentationContinue->SetTDL("Bool");
    this->m_SegmentationContinue->SetValue(false);

    this->m_SegmentationNum = new P6Data(this);
    this->m_SegmentationNum->SetTDL("Ushort");
    this->m_SegmentationNum->SetValue(0);

    this->m_TimeStamp = new P6Data(this);
    this->m_TimeStamp->SetTDL("Btime6");

    this->m_BufOverFlow = new P6Data(this);
    this->m_BufOverFlow->SetTDL("Bool");
    this->m_BufOverFlow->SetValue(false);


    this->m_includ = 0;
    m_recvCleint=0;

    connect(P61850Server::Instance(),
            SIGNAL(DisConnected(void*)),
            this,
            SLOT(DisConnected(void*))
            );

    m_timer= new QTimer(this);
    connect(m_timer,
            SIGNAL(timeout()),
            this,
            SLOT(IntgTimerOut())
            );

    m_bufTmTimer= new QTimer(this);
    m_bufTmTimer->setSingleShot(true);
    connect(m_bufTmTimer,
            SIGNAL(timeout()),
            this,
            SLOT(BufTmTimerOut())
            );

    m_buffered = false;
    m_ReqEntryID=0;
    m_maxBufferCount=P61850Handler::GetInstance()
            ->m_maxBufferCount;
    m_startIndex=0;
    m_maxDataPerReport= P61850Handler::GetInstance()
            ->m_maxDataPerReport;
    m_gi_posted=false;

    m_init_ok=false;
    m_hasStarted=false;
}

void ReportHandler::BufTmTimerOut()
{
    SendChange();
}

void ReportHandler::IntgTimerOut()
{
    SendReport(TRIG_INTG);
}

void ReportHandler::DisConnected(void *client)
{
    if(client==m_client)
    {
        DEBUG_MARK_POS;
        qDebug()<<("DisConnected");
        Stop();
    }
}

void ReportHandler::StartGI()
{
    if(m_gi_posted){
        return;
    }
    m_gi_posted=true;
    QEvent* e = new QEvent(EVENT_GI);
    qApp->postEvent(this,e);
}

int ReportHandler::WriteValue(P6Data *data, const QVariant &v, void *clientID, bool &update)
{
	//DEBUG_MARK_POS;
	//qDebug() << "报告控制块 report write:" << data->GetLDName() + "/" + data->GetDataName() << v;
    if(!m_init_ok){
        qWarning()<<"no inited ,write fail"<<GetRef();
        return MMS_OBJ_ACCESS_DENIED;
    }
   
    update=true;
    if(!m_buffered){
        if(m_Resv){
            if(m_Resv->GetValue().toBool()){
                if(P61850Server::Instance()->GetIPOfClient(clientID)!=m_recvCleint){
                    qDebug()<<"resv by other:"<<m_recvCleint;
                    return MMS_TEMP_UNAVAIL;
                }
            }
        }
    }
    if(data==m_Resv){
        update=true;
        if(v.toBool()){
            m_recvCleint=P61850Server::Instance()->GetIPOfClient(clientID);
            qDebug()<<"client recv enable:"<<m_recvCleint<<GetRef();
        }
        return MMS_DA_OK;
    }
    if(data == m_RptID){
        update=true;
        return MMS_DA_OK;
    }
    if(data == m_RptEna ){
        if(m_client){
            if(m_client==clientID){
                if(v.toBool()){
                    qWarning()<<"enable already"<<GetRef();
                    return MMS_DA_OK;
                }
                else{
                    Stop();
                    return MMS_DA_OK;
                }
            }
            qWarning()<<"other enabled"<<GetRef();
            return MMS_TEMP_UNAVAIL;
        }
        if(v.toBool()){
            m_client = clientID;
            Start();
            return MMS_DA_OK;
        }
        return MMS_DA_OK;
    }

    if(data == m_DatSet){
        qWarning()<<"DatSet cannot write"<<GetRef();
        return MMS_OBJ_ACCESS_DENIED;
    }
    if(data == m_ConfRev){
        qWarning()<<"ConfRev  cannot write"<<GetRef();
        return MMS_OBJ_ACCESS_DENIED;
    }
    if(data == m_OptFlds){
        if(m_RptEna->GetValue().toBool()){
            qWarning()<<"enabled, can not write OptFlds"<<GetRef();
            return MMS_TEMP_UNAVAIL;
        }
        QBitArray bits = v.toBitArray();
        if(!m_buffered){
            bits.setBit(OPTFLDS_ENTRYID,false);
            bits.setBit(OPTFLDS_BUFFER_OVERFLOW,false);
        }
        if(bits.size()<10){
            bits.resize(10);
        }
        m_OptFlds->SetValue(bits);
        update=false;
        return MMS_DA_OK;
    }
    if(data == m_BufTm){
        if(m_RptEna->GetValue().toBool()){
            qWarning()<<"enabled, cnnot write BufTm"<<GetRef();
            return MMS_TEMP_UNAVAIL;
        }
        update=true;
        if(m_BufTm->GetValue().toUInt()!=v.toUInt() ){
            qDebug()<<"Change BufTm,clear buffer"<<GetRef();
            m_lstReportBuffer.clear();
        }
        return MMS_DA_OK;
    }
    if(data==m_SqNum){
        qWarning()<<"cannot write SqNum"<<GetRef();
        return MMS_OBJ_ACCESS_DENIED;
    }
    if(data==m_TrgOps){
        if(m_RptEna->GetValue().toBool()){
            qWarning()<<"enabled, cnnot write TrgOps"<<GetRef();
            return MMS_TEMP_UNAVAIL;
        }
        update=true;
        if(m_TrgOps->GetValue().toBitArray()!=v.toBitArray()){
            qDebug()<<"change TrgOps,clear buffer"<<GetRef();
            m_lstReportBuffer.clear();
        }
        return MMS_DA_OK;
    }
    if(data==m_IntgPd){
        if(m_RptEna->GetValue().toBool()){
            qWarning()<<"enabled, cnnot write IntgPd"<<GetRef();
            return MMS_TEMP_UNAVAIL;
        }
        update=true;
        if(m_IntgPd->GetValue().toUInt()!=v.toUInt() ){
            qDebug()<<"change IntgPd,clear buffer";
            m_lstReportBuffer.clear();
        }
        return MMS_DA_OK;
    }
    if(data==m_GI){
        if(!m_RptEna->GetValue().toBool()){
            qWarning()<<"not enable,cannot gi"<<GetRef();
            return MMS_TEMP_UNAVAIL;
        }
        if(!v.toBool()){
            qWarning()<<"gi value :false"<<GetRef();
            return MMS_DA_OK;
        }
        if(m_GI->GetValue().toBool()){
            qWarning()<<"gi anready ，not send yet:"<<GetRef();
            return MMS_DA_OK;
        }
        update=false;
        m_GI->SetValue(true);
        StartGI();
        return MMS_DA_OK;
    }
    if(data == m_PurgeBuf){
        if(m_RptEna->GetValue().toBool()){
            qWarning()<<"enabled, cnnot write PurgeBuf"<<GetRef();
            return MMS_TEMP_UNAVAIL;
        }
        m_lstReportBuffer.clear();
        update=false;
        return MMS_DA_OK;
    }
    if(data == m_EntryID){
        if(m_RptEna->GetValue().toBool()){
            qWarning()<<"enabled, cnnot write EntryID"<<GetRef();
            return MMS_TEMP_UNAVAIL;
        }
        QByteArray ba = v.toByteArray();
        while(ba.size()<8){
            ba.append((char)0);
        }
        memcpy(&m_ReqEntryID,ba.data(),qMin(8,ba.size()));
        update=false;
        return MMS_DA_OK;
    }
    if(data == m_TimeofEntry){
        return MMS_OBJ_ACCESS_DENIED;
    }
    return MMS_OBJ_ACCESS_DENIED;
}

void ReportHandler::InitVars()
{
    if(m_Resv){
        m_Resv->SetValue(false);
    }
    QString datSet = m_DatSet->GetValue().toString();
    datSet = datSet.section("$",-1);
    P6LN* ln = qobject_cast<P6LN*>(m_report->GetParent("P6LN"));
    if(!ln){
        return;
    }
    P6LD* ld = qobject_cast<P6LD*>(ln->parent());
    if(!ld){
        return;
    }
    P6DataSet * theDS=0;
    foreach (P6DataSet* ds, ln->GetDSList()) {
        if(ds->m_name == datSet){
            theDS=ds;
            break;
        }
    }
    if(!theDS){
        return;
    }
    theDS->m_lstReport.append(this);
    m_includ = new P6Data(this);
    m_includ->SetTDL(QString("BVstring%1").arg(theDS->m_lstVars.count()));
    foreach (P6Data* d, theDS->m_lstVars) {
        DS_VarData vd;
        if(!d){
            return;
        }
        if(!d->GetHandler()){
            new SubscribeHandler(d,P61850Server::Instance());
        }
        vd.ref = new P6Data(this);
        vd.ref->SetTDL("Vstring65");
        vd.ref->SetValue( d->GetLDName()+"/"+d->GetRefName());
        vd.reason = new P6Data(this);
        vd.reason->SetTDL("Bvstring6");
        QBitArray bits;
        bits.resize(6);
        vd.reason->SetValue(bits);
        vd.val = d;
        m_lstVars.append(vd);
    }
    m_init_ok=true;
}

void ReportHandler::Start()
{
    m_hasStarted=true;
    m_RptEna->SetValue(true);
    if(m_buffered){
        qDebug()<<"enable brcb，EntryID:"<<m_ReqEntryID<<GetRef();
        bool first=true;
        if(m_ReqEntryID!=INVALID_ENTRY_ID){
            for(int i=0;i<m_lstReportBuffer.count();i++){
                ReportEntry& re = m_lstReportBuffer[i];
                if(re.entryID>m_ReqEntryID){
                    if(first){
                        m_BufOverFlow->SetValue(true);
                    }
                    SendReport(re);
                    m_BufOverFlow->SetValue(false);
                    first=false;
                    qDebug()<<"send bufferd report:"<<re.entryID<<GetRef();
                }
            }
        }
    }
    if(m_IntgPd->GetValue().toUInt()!=0){
        //qDebug()<<m_name<<"IntgPd:"<<m_IntgPd->GetValue().toUInt();
        m_timer->setInterval(m_IntgPd->GetValue().toUInt());
        m_timer->start();
    }
    else{
        m_timer->stop();
    }
    m_GI->SetValue(false);
}

QString ReportHandler::GetRef()
{
    return m_report->GetLDName()
            +"/"+m_report->GetDataName();
}

void ReportHandler::Stop()
{
    m_RptEna->SetValue(false);
    m_GI->SetValue(false);
    m_client=0;
    m_ReqEntryID=0;
    UpdateSqNum(true);
}

void ReportHandler::SendChange()
{
    if(m_mapBufEvent.isEmpty()){
        return;
    }
    //qDebug()<<"发送变化报告:"<<GetRef();
    m_SegmentationContinue->SetValue(false);
    m_SegmentationNum->SetValue(0);
    UpdateEntryID();

    ReportEntry re;
    re.entryID = GetEntryID();
    re.timeStamp.m_type = "Btime6";
    re.timeStamp.m_value = QDateTime::currentDateTime();
    re.inc = m_includ->GetVarValue();
    re.SegmentationContinue=m_SegmentationContinue->GetVarValue();
    re.SegmentationNum=m_SegmentationNum->GetVarValue();

    QBitArray bitsInclude;
    bitsInclude.resize(m_lstVars.count());
    for(QMap<int,MMSVarVal>::Iterator i=m_mapBufEvent.begin();i!=m_mapBufEvent.end();i++) {
        bitsInclude.setBit(i.key());
    }
    re.inc.m_value=bitsInclude;
    QBitArray bitsNoReason;
    bitsNoReason.resize(6);
    for(int k=0;k<m_lstVars.count();k++){
        if(bitsInclude.testBit(k)){
            re.data.append(m_mapBufEvent.value(k));
            re.ref.append(m_lstVars[k].ref->GetVarValue());
            re.reason.append(m_lstVars[k].reason->GetVarValue());
        }
        m_lstVars[k].reason->SetValue(bitsNoReason,false);
    }
    AddToBuffer(re);
    SendReport(re);
    m_mapBufEvent.clear();
    m_bufTmTimer->stop();
}


void ReportHandler::StartBufTmTimer()
{
    if(!m_bufTmTimer->isActive()){
        int bufTm = m_BufTm->GetValue().toUInt();
        m_bufTmTimer->setInterval(bufTm);
        m_bufTmTimer->start();
    }
}

void ReportHandler::MarkChange(int index, int reason)
{
    if(index<0 || index>=m_lstVars.count()){
        return;
    }
    QBitArray ops = m_TrgOps->GetValue().toBitArray();
    if(!ops.testBit(reason)){
        return;
    }
    if(m_mapBufEvent.count() == m_maxDataPerReport){
        SendChange();
    }
    QBitArray bitsReason = m_lstVars[index].reason->GetValue().toBitArray();
    if(bitsReason.testBit(reason)){
        SendChange();
    }
    bitsReason = m_lstVars[index].reason->GetValue().toBitArray();
    bitsReason.setBit(reason,true);
    m_lstVars[index].reason->SetValue(bitsReason);
    m_mapBufEvent[index]=m_lstVars[index].val->GetVarValue();
    StartBufTmTimer();
}

void ReportHandler::UpdateEntryID()
{
    if(!m_buffered){
        return;
    }
    if(!m_EntryID){
        return;
    }
    quint64 entryID;
    QByteArray ba = m_EntryID->GetValue().toByteArray();
    memcpy(&entryID,ba.data(),8);
    entryID++;
    memcpy(ba.data(),&entryID,8);
    m_EntryID->SetValue(ba);
}

quint64 ReportHandler::GetEntryID()
{
    if(!m_EntryID){
        return INVALID_ENTRY_ID;
    }
    quint64 entryID;
    QByteArray ba = m_EntryID->GetValue().toByteArray();
    memcpy(&entryID,ba.data(),8);
    return entryID;
}

void ReportHandler::AddToBuffer(const ReportEntry &re)
{
    if(!m_buffered){
        return;
    }
    if(!m_hasStarted){
        return;
    }
    //qDebug()<<m_maxBufferCount;
    if(re.isGI){
        for(int i=0;i<m_lstReportBuffer.size();i++){
            ReportEntry& ire=m_lstReportBuffer[i];
            if(ire.isGI){
                m_lstReportBuffer.removeAt(i);
                break;
            }
        }
    }
    while(m_lstReportBuffer.count()>=m_maxBufferCount){
        //qDebug()<<"clear buffer"<<m_lstReportBuffer.count()<<GetRef();
        m_lstReportBuffer.pop_front();
    }
    m_lstReportBuffer.append(re);
    //qDebug()<<"加入缓存:"<<GetRef()<<m_lstReportBuffer.count();
}

bool ReportHandler::SendReportIn(int reason,const QDateTime& tm)
{
    ReportEntry re;
    re.entryID = GetEntryID();
    re.timeStamp.m_type = "Btime6";
    re.timeStamp.m_value = tm;
    re.inc = m_includ->GetVarValue();
    re.isGI= (reason==TRIG_GI);

    QBitArray bitsInclude;
    int count=0;
    int nextStart=-1;
    bitsInclude.resize(m_lstVars.count());
    for(int i=m_startIndex;i<m_lstVars.count();i++){
        //qDebug()<<i;
        if(count==m_maxDataPerReport){
            nextStart=i;
            break;
        }
        else{
            bitsInclude.setBit(i,true);
            count++;
        }
    }
    re.inc.m_value=bitsInclude;
    QBitArray bitsReason;
    bitsReason.resize(6);
    bitsReason.fill(false);
    bitsReason.setBit(reason,true);
    MMSVarVal vreason;
    vreason.m_type="Bvstring6";
    vreason.m_value = bitsReason;

    for(int k=0;k<m_lstVars.count();k++){
        if(bitsInclude.testBit(k)){
            re.data.append(m_lstVars[k].val->GetVarValue());
            re.ref.append(m_lstVars[k].ref->GetVarValue());
            re.reason.append(vreason);
        }
    }
    m_SegmentationContinue->SetValue(nextStart!=-1);
    re.SegmentationContinue=m_SegmentationContinue->GetVarValue();
    re.SegmentationNum=m_SegmentationNum->GetVarValue();
    m_SegmentationNum->SetValue(m_SegmentationNum->GetValue().toUInt()+1);
    AddToBuffer(re);
    SendReport(re);
    if(nextStart==-1){
        return false;
    }
    m_startIndex=nextStart;
    //qDebug()<<m_startIndex;
    return true;
}

void ReportHandler::SendReport(const ReportEntry &re)
{
    if(!m_client){
        return;
    }
    //qDebug()<<"发送报告"<<GetRef();
    QList<MMSVarVal> list;
    list.append(m_RptID->GetVarValue());
    list.append(m_OptFlds->GetVarValue());
    QBitArray bitsOptFields = m_OptFlds->GetValue().toBitArray();
    if(bitsOptFields.testBit(OPTFLDS_SEQUENCE_NUMBER)){
        list.append(m_SqNum->GetVarValue());
    }
    if(bitsOptFields.testBit(OPTFLDS_TIMESTAMP)){
        list.append(re.timeStamp);
    }
    if(bitsOptFields.testBit(OPTFLDS_DATA_SET_NAME)){
        list.append(m_DatSet->GetVarValue());
    }
    if(bitsOptFields.testBit(OPTFLDS_BUFFER_OVERFLOW)){
        list.append(m_BufOverFlow->GetVarValue());
    }
    if(bitsOptFields.testBit(OPTFLDS_ENTRYID)){
        MMSVarVal ent;
        ent.m_type = "Ostring8";
        QByteArray ba;
        ba.resize(8);
        memcpy(ba.data(),&re.entryID,8);
        ent.m_value=ba;
        list.append(ent);
    }
    if(bitsOptFields.testBit(OPTFLDS_CONFREGV)){
        list.append(m_ConfRev->GetVarValue());
    }
    if(bitsOptFields.testBit(OPTFLDS_SEGMENTATION)){
        list.append(re.SegmentationNum);
        list.append(re.SegmentationContinue);
    }
    list.append(re.inc);
    if(bitsOptFields.testBit(OPTFLDS_DATA_REFERENCE)){
        list.append(re.ref);
    }
    list.append(re.data);
    if(bitsOptFields.testBit(OPTFLDS_REASON_FOR_INCLUSION)){
        list.append(re.reason);
    }
    P61850Server::Instance()
            ->SendReport(list,m_client);
    if(!re.SegmentationContinue.m_value.toBool()){
        UpdateSqNum();
    }
}

void ReportHandler::UpdateSqNum(bool reset)
{
    quint8 sq = m_SqNum->GetValue().toUInt();
    if(reset){
        sq=0;
    }
    else{
        sq++;
    }
    m_SqNum->SetValue(sq);
}

void ReportHandler::SendReport(int reason)
{
    QBitArray ops = m_TrgOps->GetValue().toBitArray();
    if(!ops.testBit(reason)){
        return;
    }
    SendChange();
    //qDebug()<<"发送完整性报告:"<<GetRef();
    if(m_lstVars.isEmpty()){
        qDebug()<<"m_lstVars.isEmpty()";
        return;
    }
    m_startIndex=0;
    UpdateEntryID();
    m_SegmentationContinue->SetValue(false);
    m_SegmentationNum->SetValue(0);
    QDateTime now=QDateTime::currentDateTime();
    while(SendReportIn(reason,now)){
        ;
    }
}

void ReportHandler::customEvent(QEvent *e)
{
    if(e->type() ==  EVENT_GI){
        m_gi_posted=false;
        SendReport(TRIG_GI);
        m_GI->SetValue(false);
    }
}
