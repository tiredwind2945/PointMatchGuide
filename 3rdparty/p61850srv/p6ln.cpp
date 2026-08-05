#if _MSC_VER >= 1600
#pragma execution_character_set("utf-8")
#endif

#include "p6ln.h"
#include "p6ld.h"
#include <QtDebug>
#include <QBitArray>
#include "reporthandler.h"
#include "p61850server.h"
#include <QDateTime>
#include "controlhandler.h"
#include "loghandler.h"
#include "settinghandler.h"
#include "toolapi.h"

P6LN::P6LN(QObject *parent) :
    P6Data(parent)
{

}

P6LN::~P6LN()
{
    while(!m_lstDataSet.isEmpty()){
        delete m_lstDataSet.takeFirst();
    }
}

//2.加载对象的属性
void P6LN::AddDA(QDomElement e, const QString &cdc, const QString &parentName, const QString &fc)
{
    QString name = e.attribute("name");//属性名称
    if(!parentName.isEmpty()){
        name = parentName+"$"+name;//用父对象的名称和本对象名称$拼接
    }
    QString afc = fc;
    if(afc.isEmpty())
	{
		//如果没有指定功能约束则从属性读取
        afc = e.attribute("fc");
		//afc是一个数据对象的上一层级 LN$FC$DO$DA
		//fc=CO 会被解析为遥控点
    }
    QString bType = e.attribute("bType");//基本类型[枚举，结构，浮点，整数，布尔]
    QString type  = e.attribute("type"); //细分子类型
    P6Model* m = AddChild(afc+"$"+name); //会调用CreateChild虚函数,增加一个子对象,这个子对象层级会根据名称自动匹配
    P6Data* d = qobject_cast<P6Data*>(m);//一个DA对应着一个P6Data,P6Data继承自P6Mode和MMSData
    if(d){
        d->BecomeDa();//表示这是一个DA对象的标志
    }
    if(bType=="Struct"){//该属性是一个复杂的数据结构
        QDomElement dt = e.ownerDocument().documentElement()
                .firstChildElement("DataTypeTemplates");
        QDomElement dat ;
        for(dat = dt.firstChildElement("DAType");!dat.isNull();dat=dat.nextSiblingElement("DAType")){
            if(dat.attribute("id") == type){
                break;
            }
        }
        if(dat.isNull()){
            return;
        }
		/*复杂属性的拆解*/
        for(QDomElement eda = dat.firstChildElement("BDA");!eda.isNull();eda=eda.nextSiblingElement("BDA")){
            AddDA(eda,cdc,name,afc);//递归调用
        }
    }else //简单属性
	{
        if(d){
            //qDebug()<<"cdc:"<<cdc;
            d->SetCDC(cdc);
            d->SetType(bType);
            if(bType=="Enum"){
                d->SetEnum(type);
            }
            QDomElement val=e.firstChildElement("Val").toElement();
            if(!val.isNull()){
                QString s=val.text();
                if(d->GetEnum().isEmpty()){
                    if(d->GetType()==QString("bstring2")){
                        QBitArray ba(2);
                        for(int i=0;i<s.length() && i<2 ;i++){
                            ba.setBit(i,s.at(i)==QChar('1'));
                        }
                        d->SetValue(ba);
                    }
                    else{
                        d->SetValue(s);
                    }
                }
                else{
                    d->SetValue(EnumValue(s,d->GetEnum(),e.ownerDocument().firstChildElement("SCL")));
                }
            }
        }
    }
    if(afc=="SG"){
        AddDA(e,cdc,parentName,"SE");
    }
}

//1.加载逻辑节点包含的数据对象(数据对象之间可以嵌套)
void P6LN::AddDo(QDomElement e, const QString &parentName)
{
    QString name = e.attribute("name");
    if(!parentName.isEmpty()){
        name = parentName+"$"+name;
    }

	//DEBUG_MARK_POS;
	//qDebug() <<"DO name"<< name;

	//数据对象的类型ID
    QString type = e.attribute("type");
    QDomElement dt = e.ownerDocument().documentElement()
            .firstChildElement("DataTypeTemplates");
    QDomElement dot ;
    for(dot = dt.firstChildElement("DOType");!dot.isNull();dot=dot.nextSiblingElement("DOType")){
        if(dot.attribute("id") == type){
            break;
        }
    }
    if(dot.isNull()){
        return;
    }

	//找到了指定类型的数据对象
    QString cdc = dot.attribute("cdc");

    for(QDomElement edo = dot.firstChildElement("SDO");!edo.isNull();edo=edo.nextSiblingElement("SDO")){
        //数据对象嵌套数据对象SDO<sub data object>
		AddDo(edo,name);
    }


    for(QDomElement eda = dot.firstChildElement("DA");!eda.isNull();eda=eda.nextSiblingElement("DA")){
		//数据对象增加属性
		AddDA(eda,cdc,name);
    }
}

void P6LN::LoadDS(QDomElement e)
{
    //qDebug()<<GetRefName();
	/*数据集加载*/
    for(QDomElement eds = e.firstChildElement("DataSet");!eds.isNull();eds=eds.nextSiblingElement("DataSet")){
        P6DataSet* ds  = new P6DataSet(this);
        m_lstDataSet.append(ds);
        ds->Load(eds);
        //qDebug()<<ds->m_name;
    }

	/*报告控制块*/
    for(QDomElement eRpt = e.firstChildElement("ReportControl");!eRpt.isNull();eRpt=eRpt.nextSiblingElement("ReportControl")){
        LoadReport(eRpt);

    }
	/*日志控制块*/
    for(QDomElement eLog = e.firstChildElement("LogControl");!eLog.isNull();eLog=eLog.nextSiblingElement("LogControl")){
        LoadLog(eLog);

    }
	/*设置控制块*/
    QDomElement eSet = e.firstChildElement("SettingControl");
    if(!eSet.isNull()){
        LoadSetting(eSet);
    }

	//加载完一个数据集后相应的遥控要初始化一下
    InitControl();
}

void P6LN::SetDataValueFromDOI(QDomElement e, const QString parentName)
{
    QString name = e.attribute("name");
    if(!parentName.isEmpty()){
        name = parentName+"$"+name;
    }
	//当前数据对象包含的子对象,递归使用
    for(QDomElement sdi=e.firstChildElement("SDI");!sdi.isNull();sdi=sdi.nextSiblingElement("SDI")){
        SetDataValueFromDOI(sdi,name);
    }
    bool isdoi = e.tagName()=="DOI";
    for(QDomElement dai=e.firstChildElement("DAI");!dai.isNull();dai=dai.nextSiblingElement("DAI")){
        QString sAddr = dai.attribute("sAddr");
        QDomElement val = dai.firstChildElement("Val");
        QString daname = dai.attribute("name");
        QString daref = name+"$"+daname;
        QString text = val.text();
		//DEBUG_MARK_POS;
        //qDebug()<<daname<<":"<<text;
        foreach (QObject* o, children()) {
            P6FC* fc = qobject_cast<P6FC*>(o);
            //qDebug()<<fc->GetName();
            if(fc){
                P6Data* d  = qobject_cast<P6Data*>(fc->FindChild(daref));
                if(d){
                    if(!val.isNull()){
                        if(d->GetEnum().isEmpty()){
                            if(d->GetType()==QString("bstring2")){
                                QBitArray ba(2);
                                for(int i=0;i<text.length() && i<2 ;i++){
                                    ba.setBit(i,text.at(i)==QChar('1'));
                                }
                                d->SetValue(ba);
                            }
                            else{
                                d->SetValue(text);
                            }
                        }
                        else{
                            d->SetValue(EnumValue(text,d->GetEnum(), e.ownerDocument().firstChildElement("SCL")));
                        }
                    }
                    if(!sAddr.isEmpty()){
                        d->SetSAddr(sAddr);
                        P6LD* ld =d->GetLD();
                        if(ld){
                            ld->AddDataToMap(d);
                        }
                    }
                }
                if(isdoi && daname=="dU"){
                    P6Data* d  = qobject_cast<P6Data*>(fc->FindChild(name));
                    if(d){
                        d->SetDesc(text);
                    }
                }
            }
        }
    }
}

//0.加载逻辑节点
void P6LN::Load(QDomElement e)
{
    QString prefix = e.attribute("prefix"); //前缀可以为空
    QString lnClass = e.attribute("lnClass");//逻辑节点类型
    QString inst = e.attribute("inst");      //逻辑节点实例名
    QString lnType = e.attribute("lnType");  //逻辑节点类型子分类

	//逻辑节点命名规则
    SetName(prefix+lnClass+inst);

	//查找当前逻辑节点所用的节点类型
    QDomElement dt = e.ownerDocument().documentElement().firstChildElement("DataTypeTemplates");

    QDomElement lnt ;
    for(lnt = dt.firstChildElement("LNodeType");!lnt.isNull();lnt=lnt.nextSiblingElement("LNodeType")){
        if(lnt.attribute("id") == lnType){
            break;
        }
    }
    if(lnt.isNull()){
        return;
    }

	//根据节点类型实例化当前逻辑节点的数据对象DO<DataObject>
    for(QDomElement edo = lnt.firstChildElement("DO");!edo.isNull();edo=edo.nextSiblingElement("DO")){
        AddDo(edo);
    }

	//从数据对象实例直接加载对象
    for(QDomElement edoi = e.firstChildElement("DOI");!edoi.isNull();edoi=edoi.nextSiblingElement("DOI")){
        SetDataValueFromDOI(edoi,QString());
    }
}

QString P6LN::GetRefName()
{
    return GetName();
}

P6Model * P6LN::CreateChild()
{
    return new P6FC(this);
}

QList<P6DataSet*> P6LN::GetDSList()
{
    return m_lstDataSet;
}

void P6LN::LoadSetting(QDomElement e)
{

    SettingHandler* sh=new SettingHandler(P61850Server::Instance());
    sh->m_ln=this;
    P6Data* NumOfSG = qobject_cast<P6Data*>(AddChild("SP$SGCB$NumOfSG"));
    if(NumOfSG){
        NumOfSG->SetTDL("Ubyte");
        NumOfSG->SetValue(e.attribute("numOfSGs"),false);
    }
    sh->m_NumOfSG=NumOfSG;
    NumOfSG->SetHandler(sh);

    P6Data* ActSG = qobject_cast<P6Data*>(AddChild("SP$SGCB$ActSG"));
    if(ActSG){
        ActSG->SetTDL("Ubyte");
        ActSG->SetValue(e.attribute("actSG"),false);
    }
    sh->m_ActSG=ActSG;
    ActSG->SetHandler(sh);

    P6Data* EditSG = qobject_cast<P6Data*>(AddChild("SP$SGCB$EditSG"));
    if(EditSG){
        EditSG->SetTDL("Ubyte");
        EditSG->SetValue(e.attribute("actSG"),false);
    }
    sh->m_EditSG=EditSG;
    EditSG->SetHandler(sh);

    P6Data* CnfEdit = qobject_cast<P6Data*>(AddChild("SP$SGCB$CnfEdit"));
    if(CnfEdit){
        CnfEdit->SetTDL("Bool");
    }
    sh->m_CnfEdit=CnfEdit;
    CnfEdit->SetHandler(sh);

    P6Data* LActTm = qobject_cast<P6Data*>(AddChild("SP$SGCB$LActTm"));
    if(LActTm){
        LActTm->SetTDL("Utctime");
        LActTm->SetValue(QDateTime::currentDateTime(),false);
    }
    sh->m_LActTm=LActTm;
    LActTm->SetHandler(sh);

    sh->InitVars();
}

QVariant P6LN::GetModel()
{
    QVariantMap map=P6Model::GetModel().toMap();
    map["type"]="LN";
    QVariantList list=map.value("children").toList();
    foreach (P6DataSet* ds, m_lstDataSet) {
        QVariantMap dsMap;
        dsMap["name"]=ds->m_name;
        dsMap["type"]="DS";
        QVariantList fcda;
        foreach (P6Data* da, ds->m_lstVars) {
            QVariantMap fcdamap=da->GetModel().toMap();
            fcdamap["name"]=da->GetLDName()+"/"+da->GetDataName();
            fcda.append(fcdamap);
        }
        dsMap["children"]=fcda;
        list.append(dsMap);
    }
    map["children"]=list;
    return map;
}

void P6LN::InitControl()
{
    QList<P6FC*> fcs;
    P6FC* fc = qobject_cast<P6FC*>(FindChild("CO"));//遥控
    if(fc){
        fcs.append(fc);
    }
    fc = qobject_cast<P6FC*>(FindChild("SP"));//参数设置
    if(fc){
        fcs.append(fc);
    }
    foreach (fc, fcs) {
        foreach (QObject* o, fc->children()) {
            P6Data* co = qobject_cast<P6Data*>(o);
            if(!co){
                continue;
            }
            QString ref = co->GetRefName().section("$",2);
            ref.prepend("CF$");
            ref+="$ctlModel";
            //qDebug()<<ref;
            P6Data* ctlModel = qobject_cast<P6Data*>(FindChild(ref));
            //qDebug()<<ctlModel;
			//0.不可控,只能读状态
			//1.直控无选择
			//2.带选择遥控
			//3.加强安全直控
			//4.加强安全带选择遥控
            int nctlModel=4;
            if(ctlModel){
                nctlModel=ctlModel->GetValue().toInt();
            }
	
			//DEBUG_MARK_POS;
			//qDebug() << co->GetDesc() << ref << " nctlModel="<< nctlModel;//普通遥控
			
            P6Data* SBOw = qobject_cast<P6Data*>(co->FindChild("SBOw"));//选择
            P6Data* Oper = qobject_cast<P6Data*>(co->FindChild("Oper"));//执行
            P6Data* Cancel = qobject_cast<P6Data*>(co->FindChild("Cancel"));//取消
            if(!Oper){
                continue;
            }
            if(nctlModel==4){
                if(!SBOw || !Cancel ){
                    continue;
                }
            }
            ControlHandler* ch = new ControlHandler(P61850Server::Instance());
            ch->m_Control = co;
            co->SetHandler(ch);
            ch->m_controlModal = nctlModel;

            ch->m_Oper =Oper;
            Oper->SetHandler(ch);
            if(SBOw){
                ch->m_SBOw = SBOw;
                SBOw->SetHandler(ch);
            }
            if(Cancel){
                ch->m_Cancel = Cancel;
                Cancel->SetHandler(ch);
            }
            ch->Init();
        }
    }
}

void P6LN::LoadLog(QDomElement e)
{
    QString name = e.attribute("name");
    QString datSet = e.attribute("datSet");
    uint intgPd = e.attribute("intgPd").toUInt();
    QString logName = e.attribute("logName");
    bool logEna = e.attribute("logEna")=="true";
    QDomElement eTrgOps = e.firstChildElement("TrgOps");
    QBitArray bitsTrgOps;
    bitsTrgOps.resize(6);
    bitsTrgOps.setBit(0,false);
    bitsTrgOps.setBit(1,eTrgOps.attribute("dchg")=="true");
    bitsTrgOps.setBit(2,eTrgOps.attribute("qchg")=="true");
    bitsTrgOps.setBit(3,eTrgOps.attribute("dupd")=="true");
    bitsTrgOps.setBit(4,eTrgOps.attribute("period")=="true");

    LogHandler *h =new LogHandler(P61850Server::Instance());

    QString logRef="LG$"+name;
    P6Data* log = qobject_cast<P6Data*>(AddChild(logRef));
    h->m_log=log;
    log->SetHandler(h);

    P6Data* dLogEna = qobject_cast<P6Data*>(log->AddChild("LogEna"));
    dLogEna->SetTDL("Bool");
    dLogEna->SetValue(logEna);
    dLogEna->SetHandler(h);
    h->m_LogEna=dLogEna;

    P6Data* dLogRef = qobject_cast<P6Data*>(log->AddChild("LogRef"));
    dLogRef->SetTDL("Vstring65");
    dLogRef->SetValue(GetLD()->GetRefName()+"/"+logName);
    dLogRef->SetHandler(h);
    h->m_LogRef=dLogRef;

    P6Data* dDatSet = qobject_cast<P6Data*>(log->AddChild("DatSet"));
    dDatSet->SetTDL("Vstring65");
    dDatSet->SetValue(GetLDName()+"/"+GetRefName()+"$"+datSet);
    dDatSet->SetHandler(h);
    h->m_DatSet=dDatSet;

    P6Data* dOldEntrTm = qobject_cast<P6Data*>(log->AddChild("OldEntrTm"));
    dOldEntrTm->SetTDL("Btime6");
    dOldEntrTm->SetHandler(h);
    h->m_OldEntrTm=dOldEntrTm;

    P6Data* dNewEntrTm = qobject_cast<P6Data*>(log->AddChild("NewEntrTm"));
    dNewEntrTm->SetTDL("Btime6");
    dNewEntrTm->SetHandler(h);
    h->m_NewEntrTm=dNewEntrTm;

    P6Data* dOldEnt = qobject_cast<P6Data*>(log->AddChild("OldEnt"));
    dOldEnt->SetTDL("Ostring8");
    dOldEnt->SetHandler(h);
    h->m_OldEnt=dOldEnt;

    P6Data* dNewEnt = qobject_cast<P6Data*>(log->AddChild("NewEnt"));
    dNewEnt->SetTDL("Ostring8");
    dNewEnt->SetHandler(h);
    h->m_NewEnt=dNewEnt;

    P6Data* dTrgOps = qobject_cast<P6Data*>(log->AddChild("TrgOps"));
    dTrgOps->SetTDL("Bvstring6");
    dTrgOps->SetValue(bitsTrgOps);
    dTrgOps->SetHandler(h);
    h->m_TrgOps=dTrgOps;

    P6Data* dIntgPd = qobject_cast<P6Data*>(log->AddChild("IntgPd"));
    dIntgPd->SetTDL("Ulong");
    dIntgPd->SetValue(intgPd);
    dIntgPd->SetHandler(h);
    h->m_IntgPd=dIntgPd;

    h->Init();
}

//根据枚举字符串读取枚举
int P6LN::EnumValue(const QString &s, const QString &e, QDomElement scl)
{
    bool ok;
    int i=s.toInt(&ok);
    if(ok){
        return i;
    }
    QDomElement dt=scl.firstChildElement("DataTypeTemplates");
    if(dt.isNull()){
        return i;
    }
    for(QDomElement ee=dt.firstChildElement("EnumType");!ee.isNull();ee=ee.nextSiblingElement("EnumType"))
	{
		//扫描所有的枚举类型，根据Id找到该枚举类
        if(ee.attribute("id")==e)
		{
            for(QDomElement ev=ee.firstChildElement("EnumVal");!ev.isNull();ev=ev.nextSiblingElement("EnumVal"))
			{
				//扫描该枚举的枚举项，找到字符串对应枚举项数值
                if(ev.text()==s)
				{
                    return ev.attribute("ord").toInt();
                }
            }
        }
    }
    return i;
}

//加载报告控制块
void P6LN::LoadReport(QDomElement e)
{
    QString name = e.attribute("name");
    QString rptID = e.attribute("rptID");
    bool buffered = e.attribute("buffered")=="true";
    QString datSet = e.attribute("datSet");
    uint intgPd = e.attribute("intgPd").toUInt();
    uint confRev = e.attribute("confRev").toUInt();
    QDomElement eTrgOps = e.firstChildElement("TrgOps");
    QBitArray bitsTrgOps;
    bitsTrgOps.resize(6);
    bitsTrgOps.setBit(0,false);
    bitsTrgOps.setBit(1,eTrgOps.attribute("dchg")=="true");//变化上送
    bitsTrgOps.setBit(2,eTrgOps.attribute("qchg")=="true");
    bitsTrgOps.setBit(3,eTrgOps.attribute("dupd")=="true");
    bitsTrgOps.setBit(4,eTrgOps.attribute("period")=="true");//周期上送
    bitsTrgOps.setBit(5,true);

    QDomElement eOptFields= e.firstChildElement("OptFields");
    QBitArray bitsOptFields;
    bitsOptFields.resize(10);
    bitsOptFields.fill(false);
    bitsOptFields.setBit(0,false);
    bitsOptFields.setBit(1,eOptFields.attribute("seqNum")=="true");//序号
    bitsOptFields.setBit(2,eOptFields.attribute("timeStamp")=="true");//时间
    bitsOptFields.setBit(3,eOptFields.attribute("dataSet")=="true");//数据集
    bitsOptFields.setBit(4,eOptFields.attribute("reasonCode")=="true");//原因
    bitsOptFields.setBit(5,eOptFields.attribute("dataRef")=="true");//数据引用
    if(buffered){
        bitsOptFields.setBit(6,eOptFields.attribute("bufOvfl")=="true");
        bitsOptFields.setBit(7,eOptFields.attribute("entryID")=="true");
    }
    bitsOptFields.setBit(8,eOptFields.attribute("configRef")=="true");
    bitsOptFields.setBit(9,eOptFields.attribute("segmentation")=="true");

    P6LD* ld = qobject_cast<P6LD*>(parent());
    datSet = ld->GetRefName()+"/"+GetName()+"$"+datSet;

    QDomElement eRptEnabled = e.firstChildElement("RptEnabled");

    if(!eRptEnabled.isNull()){
        int max = eRptEnabled.attribute("max").toUInt();
        QString fc = buffered?"BR":"RP";

		DEBUG_MARK_POS;
		qDebug() << "实例化报告控制块: max=" << max;
        for(int i=0;i<=max;i++){
            QString rptName;
            if(i==0){
                rptName = fc+"$"+name;
            }
            else{
                rptName = fc+"$"+name+QString("%1").arg(i,2,10,QChar('0'));
            }
			//DEBUG_MARK_POS;
			//qDebug() << "实例化报告控制块:"<< rptName;
            P6Data* rpt = qobject_cast<P6Data*>(AddChild(rptName));
            ReportHandler* rp_handler = new ReportHandler(P61850Server::Instance());
            rp_handler->m_name = rptName;
            rp_handler->m_buffered = buffered;
            rpt->SetHandler(rp_handler);
            rp_handler->m_report = rpt;

            P6Data* dRptID = qobject_cast<P6Data*>(rpt->AddChild("RptID"));
            dRptID->SetTDL("Vstring65");
            if(rptID.isEmpty() || rptID.toLower()=="null" ){
                QString ldName = ld->GetRefName();
                rptID = ldName+"/"+GetName()+"."+name;
            }
            else{
                int pos=rptID.indexOf("/");
                if(pos<0){
                    rptID=ld->GetRefName()+"/"+rptID;
                }
                else{
                    rptID=ld->GetRefName()+rptID.mid(pos);
                }
            }
            //rptID="NULL";

            dRptID->SetValue(rptID);
            dRptID->SetHandler(rp_handler);
            rp_handler->m_RptID=dRptID;

            P6Data* dRptEna = qobject_cast<P6Data*>(rpt->AddChild("RptEna"));
            dRptEna->SetTDL("Bool");
            dRptEna->SetValue(false);
            dRptEna->SetHandler(rp_handler);
            rp_handler->m_RptEna=dRptEna;

            if(!buffered){
                P6Data* dResv= qobject_cast<P6Data*>(rpt->AddChild("Resv"));
                dResv->SetTDL("Bool");
                dResv->SetHandler(rp_handler);
                rp_handler->m_Resv=dResv;
            }

            P6Data* dDatSet= qobject_cast<P6Data*>(rpt->AddChild("DatSet"));
            dDatSet->SetTDL("Vstring65");
            dDatSet->SetValue(datSet);
            dDatSet->SetHandler(rp_handler);
            rp_handler->m_DatSet=dDatSet;

            P6Data* dConfRev= qobject_cast<P6Data*>(rpt->AddChild("ConfRev"));
            dConfRev->SetTDL("Ulong");
            dConfRev->SetValue(confRev);
            dConfRev->SetHandler(rp_handler);
            rp_handler->m_ConfRev=dConfRev;

            P6Data* dOptFlds = qobject_cast<P6Data*>(rpt->AddChild("OptFlds"));
            dOptFlds->SetTDL("BVstring10");
            dOptFlds->SetValue(bitsOptFields);
            dOptFlds->SetHandler(rp_handler);
            rp_handler->m_OptFlds=dOptFlds;

            P6Data* dBufTm= qobject_cast<P6Data*>(rpt->AddChild("BufTm"));
            dBufTm->SetTDL("Ulong");
            dBufTm->SetValue(0);
            dBufTm->SetHandler(rp_handler);
            rp_handler->m_BufTm=dBufTm;

            P6Data* dSqNum = qobject_cast<P6Data*>(rpt->AddChild("SqNum"));
            dSqNum->SetTDL("Ubyte");
            dSqNum->SetHandler(rp_handler);
            rp_handler->m_SqNum=dSqNum;

            P6Data* dTrgOps = qobject_cast<P6Data*>(rpt->AddChild("TrgOps"));
            dTrgOps->SetTDL("Bvstring6");
            dTrgOps->SetValue(bitsTrgOps);
            dTrgOps->SetHandler(rp_handler);
            rp_handler->m_TrgOps=dTrgOps;

            P6Data* dIntgPd = qobject_cast<P6Data*>(rpt->AddChild("IntgPd"));
            dIntgPd->SetTDL("Ulong");
            dIntgPd->SetValue(intgPd);
            dIntgPd->SetHandler(rp_handler);
            rp_handler->m_IntgPd=dIntgPd;

            P6Data* dGI = qobject_cast<P6Data*>(rpt->AddChild("GI"));
            dGI->SetTDL("Bool");
            dGI->SetValue(false);
            dGI->SetHandler(rp_handler);
            rp_handler->m_GI=dGI;


            if(buffered){
                P6Data* dPurgeBuf = qobject_cast<P6Data*>(rpt->AddChild("PurgeBuf"));
                dPurgeBuf->SetTDL("Bool");
                dPurgeBuf->SetHandler(rp_handler);
                rp_handler->m_PurgeBuf=dPurgeBuf;
            }

            if(buffered){
                P6Data* dEntryID = qobject_cast<P6Data*>(rpt->AddChild("EntryID"));
                dEntryID->SetTDL("Ostring8");
                QByteArray ba;
                ba.resize(8);
                memset(ba.data(),0,ba.size());
                dEntryID->SetValue(ba);
                dEntryID->SetHandler(rp_handler);
                rp_handler->m_EntryID=dEntryID;
            }

            if(buffered){
                P6Data* dTimeofEntry = qobject_cast<P6Data*>(rpt->AddChild("TimeofEntry"));
                dTimeofEntry->SetTDL("Btime6");
                dTimeofEntry->SetHandler(rp_handler);
                rp_handler->m_TimeofEntry=dTimeofEntry;
            }
            rp_handler->InitVars();
        }
    }
}
