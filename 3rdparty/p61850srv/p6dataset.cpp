#if _MSC_VER >= 1600
#pragma execution_character_set("utf-8")
#endif

#include "p6dataset.h"
#include "p6ied.h"
#include "p61850server.h"
#include <QtDebug>
#include "reporthandler.h"
#include "p6ln.h"
#include <QCoreApplication>
#include "loghandler.h"

P6DataSet::P6DataSet(P6LN *ln)
{
    m_ln=ln;
}

QList<MMSData*> P6DataSet::GetVars()
{
    QList<MMSData*> list;
    foreach (P6Data* d, m_lstVars) {
        list.append(d);
    }
    return list;
}

void P6DataSet::MarkChange(int index,int reason)
{
    //qWarning()<<"P6DataSet::MarkChange"<<index<<reason;
    foreach (ReportHandler* h, m_lstReport) {
        h->MarkChange(index,reason);
    }
    foreach (LogHandler* h, m_lstLog) {
        h->MarkChange(index,reason);
    }
}

void P6DataSet::Load(QDomElement e)
{
    m_name = e.attribute("name");
    P6IED* ied =qobject_cast<P6IED*>(m_ln->GetParent("P6IED"));
    if(!ied){
        return;
    }
    int index=0;
    for(QDomElement evar = e.firstChildElement("FCDA");
        !evar.isNull();
        evar = evar.nextSiblingElement("FCDA")){
        QString ldInst =  evar.attribute("ldInst");
        QString prefix = evar.attribute("prefix");
        QString lnClass = evar.attribute("lnClass");
        QString lnInst= evar.attribute("lnInst");
        QString doName= evar.attribute("doName");
        QString daName= evar.attribute("daName");
        QString fc= evar.attribute("fc");
        QString refName = prefix+lnClass+lnInst+"$"+fc+"$"+doName;
        if(!daName.isEmpty()){
            refName+= "$"+daName;
        }
        refName.replace(".","$");
        P6Data* var = (P6Data*)P61850Server::Instance()
                ->FindData(ied->GetName()+ldInst,
                           refName);
        m_lstVars.append(var);
        if(var){
            var->AddDataSet(this,index);
        }
        else{
            qWarning()<<"data not found in dataset:"
                   <<ied->GetName()+ldInst+"/"+refName;
        }
        index++;
    }
}
