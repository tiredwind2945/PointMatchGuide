#if _MSC_VER >= 1600
#pragma execution_character_set("utf-8")
#endif

#include "loghandler.h"
#include "p6ln.h"
#include "p6ld.h"
#include <QtDebug>
#include <QBitArray>
#include "p61850server.h"
#include "logthread.h"
#include "p61850handler.h"
#include "toolapi.h"
#include <QEventLoop>

LogHandler::LogHandler(QObject *parent) :
    P6DataHandler(parent)
{
    m_log=0;
    m_LogEna=0;
    m_LogRef=0;
    m_DatSet=0;

    m_OldEntrTm=0;
    m_NewEntrTm=0;

    m_OldEnt=0;
    m_NewEnt=0;

    m_TrgOps=0;
    m_IntgPd=0;

    m_ds=0;

    connect(this,
            SIGNAL(AddLog(QString,QDateTime,QString,QByteArray,QByteArray)),
            LogThread::GetInstance(),
            SLOT(AddLog(QString,QDateTime,QString,QByteArray,QByteArray))
            );

    connect(this,
            SIGNAL(StartQuery(QVariantMap,void*)),
            LogThread::GetInstance(),
            SLOT(StartQuery(QVariantMap,void*))
            );

    connect(LogThread::GetInstance(),
            SIGNAL(EndQuery(QVariantMap,void*)),
            this,
            SLOT(EndQuery(QVariantMap,void*))
            );
}

LogHandler::~LogHandler()
{
}

QVariantMap LogHandler::Query(const QVariantMap &q)
{
    m_queryResult.clear();
    emit StartQuery(q,this);
    QEventLoop loop;
    m_eventLoop=&loop;
    loop.exec();
    QVariantMap result=m_queryResult;
    m_queryResult.clear();
    result["ds"]=m_DatSet->GetValue();
    return result;
}

void LogHandler::EndQuery(const QVariantMap &result, void *arg)
{
    if(arg==this){
        m_queryResult=result;
        m_eventLoop->quit();
    }
}


void LogHandler::Init()
{
    if(!m_log){
        return;
    }

    QString datSet = m_DatSet->GetValue().toString();
    datSet = datSet.section("$",-1);
    P6LN* ln = qobject_cast<P6LN*>(m_log->GetParent("P6LN"));
    if(!ln){
        return;
    }
    P6LD* ld = qobject_cast<P6LD*>(ln->parent());
    if(!ld){
        return;
    }
    P6DataSet * theDS=0;
    foreach (P6DataSet* ds, ln->GetDSList()) {
        //qWarning()<<datSet<<ds->m_name;
        if(ds->m_name == datSet){
            theDS=ds;
            break;
        }
    }
    if(!theDS){
        return;
    }
    theDS->m_lstLog.append(this);
    m_ds=theDS;

    foreach (P6Data* d, theDS->m_lstVars) {
        if(!d){
            m_lstVars.clear();
            return;
        }
        LOG_VAR_DATA vd;
        vd.reason = new P6Data(this);
        vd.reason->SetTDL("Bvstring6");
        QBitArray bits;
        bits.resize(6);
        vd.reason->SetValue(bits);
        vd.val = d;
        m_lstVars.append(vd);
    }

    QString logRef=m_LogRef->GetValue().toString();
    P61850Handler::GetInstance()
            ->m_mapLogHandler[logRef]=this;

    QVariantMap oldEntry=LogThread::GetInstance()
            ->GetOldEntry(m_LogRef->GetValue().toString());
    quint64 oldEntryID=oldEntry.value("id",0).toULongLong();
    QByteArray ba;
    ba.resize(8);
    memcpy(ba.data(),&oldEntryID,8);
    m_OldEnt->SetValue(ba);
    m_OldEntrTm->SetValue(oldEntry.value("time"));

    QVariantMap newEntry=LogThread::GetInstance()
            ->GetNewEntry(m_LogRef->GetValue().toString());
    quint64 newEntryID=newEntry.value("id",0).toULongLong();

    memcpy(ba.data(),&newEntryID,8);
    m_NewEnt->SetValue(ba);
    m_NewEntrTm->SetValue(newEntry.value("time"));
}

int LogHandler::WriteValue(P6Data *data, const QVariant &v, void *clientID, bool &update)
{
	DEBUG_MARK_POS;
    Q_UNUSED(clientID);
    qDebug()<<"Log Write"<<data->GetLDName()+"/"+data->GetDataName()<<v;
    if(m_LogEna->GetValue().toBool()){
        if(data==m_LogRef){
            return MMS_TEMP_UNAVAIL;
        }
        if(data==m_DatSet){
            return MMS_TEMP_UNAVAIL;
        }
        if(data==m_TrgOps){
            return MMS_TEMP_UNAVAIL;
        }
        if(data==m_IntgPd){
            return MMS_TEMP_UNAVAIL;
        }
    }
    else{
        if(data==m_LogRef){
            return MMS_OBJ_ACC_UNSUPPORTED;
        }
        if(data==m_DatSet){
            return MMS_OBJ_ACC_UNSUPPORTED;
        }
    }
    if(data==m_OldEnt){
        return MMS_OBJ_ACCESS_DENIED;
    }
    if(data==m_OldEntrTm){
        return MMS_OBJ_ACCESS_DENIED;
    }
    if(data==m_NewEnt){
        return MMS_OBJ_ACCESS_DENIED;
    }
    if(data==m_NewEntrTm){
        return MMS_OBJ_ACCESS_DENIED;
    }
    update=true;
    return MMS_DA_OK;
}

void LogHandler::MarkChange(int index, int reason)
{
    if(!m_LogEna){
        return;
    }
    if(!m_LogEna->GetValue().toBool()){
        qDebug()<<"Log not enabled:"<<m_log->GetLDName()+"/"+m_log->GetRefName();
        return;
    }
    if(m_lstVars.count()<=index){
        return;
    }
    QBitArray ops = m_TrgOps->GetValue().toBitArray();
    if(!ops.testBit(reason)){
        return;
    }
    LOG_VAR_DATA& vd=m_lstVars[index];
    QBitArray bits;
    bits.resize(6);
    bits.setBit(reason);
    vd.reason->SetValue(bits);
    QString ref = vd.val->GetLDName()+"/"+vd.val->GetRefName();
    int dataTypeID = P61850Server::Instance()->GetTypeID(vd.val->GetType());
    QByteArray dataLocal = P61850Server::Instance()
            ->SetValueToBuf(dataTypeID,vd.val->GetValue());

    QByteArray dataAsn1 = P61850Server::Instance()
            ->LocalDataToAsn1(dataTypeID,dataLocal);
    int reasonTypeID = P61850Server::Instance()
            ->GetTypeID(vd.reason->GetType());

    QByteArray reasonLocal = P61850Server::Instance()
            ->SetValueToBuf(reasonTypeID,vd.reason->GetValue());
    QByteArray reasonAsn1 = P61850Server::Instance()
            ->LocalDataToAsn1(reasonTypeID,reasonLocal);
    QDateTime dt=QDateTime::currentDateTime();

    P6Data* t = qobject_cast<P6Data*>( vd.val->FindChild("t") );
    if(t){
        dt=t->GetValue().toDateTime();
    }
    m_NewEntrTm->SetValue(dt);
    QByteArray ba = m_NewEnt->GetValue().toByteArray();
    quint64 id=0;
    if(ba.size()>=8){
        memcpy(&id,ba.data(),8);
    }
    else{
        ba.resize(8);
    }
    id++;
    memcpy(ba.data(),&id,8);
    m_NewEnt->SetValue(ba);
    //qWarning()<<"emit";
    emit AddLog(m_LogRef->GetValue().toString(),dt,ref,dataAsn1,reasonAsn1);
}
