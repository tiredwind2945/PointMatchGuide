#if _MSC_VER >= 1600
#pragma execution_character_set("utf-8")
#endif

#include "p6ied.h"
#include "p6ld.h"
#include <QHostAddress>
#include "p61850server.h"
#include "p61850handler.h"
#include <QFile>
#include <QTextStream>
#include <QTextCodec>
#include <QStringList>
#include "tool/toolapi.h"

P6IED::P6IED(QObject *parent) :
    P6Model(parent)
{
}

QString P6IED::GetDesc()
{
    return m_desc;
}

void P6IED::SetFileName(const QString& name)
{
    m_fileName=name;
}

QString P6IED::GetFileName()
{
    return m_fileName;
}

QVariant P6IED::GetModel()
{
    QVariantMap map=P6Model::GetModel().toMap();
    map["type"]="IED";
    return map;
}

QString P6IED::GetIP()
{
    QStringList ips;
    foreach (quint32 ip, m_setIP) {
        QHostAddress a;
        a.setAddress(ip);
        ips+=a.toString();
    }
    return ips.join(",");
}

void P6IED::Load(QDomElement eied)
{
    P61850Handler::GetInstance()->m_lstIED.append(this);
    if(GetName().isEmpty()){
        SetName( eied.attribute("name"));
    }
    m_desc=eied.attribute("desc");
    QDomElement eserver = eied.firstChildElement("AccessPoint").firstChildElement("Server");

    for(QDomElement eld = eserver.firstChildElement("LDevice");
        !eld.isNull();eld=eld.nextSiblingElement("LDevice")){
        P6LD* pld = new P6LD(this);
        pld->Load(eld);
        P61850Handler::GetInstance()->AddLD(pld);
    }

    for(QDomElement eld = eserver.firstChildElement("LDevice");
        !eld.isNull();eld=eld.nextSiblingElement("LDevice"))
    {
        QString ldInst = eld.attribute("inst");
        P6LD* pld = qobject_cast<P6LD*>(FindChild(ldInst));
        if(pld)
        {
            pld->LoadDS(eld);
        }
    }

    QDomElement ecommu = eied.ownerDocument().documentElement()
            .firstChildElement("Communication");
    int i=1;
    for(QDomElement esn=ecommu.firstChildElement("SubNetwork");
        !esn.isNull();esn=esn.nextSiblingElement("SubNetwork")){
        for(QDomElement eap = esn.firstChildElement("ConnectedAP");
            !eap.isNull();eap=eap.nextSiblingElement("ConnectedAP")){
            if(eap.attribute("iedName")!=GetName()){
                continue;
            }
            QDomElement eaddr = eap.firstChildElement("Address");
            for(QDomElement ep=eaddr.firstChildElement("P");
                !ep.isNull();
                ep=ep.nextSiblingElement("P")){
                if(ep.attribute("type")!="IP"){
                    continue;
                }
                QString ip = ep.text();
                //qDebug()<<ip;

                QString addFile = MMSServer::getPathByRootDir("dat/");
                addFile.append(QString("add_%1").arg(i));
                //QString("%1/dat/add_%2.txt").arg(QString::fromLocal8Bit(qgetenv(PLATFORM_ROOT))).arg(i);

                QFile fadd(addFile);
                fadd.open(QIODevice::Append);
                QTextStream sadd(&fadd);
                sadd.setCodec(QTextCodec::codecForName("GBK"));
                sadd<<QString("netsh interface ip add address name=\"%1\" address=") <<ip<<" mask=255.255.0.0\r\n";

                //QString delFile = QString("%1/dat/del_%2.txt").arg(QString::fromLocal8Bit(qgetenv(PLATFORM_ROOT))).arg(i);
                QString delFile = MMSServer::getPathByRootDir("dat/");
                delFile.append(QString("del_%1").arg(i));

                QFile fdel(delFile);
                fdel.open(QIODevice::Append);
                QTextStream sdel(&fdel);
                sdel.setCodec(QTextCodec::codecForName("GBK"));
                sdel<<QString("netsh interface ip delete address name=\"%1\" address=") <<ip<<"\r\n";

                QHostAddress a;
                i++;
                if(a.setAddress(ip)){
                    quint32 ip_addr = a.toIPv4Address();
                    m_setIP+= ip_addr;
                    P61850Handler::GetInstance()
                            ->SetIpForIED(this,ip_addr);
                    //qDebug()<<GetName()<<"ip 地址:"<<ip;
                }
                break;
            }
        }
    }
}

