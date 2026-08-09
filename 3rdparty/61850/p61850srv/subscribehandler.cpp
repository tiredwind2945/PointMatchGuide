#include "subscribehandler.h"
#include "comm/mmsdata.h"
#include "p6data.h"
#include "p6fc.h"
#include "p6ln.h"
#include "p6ld.h"
#include "toolapi.h"
#include <QDateTime>
#include <QtDebug>

#if _MSC_VER >= 1600
#pragma execution_character_set("utf-8")
#endif

SubscribeHandler::SubscribeHandler(P6Data *data, QObject *parent) : P6DataHandler(parent)
{
    m_value=0;
    m_q=0;
    m_t=0;

    m_subEna=0;
    m_subQ=0;
    m_subVal=0;
    m_subID=0;

    P6FC* fc=data->GetFC();
    if(!fc){
        qDebug()<<"no fc："<<data->GetRefInIed();
        return;
    }
    P6Data* dd=data;
    while(dd && dd->IsDA() ){
        dd= qobject_cast<P6Data*>(dd->parent());
    }
    if(!dd){
        qDebug()<<"no do"<<data->GetRefInIed();
        return;
    }
    foreach(QObject* o,dd->children()){
        P6Data* cho=qobject_cast<P6Data*>(o);
        if(!cho){
            continue;
        }
        QString name=cho->GetName();
        if(name=="t"){
            m_t=cho;
        }
        else if(name=="q"){
            m_q=cho;
        }else if(name=="setMag")
        {
            P6Data* setmag_f = qobject_cast<P6Data*>(cho->FindChild("f"));
            if(setmag_f)
            m_value= setmag_f;
        }
    }
    if(m_value){
        m_value->SetHandler(this,true);
    }

    if(m_q){
        m_q->SetHandler(this);
    }

    if(m_t){
        m_t->SetHandler(this);
    }
    QString ref=dd->GetRefName();
    P6LD* ld=fc->GetLD();
    ref.replace("$"+fc->GetName()+"$","$SV$");
    P6Data* sv= qobject_cast<P6Data*>(ld->FindChild(ref));
    if(!sv){
        //qDebug()<<"no sv"<<ref<<data->GetRefInIed();
        return;
    }

    foreach(QObject* o,sv->children()){
        P6Data* cho=qobject_cast<P6Data*>(o);
        if(!cho){
            continue;
        }
        QString name=cho->GetName();
        if(name=="subEna"){
            m_subEna=cho;
        }
        else if(name=="subID"){
            m_subID=cho;
        }
        else if(name=="subQ"){
            m_subQ=cho;
        }
        else{
            m_subVal=cho;
        }
    }

    if(m_subEna){
        m_subEna->SetHandler(this);
    }
    else{
        qDebug()<<"no subEna"<<data->GetRefInIed();
    }
    if(m_subID){
        m_subID->SetHandler(this);
    }
    else{
        qDebug()<<"no subID"<<data->GetRefInIed();
    }
    if(m_subQ){
        m_subQ->SetHandler(this);
    }
    else{
        qDebug()<<"no subQ"<<data->GetRefInIed();
    }
    if(m_subVal){
        m_subVal->SetHandler(this,true);
    }
    else{
        qDebug()<<"no subVal"<<data->GetRefInIed();
    }
    //qDebug()<<"sub init finish:"<<m_value->GetRefInIed();
}

int SubscribeHandler::WriteValue(P6Data* data,const QVariant& v, void* clientID,bool& update)
{
	DEBUG_MARK_POS;
    Q_UNUSED(clientID)
    qDebug()<<"sub"<<data->GetRefInIed()<<v;
    if(data==m_subEna && m_subEna->GetValue().toBool()!=v.toBool() ){
        if(v.toBool() ){
            qDebug()<<"sub enable:"<<data->GetRefInIed();
            if(m_t){
                m_t->SetValueIn(QDateTime::currentDateTime());
            }
            if(m_q && m_subQ){
                m_bakQ=m_q->GetValue().toBitArray();
                QBitArray bq=m_subQ->GetValue().toBitArray();
                if(bq.size()<13){
                    bq.resize(13);
                }
                bq.setBit(10,true);
                m_q->SetValueIn(bq,true);
                qDebug()<<"update q:"<<m_q->GetRefInIed()<<bq;
            }
            if(m_value && m_subVal){
                m_bakValue=m_value->GetValue();
                m_value->SetValueIn(m_subVal->GetValue(),true);
                qDebug()<<"update value:"<<m_value->GetRefInIed()<<m_subVal->GetValue();
            }       
        }
        else{
            qDebug()<<"sub disable:"<<data->GetRefInIed();
            if(m_t){
                m_t->SetValueIn(QDateTime::currentDateTime());
            }
            if(m_q){
                m_q->SetValueIn(m_bakQ,true);
                qDebug()<<"update q"<<m_q->GetRefInIed()<<m_bakQ;
            }
            if(m_value){
                m_value->SetValueIn(m_bakValue,true);
                qDebug()<<"update value"<<m_value->GetRefInIed()<<m_bakValue;
            }
        }
    }
    else if(data==m_subQ){
        qDebug()<<"sub Q:"<<data->GetRefInIed();
        if(m_subEna->GetValue().toBool()){
            if(m_t){
                m_t->SetValueIn(QDateTime::currentDateTime());
            }
            if(m_q && m_subQ){
                QBitArray bq=v.toBitArray();
                if(bq.size()<13){
                    bq.resize(13);
                }
                bq.setBit(10,true);
                m_q->SetValueIn(bq,true);
                qDebug()<<"sub q:"<<m_q->GetRefInIed()<<bq;
            }
        }
    }
    else if(data==m_subID){
        qDebug()<<"sub ID:"<<v<<data->GetRefInIed();
    }
    else{
        qDebug()<<"sub value"<<data->GetRefInIed()<<v;
        if(m_subEna && m_subEna->GetValue().toBool()){
            if(m_value && m_subVal){
                if(m_t){
                    m_t->SetValueIn(QDateTime::currentDateTime());
                }
                QString ref=data->GetRefName();
                QString subDoRef=m_subVal->GetRefName();
                if(ref.startsWith(subDoRef)){
                    ref.remove(0,subDoRef.length());
                    P6Data* da;
                    if(ref.isEmpty()){
                        da=m_value;
                    }
                    else{
                        ref.remove(0,1);
                        da=qobject_cast<P6Data*>(m_value->FindChild(ref));
                    }
                    if(da){
                        da->SetValueIn(v,true);
                        qDebug()<<"update value"<<da->GetRefInIed()<<v;
                    }
                    else{
                        qDebug()<<"no da"<<ref<<m_value->GetRefInIed();
                    }
                }
            }
        }else if (m_value)
        {
            QString ref = data->GetRefName();
            m_value->SetValueIn(v, true);
            qDebug() << "update value" << m_value->GetRefInIed() << v;           
        }
    }
    update=true;
    return MMS_DA_OK;
}

QVariant SubscribeHandler::UpdatedValue(const QVariant& from, const QStringList& names, const QVariant& v)
{
    if(names.isEmpty()){
        return v;
    }
    QVariantMap map=from.toMap();
    QString name=names.at(0);
    map[name]=UpdatedValue( map.value(name), names.mid(1),v);
    return map;
}

bool SubscribeHandler::SetValue(P6Data *data, const QVariant &v)
{
    if(m_subEna && m_subEna->GetValue().toBool()){
        if(data==m_t){
            m_backT=v;
        }
        else if(data==m_q){
            m_bakQ=v.toBitArray();
        }
        else{
            if(m_value){
                QString ref=data->GetRefName();
                QString doRef=m_value->GetRefName();
                if(!ref.startsWith(doRef)){
                    return true;
                }
                ref.remove(0,doRef.length());
                QStringList names=ref.split("$",QString::SkipEmptyParts);
                m_bakValue=UpdatedValue(m_bakValue,names,v);
            }
        }
        return false;
    }
    return true;
}
