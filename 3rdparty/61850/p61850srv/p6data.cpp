#if _MSC_VER >= 1600
#pragma execution_character_set("utf-8")
#endif

#include "p6data.h"
#include "p61850server.h"
#include <QtDebug>
#include "p6datahandler.h"
#include "p6dataset.h"
#include <QBitArray>
#include "p6ld.h"
#include "p61850handler.h"
#include <QDateTime>
#include "p6ln.h"
#include "p6fc.h"
#include "p6ied.h"
#include "toolapi.h"

P6Data::P6Data(QObject *parent):P6Model(parent)
{
    m_handler =0;
    m_isDA=false;
}

P6Data::~P6Data()
{
}


void P6Data::SetHandler(P6DataHandler *h, bool recursive)
{
    m_handler = h;
    if(recursive){
        foreach (QObject* ch, children()) {
            P6Data* m=qobject_cast<P6Data*>(ch);
            if(!m){
                continue;
            }
            m->SetHandler(h, recursive);
        }
    }
}

P6DataHandler* P6Data::GetHandler()
{
    return m_handler;
}

void P6Data::AddDataSet(P6DataSet *ds, int index)
{
    m_lstDataSet.append(qMakePair(ds,index));
}

QString P6Data::GetRefName()
{
    QString n;
    P6Model* pm = qobject_cast<P6Model*>(parent());
    if(pm){
        n+=pm->GetRefName();
    }
    n+="$";
    n+=GetName();
    return n;
}

P6Model * P6Data::CreateChild()
{
    return new P6Data(this);
}

QString P6Data::GetEnum()
{
    return m_enum;
}

void P6Data::SetEnum(const QString &e)
{
    m_enum=e;
}

void P6Data::SetType(const QString &type)
{
    P61850Handler* handler = P61850Handler::GetInstance();
    m_type = P61850Handler::GetInstance()->BTypeToTdl(type).toLower();
    if(m_type.isEmpty()){
        qWarning()<<"Error Type:"<< type;
    }
    SetDefaultValue();
}

void P6Data::SetTDL(const QString &type)
{
    m_type = type;
}

QVariant P6Data::GetValue()
{
    QObjectList chs = children();
    if(chs.isEmpty()){
        return m_value;
    }
    QVariantMap map;
    foreach (QObject* ch, chs) {
        P6Data* m=qobject_cast<P6Data*>(ch);
        if(!m){
            continue;
        }
        map[m->GetName()]= m->GetValue();
    }
    return map;
}

void P6Data::UpdateValue()
{
    QObjectList lst = children();
    if(lst.empty()){
        QVariant v=m_value;

		P61850Server* p61850server = dynamic_cast<P61850Server*>(MMSServer::Instance());
        if(p61850server && p61850server->UpdateValue(this,v))
		{
            m_value=v;
        }
    }
    foreach (QObject* o, lst) {
        P6Data* d = qobject_cast<P6Data*>(o);
        if(d){
            d->UpdateValue();
        }
    }
}

P6IED* P6Data::GetIED()
{
    return qobject_cast<P6IED*>(GetParent("P6IED"));
}

QString P6Data::GetIEDName()
{
    P6IED* ied=qobject_cast<P6IED*>(GetParent("P6IED"));
    if(ied){
        return ied->GetName();
    }
    return QString();
}

QString P6Data::GetFullRef()
{
    P6LD* ld = GetLD();
    if(!ld){
        return QString();
    }
    return ld->GetRefName()+"/"+GetRefName();
}

QString P6Data::GetRefInIed()
{
    P6LD* ld = GetLD();
    if(!ld){
        return QString();
    }
    return ld->GetName()+"/"+GetRefName();
}

QString P6Data::GetLDName()
{
    P6LD* ld = GetLD();
    if(!ld){
        return QString();
    }
    return ld->GetRefName();
}

QString P6Data::GetSAddr()
{
    return m_sAddr;
}

void P6Data::SetSAddr(const QString &sAddr)
{
    m_sAddr=sAddr;
}

QVariant P6Data::GetModel()
{
    QVariantMap map=P6Model::GetModel().toMap();
    QString type="DA";
    QObject* p= parent();
    if(p){
        if(p->inherits("P6FC")){
            type="DO";
        }
    }
    map["type"]=type;
    if(children().isEmpty()){
        map["obj"]=QVariant::fromValue((MMSData*)this);
    }
    return map;
}

void P6Data::SetDefaultValue()
{
    if(!children().isEmpty()){
        return;
    }
    if(m_type==QString("Utctime").toLower()){
        m_value=QDateTime::currentDateTime();
    }
    else if(m_type==QString("bstring2")){
        QBitArray ba(2,false);
        m_value=ba;
        //qDebug()<<"双点缺省值："<<GetFullRef()<<m_value;
    }
}

void P6Data::AddDataToList(QList<MMSData*>& list)
{
    QString name = GetName();
    //qDebug()<<name;

    if(name=="t" || name=="q"
            || name=="origin" || name=="ctlNum"
            || name=="transInd" ){
        return;
    }
    QObjectList lst= children();
    if(lst.isEmpty()){
        list.append(this);
        return;
    }
    foreach (QObject* o, lst) {
        P6Data* d=qobject_cast<P6Data*>(o);
        if(d){
            d->AddDataToList(list);
        }
    }
}

void P6Data::SetCDC(const QString& cdc)
{
    //qDebug()<<cdc << ":"<<GetLDName()<<"/"<<GetDataName();
    m_cdc=cdc;
    P6Data* pd = qobject_cast<P6Data*>(parent());
    if(pd){
        pd->SetCDC(cdc);
    }
}

void P6Data::SetDesc(const QString &desc)
{
    //qDebug()<<desc << ":"<<GetLDName()<<"/"<<GetDataName();
    m_desc=desc;
    //qDebug()<<GetDesc();
}

P6LN* P6Data::GetLN()
{
    return qobject_cast<P6LN*>(GetParent("P6LN"));
}

P6FC* P6Data::GetFC()
{
    return qobject_cast<P6FC*>(GetParent("P6FC"));
}

bool P6Data::IsDA()
{
    return m_isDA;
}

void P6Data::BecomeDa()
{
    m_isDA=true;
}

P6LD* P6Data::GetLD()
{
    return qobject_cast<P6LD*>(GetParent("P6LD"));
}

bool P6Data::IsEqual(const QVariant &v1, const QVariant &v2, int type)
{
    switch (type) {
    case QVariant::Invalid:
        return v1.toInt()==v2.toInt();
        break;
    case QVariant::Int:
    case QVariant::LongLong:
        return v1.toLongLong()==v2.toLongLong();
        break;
    case QVariant::Double:
    case QMetaType::Float:
        return qAbs(v1.toDouble()-v2.toDouble())<=1e-3;
        break;
    case QVariant::UInt:
    case QVariant::ULongLong:
        return v1.toULongLong()==v2.toULongLong();
        break;
    case QVariant::Bool:
        return v1.toBool()==v2.toBool();
        break;
    case QVariant::ByteArray:
        return v1.toByteArray()==v2.toByteArray();
        break;
    case QVariant::String:
        return v1.toString()==v2.toString();
        break;
    case QVariant::BitArray:
    {
        QBitArray b1=v1.toBitArray();
        QBitArray b2=v2.toBitArray();
        if(b1.size()<b2.size()){
            b1.resize(b2.size());
        }
        if(b2.size()<b1.size()){
            b2.resize(b1.size());
        }
        return b1==b2;
    }
        break;
    default:
        break;
    }
    return true;
}

void P6Data::MarkChange(int reason)
{
    //qDebug()<<"变化"<<reason;
    for(int i=0;i<m_lstDataSet.size();i++){
        P6DataSet* ds = m_lstDataSet[i].first;
        int index = m_lstDataSet[i].second;
        ds->MarkChange(index,reason);
    }
    P6Data* pd = qobject_cast<P6Data*>(parent());
    if(pd){
        pd->MarkChange(reason);
    }
}

void P6Data::SetName(const QString &name)
{
    P6Model::SetName(name);
    if(name=="mag"){
        SetDesc("幅值");
    }
    else if(name=="ang"){
        SetDesc("相角");
    }
    else if(name == "dirGeneral"){
        SetDesc("方向");
    }
    else if(name.startsWith("phs")){
        SetDesc(name.section("phs",1)+"相");
    }
    else if(name=="neut"){
        SetDesc("零序");
    }
    else if(name.startsWith("dirPhs")){
        SetDesc(name.section("dirPhs",1)+"相方向");
    }
    else if(name=="dirNeut"){
        SetDesc("零序方向");
    }
    else if(name=="origon$"){
        SetDesc("来源");
    }
}

QString P6Data::GetCDC()
{
    //qDebug()<<"mcdc"<<m_cdc;
    return m_cdc;
}

MMSData* P6Data::GetTimeData()
{
    P6Data* d=qobject_cast<P6Data*>(FindChild("t"));
    if(d){
        return d;
    }
    d=qobject_cast<P6Data*>(parent());

    if(d){
        return d->GetTimeData();
    }
    return 0;
}

MMSData* P6Data::GetQData()
{
    P6Data* d=qobject_cast<P6Data*>(FindChild("q"));
    if(d){
        return d;
    }
    d=qobject_cast<P6Data*>(parent());

    if(d){
        return d->GetQData();
    }
    return 0;
}

QString P6Data::GetDescIn()
{
    P6Data* pd = qobject_cast<P6Data*>(parent());
    QString desc_p;
    if(pd){
        desc_p=pd->GetDescIn();
    }
    //qDebug()<<desc_p<<m_desc;
    return desc_p+m_desc;
}

QString P6Data::GetDesc()
{
    P6IED* ied = qobject_cast<P6IED*>(GetParent("P6IED"));
    return ied->GetDesc()+"_"+GetDescIn();
}

void P6Data::SetValueIn(const QVariant &v, bool bReport)
{
    QVariant oldV = m_value;
    m_value = v;
    QObjectList chs = children();
    foreach (QObject* o, chs) {
        P6Data* m=qobject_cast<P6Data*>(o);
        if(!m){
            continue;
        }
        m->SetValueIn(v.toMap().value(m->GetName()),bReport);
    }
    if(chs.isEmpty() && bReport ){
        if(GetName()=="q"){
            if(!IsEqual(oldV,m_value,m_value.type())){
                MarkChange(TRIG_QCHG);
            }
        }
        else if(GetName()!="t"){
            if(!IsEqual(oldV,m_value,m_value.type())){
                MarkChange(TRIG_DCHG);
            }
            else{
                MarkChange(TRIG_DUPD);
            }
        }
    }
}

void P6Data::SetValue(const QVariant &v, bool bReport)
{
    if(m_handler){
        if(!m_handler->SetValue(this,v)){
            return;
        }
    }
    QVariant oldV = m_value;
    m_value = v;
    QObjectList chs = children();
    foreach (QObject* o, chs) {
        P6Data* m=qobject_cast<P6Data*>(o);
        if(!m){
            continue;
        }
        m->SetValue(v.toMap().value(m->GetName()),bReport);
    }
    if(chs.isEmpty() && bReport ){
        if(GetName()=="q"){
            if(!IsEqual(oldV,m_value,m_value.type())){
                MarkChange(TRIG_QCHG);
            }
        }
        else if(GetName()!="t"){
            if(!IsEqual(oldV,m_value,m_value.type())){
                MarkChange(TRIG_DCHG);
            }
            else{
                MarkChange(TRIG_DUPD);
            }
        }
    }
}

int P6Data::WriteValue(const QVariant &v, void *clientID)
{
    qDebug() << "\n";
    DEBUG_MARK_POS;
    qDebug() << "P6Data::WriteValue 写值" << GetRefName() << v;
    P6FC* fc=GetFC();
    if(!fc){
		DEBUG_MARK_POS;
        qDebug()<<"无fc";
        return MMS_OBJ_ACCESS_DENIED;
    }
    QString fcName=fc->GetName();
    if(fcName=="ST" || fcName=="MX" || fcName=="SG" || fcName=="DC" || fcName=="CF" ){
        qDebug()<<"功能约束不允许写:"<<fcName;
        return MMS_OBJ_ACCESS_DENIED;
    }
    bool update=true;
    if(clientID){
        if(m_handler){
            DEBUG_MARK_POS;
            int ret = m_handler->WriteValue(this,v,clientID,update);
            if(ret!=MMS_DA_OK){
				DEBUG_MARK_POS;
                qDebug()<<"处理器返回失败:"<<ret;
                return ret;
            }
        }
        else{
            DEBUG_MARK_POS;
                P61850Server* p61850server = dynamic_cast<P61850Server*>(MMSServer::Instance());
                if (p61850server)
                {
                        int ret = p61850server->WriteValue(this, update, v);
                        if (ret != MMS_DA_OK) {
                                DEBUG_MARK_POS;
                                qDebug() << "应用返回失败:" << ret;
                                return ret;
                        }
                }
        }
    }
    if(update){
        m_value =v;
        //qDebug()<<m_value;
    }
    QObjectList chs = children();

    foreach (QObject* o, chs) {
        P6Data* m=qobject_cast<P6Data*>(o);
        if(!m){
            continue;
        }
        int ret = m->WriteValue(v.toMap().value(m->GetName()),clientID );
        if( ret!=MMS_DA_OK ){
            qDebug()<<"子对象返回失败:"<<m->GetName()<<v.toMap().value(m->GetName());
            return ret;
        }
    }
    return MMS_DA_OK;
}

QString P6Data::GetDataName()
{
    return GetRefName();
}

QString P6Data::GetType()
{
    QString tp = m_type;
    QObjectList chs = children();
    if(chs.isEmpty()){
        return tp;
    }
    tp="{";
    bool first=true;
    foreach (QObject* ch, chs) {
        P6Data* m=qobject_cast<P6Data*>(ch);
        if(!m){
            continue;
        }
        if(first){
            first=false;
        }
        else{
            tp+=",";
        }
        tp+="(";
        tp+=m->GetName();
        tp+=")";
        tp+=m->GetType();
    }
    tp+="}";
    return tp;
}
