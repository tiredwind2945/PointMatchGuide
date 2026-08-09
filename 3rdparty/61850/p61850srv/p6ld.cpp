#if _MSC_VER >= 1600
#pragma execution_character_set("utf-8")
#endif

#include "p6ld.h"
#include "p6ied.h"
#include "p6ln.h"
#include <QStringList>
#include <QCoreApplication>

P6LD::P6LD(P6IED *parent) :
    P6Model(parent)
{

}

void P6LD::LoadDS(QDomElement e)
{
    QDomElement eln= e.firstChildElement("LN0");
    P6LN* ln0 = qobject_cast<P6LN*>(FindChild("LLN0"));
    if(ln0){
        ln0->LoadDS(eln);
    }

    for(eln = e.firstChildElement("LN");!eln.isNull();eln=eln.nextSiblingElement("LN")){

        QString prefix = eln.attribute("prefix");
        QString lnClass = eln.attribute("lnClass");
        QString inst = eln.attribute("inst");
        QString name = prefix+lnClass+inst;

        P6LN* ln = qobject_cast<P6LN*>(FindChild(name));
        if(ln){
            ln->LoadDS(eln);
        }
    }
}

void P6LD::Load(QDomElement e)
{
	//设置逻辑设备的名称为实例名称
    SetName(  e.attribute("inst") );
	//查找当前逻辑设备的基本逻辑节点(LN0)
    QDomElement eln= e.firstChildElement("LN0");
    P6LN* ln0 = new P6LN(this);
    ln0->Load(eln);

	//查找当前逻辑设备的其他逻辑节点(LN)
    for(eln = e.firstChildElement("LN");!eln.isNull();eln=eln.nextSiblingElement("LN")){
        P6LN* ln = new P6LN(this);
        ln->Load(eln);
    }
}

void P6LD::AddDataToMap(MMSData *data)
{
    QString sAddr = data->GetSAddr();
    m_mapSAddrToDatas[sAddr].insert(data);
}

P6DataSet* P6LD::FindDataSet(const QString& ref)
{
    QString lnName = ref.section("$",0,0);
    QString dsName = ref.section("$",1);
    P6LN* ln = qobject_cast<P6LN*>(FindChild(lnName));
    if(!ln){
        return 0;
    }
    foreach (P6DataSet* ds, ln->GetDSList()) {
        if(ds->m_name == dsName){
            return ds;
        }
    }
    return 0;
}

QVariant P6LD::GetModel()
{
    QVariantMap map=P6Model::GetModel().toMap();
    map["type"]="LD";
    return map;
}

QStringList P6LD::GetDSNameList(bool &more, bool after, int max, const QString &afterName)
{
    more=false;
    QStringList sl;
    foreach (QObject* o, children()) {
        P6LN* ln = qobject_cast<P6LN*>(o);
        if(!ln){
            continue;
        }
        foreach (P6DataSet* ds, ln->GetDSList()) {
            QString name = ln->GetRefName()+"$"+ds->m_name;
            if(after){
                if(name==afterName){
                    after=false;
                }
            }
            else{
                if(max<=0){
                    more=true;
                    return sl;
                }
                max--;
                sl+=name;
            }
        }
    }
    return sl;
}

QString P6LD::GetRefName()
{
    P6IED* ied = qobject_cast<P6IED*>(parent());
    QString n;
    if(ied){
        n+=ied->GetName();
    }
    n+=GetName();
    return n;
}
