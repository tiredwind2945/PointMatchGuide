#if _MSC_VER >= 1600
#pragma execution_character_set("utf-8")
#endif

#include "p61850handler.h"
#include <QCoreApplication>
#include <QDir>
#include <QDomElement>
#include <QDomDocument>
#include <QtDebug>
#include <QSettings>
#include "logthread.h"
#include "tool/toolapi.h"
#include "p61850server.h"
#include "controlhandler.h"


P61850Handler::P61850Handler(QObject *parent) :
    QObject(parent)
{
    m_single=false;
    m_ied=0;
    LoadBasicType();

	/*读取配置文件*/
    //QString cfgFile = QString("%1/etc/p61850.ini").arg(QString::fromLocal8Bit(qgetenv(PLATFORM_ROOT)));

    QString cfgFile = MMSServer::getPathByRootDir("etc/p61850.ini");
    QSettings set(cfgFile,QSettings::IniFormat);
    set.beginGroup("P61850erver");
    m_maxDataPerReport=set.value("maxDataPerReport",64).toInt();
    m_maxBufferCount=set.value("maxBufferCount",256).toInt();
    m_ctlOperWriteSuccess=set.value("ctl_oper_write_success",0).toInt()==1;
    set.endGroup();
    //qWarning()<<m_maxBufferCount;

    LogThread::GetInstance()->start();
	m_instance = this;
}

P61850Handler* P61850Handler::m_instance=0;

P61850Handler* P61850Handler::GetInstance()
{
	Q_ASSERT(m_instance);
    return m_instance;
}

QString P61850Handler::BTypeToTdl(const QString &btype)
{
    return m_mapBasicType.value(btype);
}

void P61850Handler::SetIpForIED(P6IED *ied, quint32 ip)
{
    m_mapIpToIED[ip]=ied;
}

bool P61850Handler::LoadSCD(const QString &file,QStringList lstFilter)
{
    // 服务重启（Stop→Start）会再次调用本函数：先清空上一轮加载的
    // IED 树与关联处理器，避免双模型残留（引用错位）与内存泄漏。
    clearModel();

    //QString datDir = QString("%1/dat").arg(QString::fromLocal8Bit(qgetenv(PLATFORM_ROOT)));
    QString datDir = MMSServer::getPathByRootDir("dat");
    QDir dd(datDir);
    dd.remove("add_1.txt");
    dd.remove("del_1.txt");
    dd.remove("add_2.txt");
    dd.remove("del_2.txt");

    QFile f(file);
    if(!f.open(QIODevice::ReadOnly)){
        qWarning()<<"file open fail:"<<file;
        return false;
    }
    QDomDocument doc;
    QString err;
    int line,col;
    if(!doc.setContent(&f,&err,&line,&col)){
        qWarning()<<"xml error:"<<err<<",line:"<<line<<",column:"<<col;
        return false;
    }
    m_single=false;
    QDomElement escl = doc.documentElement();


    // 4. 遍历找到Communication -> SubNetwork -> ConnectedAP节点
    // 先找Communication节点
    QMap<QString,QString> iedAp;
    QDomNode communicationNode = escl.firstChildElement("Communication");
    while (!communicationNode.isNull())
    {
        // 找Communication下的SubNetwork节点
        QDomNode subNetworkNode = communicationNode.firstChildElement("SubNetwork");
        while (!subNetworkNode.isNull())
        {
            // 遍历SubNetwork下所有的ConnectedAP节点
            QDomNode connectedAPNode = subNetworkNode.firstChildElement("ConnectedAP");
            while (!connectedAPNode.isNull())
            {
                DEBUG_MARK_POS;
                QDomElement connectedAPElement = connectedAPNode.toElement();
                if (!connectedAPElement.isNull())
                {
                    // 提取iedName和apName属性
                    QString iedName = connectedAPElement.attribute("iedName");
                    QString apName = connectedAPElement.attribute("apName");

                    if (!iedName.isEmpty() && !apName.isEmpty())
                    {
                        DEBUG_PARA1(iedName+":"+apName);
                        iedAp.insert(iedName, apName);
                    }
                    else
                    {
                        qDebug() << "ConnectedAP missing iedName/apName attribute:"
                                 << "iedName=" << iedName << ", apName=" << apName;
                    }
                }

                // 下一个ConnectedAP节点
                connectedAPNode = connectedAPNode.nextSiblingElement("ConnectedAP");
            }

            // 下一个SubNetwork节点
            subNetworkNode = subNetworkNode.nextSiblingElement("SubNetwork");
        }

        // 下一个Communication节点（防止多个Communication节点）
        communicationNode = communicationNode.nextSiblingElement("Communication");
    }


    int k=1;
    int cnt = escl.elementsByTagName("IED").count();
    for(QDomElement eied = escl.firstChildElement("IED");
        !eied.isNull();
        eied = eied.nextSiblingElement("IED"))
        {
            auto iedName = eied.toElement().attribute("name");
            if(lstFilter.isEmpty())
            {
                if(iedAp.contains(iedName))
                {
                    if(iedAp[iedName]!="S1")
                    {
                        DEBUG_MARK_POS;
                        qDebug()<<"not a bay device skip "<<iedName;
                        continue;
                    }
                }
            }else  if(!lstFilter.contains(iedName))
            {
                DEBUG_MARK_POS;
                qDebug()<<"not filtered device skip "<<iedName;
                continue;
            }

            P6IED* ied = new P6IED(this);
            ied->Load(eied);
            m_mapNameToIED[ied->GetName()]=ied;
            if(qApp)
            {
                qApp->processEvents();
                emit sigProgress(0,k,cnt);
            }
            qWarning()<<"load ied:"<<k++<<","<<ied->GetName();

    }
    return true;
}

bool P61850Handler::LoadDir(const QString& dir)
{
    DEBUG_PARA1(dir);
    //QString datDir = QString("%1/dat").arg(QString::fromLocal8Bit(qgetenv(PLATFORM_ROOT)));
    QString datDir = MMSServer::getPathByRootDir("dat");

    QDir dd(datDir);
    dd.remove("add_1.txt");
    dd.remove("del_1.txt");
    dd.remove("add_2.txt");
    dd.remove("del_2.txt");

    QDir d(dir);
    QStringList sl;
    sl.append("*.cid");
    int n=1;
    QStringList fs = d.entryList(sl);
    foreach (QString name, fs) {
        qWarning()<<"load cid："<<n++<<"/"<<fs.count()<<","<<name;
        LoadCID(d.absoluteFilePath(name));
    }
    m_single=false;
    return !children().isEmpty();
}
//读取单个cid文件
bool P61850Handler::LoadCID(const QString &file, const QString &name)
{
    DEBUG_PARA1(file);
    // 与 LoadSCD 一致：重复加载（重启）前先清空上一轮模型
    clearModel();
    QFile f(file);
    if(!f.open(QIODevice::ReadOnly)){
        qWarning()<<"file open fail:"<<file;
        return false;
    }
    QDomDocument doc;
    QString err;
    int line,col;
    if(!doc.setContent(&f,&err,&line,&col)){
        qWarning()<<"xml error:"<<err<<",line:"<<line<<",column:"<<col;
        return false;
    }
    QDomElement escl = doc.documentElement();
    QDomElement eied = escl.firstChildElement("IED");
    if(eied.isNull()){
       return false;
    }
    m_single=true;
    m_ied = new P6IED(this);
    if(!name.isEmpty()){
        m_ied->SetName(name);
    }
    m_ied->SetFileName(QFileInfo(file).baseName());
    m_ied->Load(eied);
    m_mapNameToIED[m_ied->GetName()]=m_ied;
    return true;
}

void P61850Handler::AddLD(P6LD* ld)
{
    //qDebug()<<ld->GetRefName();
    m_mapLD[ld->GetRefName()]=ld;
}

void P61850Handler::LoadBasicType()
{

    //QString basictype = QString("%1/etc/p61850/basic_type.txt").arg(QString::fromLocal8Bit(qgetenv(PLATFORM_ROOT)));
    QString basictype = MMSServer::getPathByRootDir("etc/p61850/basic_type.txt");
    DEBUG_PARA1(basictype);
    QFile f(basictype);
    // —— 移植适配（pointmatchguide）——
    // 部署目录无 basic_type.txt（SCD BType → MMS TDL 类型映射）时，
    // 回退到内置资源 :/p61850/basic_type.txt，保证变量类型可注册。
    if (!f.open(QIODevice::ReadOnly)) {
        f.setFileName(":/p61850/basic_type.txt");
    }
    if(!f.open(QIODevice::ReadOnly)){
        return;
    }
    while(!f.atEnd()){
        QString line = f.readLine();
        line = line.trimmed();
        QString bType = line.section(",",0,0);
        QString tdl = line.section(",",1);
        if(bType.isEmpty() || tdl.isEmpty()){
            continue;
        }
        m_mapBasicType[bType]=tdl;
    }
    f.close();
}

void P61850Handler::clearModel()
{
    // 删除上一轮加载的 IED 树：LD/LN/DO/DA 均为其 QObject 子对象，一并释放
    qDeleteAll(m_lstIED);
    m_lstIED.clear();
    // 遥控状态机（ControlHandler）与日志处理器（LogHandler）挂在
    // P61850Server 名下而非 IED 树内，需单独删除，避免随模型重建泄漏
    P61850Server* server = qobject_cast<P61850Server*>(parent());
    if(server){
        const auto ctrls = server->findChildren<ControlHandler*>();
        qDeleteAll(ctrls);
        const auto logs = server->findChildren<LogHandler*>();
        qDeleteAll(logs);
    }
    m_mapNameToIED.clear();
    m_mapLD.clear();
    m_mapIpToIED.clear();
    m_mapLogHandler.clear();
    m_ied = nullptr;
    m_single = false;
}
