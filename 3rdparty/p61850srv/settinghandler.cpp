#if _MSC_VER >= 1600
#pragma execution_character_set("utf-8")
#endif

#include "settinghandler.h"
#include "p6data.h"
#include "p6ln.h"
#include "p6ld.h"
#include <QtDebug>
#include <QSettings>
#include "p6ied.h"
#include <QDateTime>
#include <QVariant>
#include "p61850server.h"
#include "tool/toolapi.h"

//const QString SETTING_DIR="/p61850/setting";

SettingHandler::SettingHandler(QObject *parent) : P6DataHandler(parent)
{
    m_NumOfSG=0;
    m_ActSG=0;
    m_EditSG=0;
    m_CnfEdit=0;
    m_LActTm=0;
}

void SettingHandler::SelectActSG(bool write)
{
    int ActSG=m_ActSG->GetValue().toUInt();
    int num=m_NumOfSG->GetValue().toUInt();
    if(ActSG>0 && ActSG<=num){
        foreach (P6Data* d, m_lstSG) {
            QString ref=d->GetRefInIed();
            QVariant v=Load(QString::number(ActSG),ref);
            d->SetValueIn(v);
            if(write)
			{
				P61850Server* p61850server = dynamic_cast<P61850Server*>(MMSServer::Instance());
				if (p61850server)
				{
					p61850server->WriteSetting(d, v);
				}
            }
        }
    }
    Save("SGCB","ActSG",ActSG);
	P61850Server* p61850server = dynamic_cast<P61850Server*>(MMSServer::Instance());
	if (p61850server)
	{
		p61850server->WriteSettingDone();
	}
}

void SettingHandler::SelectEditSG()
{
    int EditSG=m_EditSG->GetValue().toUInt();
    int num=m_NumOfSG->GetValue().toUInt();
    qDebug()<<"SelectEditSG"<<EditSG<<num;
    if(EditSG>0 && EditSG<=num){
        foreach (P6Data* d, m_lstSE) {
            QString ref=d->GetRefInIed();
            ref.replace("$SE$","$SG$");
            //qDebug()<<EditSG<<ref;
            d->SetValue(Load(QString::number(EditSG),ref));
        }
    }
    Save("SGCB","EditSG",EditSG);
}

void SettingHandler::SavedEditSG()
{
    uint EditSG=m_EditSG->GetValue().toUInt();
    if(EditSG==0 || EditSG>m_NumOfSG->GetValue().toUInt()){
        return;
    }
    foreach (P6Data* d, m_lstSE) {
        QString ref=d->GetRefInIed();
        ref.replace("$SE$","$SG$");
        Save(QString::number(EditSG),ref,d->GetValue());
    }
    if(m_ActSG->GetValue()==EditSG){
        SelectActSG();
    }
}

bool SettingHandler::IsSG(P6Data* data)
{
    return data->GetRefName().contains("$SG$");
}

bool SettingHandler::IsSE(P6Data* data)
{
    return data->GetRefName().contains("$SE$");
}

QVariant SettingHandler::Load(const QString& group, const QString& name)
{
    QSettings s(SettingFile(group),QSettings::IniFormat);
    return s.value(name);
}

P6Data* SettingHandler::GetSE(P6Data* data)
{
    QString ref=data->GetRefName();
    ref.replace("$SG$","$SE$");
    return qobject_cast<P6Data*>(data->GetLD()->FindChild(ref));
}

QString SettingHandler::SettingFile(const QString &group)
{
    QString SETTING_DIR = MMSServer::getPathByRootDir("etc");
    //QString SETTING_DIR = QString("%1/etc").arg(QString::fromLocal8Bit(qgetenv(PLATFORM_ROOT)));

    return SETTING_DIR+"/"+m_ln->GetIED()->GetFileName()+"_"+group+".ini";
}

void SettingHandler::AddSetting(P6Data* d,bool edit)
{
    if(d->children().isEmpty()){
        if(edit){
            m_lstSE.append(d);
        }
        else{
            m_lstSG.append(d);
        }
        d->SetHandler(this);
        return;
    }
    foreach (QObject * c, d->children()) {
        P6Data* cd=qobject_cast<P6Data*>(c);
        if(cd){
            AddSetting(cd,edit);
        }
    }
}

void SettingHandler::Save(const QString &group, const QString &name, const QVariant &value)
{
    QVariant val=value;
    if(val.type()==QMetaType::Bool){
        val=val.toInt();
    }
    QSettings s(SettingFile(group),QSettings::IniFormat);
    s.setValue(name,val);
}

bool SettingHandler::SetValue(P6Data *data, const QVariant &v)
{
    if(!data->children().isEmpty()){
        return true;
    }
    if(!IsSG(data)){
        return true;
    }
    int num=m_NumOfSG->GetValue().toUInt();
    int EditSG=m_EditSG->GetValue().toInt();
    int ActSG=m_ActSG->GetValue().toInt();
    for(int i=1;i<=num;i++){
        QVariant ov=Load(QString("%1").arg(i),data->GetRefInIed());
        if(ov.isNull() || i==m_ActSG->GetValue().toInt()){
            Save(QString("%1").arg(i),data->GetRefInIed(),v);
        }
    }
    if(EditSG==ActSG){
        P6Data* se=GetSE(data);
        if(se){
            se->SetValue(v);
        }
    }
    //qDebug()<<"读取定值:"<<data->GetRefInIed()<<v;
    return true;
}

int SettingHandler::WriteValue(P6Data* data,const QVariant& v, void* clientID,bool& update)
{
	DEBUG_MARK_POS;
    Q_UNUSED(clientID)
    if(!data->children().isEmpty()){
        update=true;
        return MMS_DA_OK;
    }
    if(data==m_NumOfSG){
        update=false;
        return MMS_OBJ_ACCESS_DENIED;
    }
    if(data==m_EditSG){
        qDebug()<<"set EditSG"<<v;
        update=false;
        if(v.toUInt()>m_NumOfSG->GetValue().toUInt()){
            return MMS_OBJ_ATTR_INCONSISTENT;
        }
        m_EditSG->SetValue(v);
        SelectEditSG();
        return MMS_DA_OK;
    }
    if(data==m_ActSG){
        update=false;
        if(v.toUInt()==0 || v.toUInt()>m_NumOfSG->GetValue().toUInt()){
            return MMS_OBJ_ATTR_INCONSISTENT;
        }
        m_ActSG->SetValue(v);
        SelectActSG();
        QDateTime now=QDateTime::currentDateTime();
        m_LActTm->SetValue(now);
        Save("SGCB","LActTm",now);
        return MMS_DA_OK;
    }
    if(IsSG(data)){
        return MMS_OBJ_ACCESS_DENIED;
    }
    if(IsSE(data)){
        if(m_EditSG->GetValue().toUInt()==0){
            return MMS_OBJ_ACCESS_DENIED;
        }
        int index=m_lstSE.indexOf(data);
        if(index<0){
            return MMS_OBJ_ACCESS_DENIED;
        }
        QVariantMap cfg=m_lstCfg.at(index).toMap();
        qDebug()<<"write editsg:"<<cfg<<v;
        if(cfg.contains("minVal")){
            if(v.toDouble()< cfg.value("minVal").toDouble()){
                return MMS_OBJ_ATTR_INCONSISTENT;
            }
        }
        if(cfg.contains("maxVal")){
            if(v.toDouble() > cfg.value("maxVal").toDouble()){
                return MMS_OBJ_ATTR_INCONSISTENT;
            }
        }
        update=true;
        return MMS_DA_OK;
    }
    if(data==m_CnfEdit){
        qDebug()<<"ConfEdit"<<v;
        if(v.toBool()){
            SavedEditSG();
        }
        return MMS_DA_OK;
    }
    update=true;
    return MMS_OBJ_ACC_UNSUPPORTED;
}

QString SettingHandler::GetRef()
{
    return m_ln->GetRefInIed();
}

void SettingHandler::InitVars()
{
    uint num=m_NumOfSG->GetValue().toUInt();
    if(num==0){
        num=16;
        m_NumOfSG->SetValue(num);
    }
    QVariant vActSG=Load("SGCB","ActSG");
    if(vActSG.isNull()){
        vActSG=1;
        Save("SGCB","ActSG",vActSG);
    }
    m_ActSG->SetValue(vActSG);
    QVariant vEditSG=Load("SGCB","EditSG");
    if(vEditSG.isNull()){
        vEditSG=1;
        Save("SGCB","EditSG",vEditSG);
    }
    m_EditSG->SetValue(vEditSG);

    QVariant vLActTm=Load("SGCB","LActTm");
    if(vLActTm.isNull()){
        vLActTm=QDateTime(QDate(2000,1,1),QTime(0,0));
        Save("SGCB","LActTm",vLActTm);
    }
    m_LActTm->SetValue(vLActTm);

    qDebug()<<"NumOfSG："<<m_NumOfSG->GetValue()<<GetRef();
    qDebug()<<"ActSG:"<<m_ActSG->GetValue()<<GetRef();
    qDebug()<<"EditSG:"<<m_EditSG->GetValue()<<GetRef();

    foreach (P6DataSet* ds, m_ln->GetDSList()) {
        foreach (P6Data* d, ds->m_lstVars) {
            QString ref=d->GetRefName();
            P6Data* se=0;
            P6Data* sg=0;
            if(ref.contains("$SG$")){
                sg=d;
            }
            if(!sg){
                continue;
            }
            ref.replace("$SG$","$SE$");
            P6LD* ld=sg->GetLD();
            se=qobject_cast<P6Data*>(ld->FindChild(ref));
            if(!se){
                qDebug()<<"No SE"<<ref;
                continue;
            }
            AddSetting(se,true);
            AddSetting(sg,false);

            ref.replace("$SE$","$CF$");
            ref=ref.section("$",0,2);
            P6Data* cfg=qobject_cast<P6Data*>(ld->FindChild(ref));
            QVariant v;
            if(cfg){
                v=cfg->GetValue();
            }
            m_lstCfg.append(v);
            qDebug()<<se->GetRefInIed()<<sg->GetRefInIed()<<v;
        }
    }
    qDebug()<<"Setting Num："<<m_lstSE.size()<<GetRef();
    SelectEditSG();
    SelectActSG(false);
}
