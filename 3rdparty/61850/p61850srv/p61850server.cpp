#if _MSC_VER >= 1600
#pragma execution_character_set("utf-8")
#endif

#include "p61850server.h"
#include <QStringList>
#include <QDomDocument>
#include <QDomElement>
#include <QFile>
#include <QtDebug>
#include <qhostaddress.h>
#include "p6ld.h"
#include "p6ied.h"
#include <QDir>
#include "p61850handler.h"
#include "controlhandler.h"
#include "p6ln.h"
#include "reporthandler.h"
#include "toolapi.h"
#include "qthread.h"

int u_mvl_abort_connect(void* server);
namespace {
// 解析 MMS 客户端请求的文件/目录路径为 dat 根目录内的相对路径；
// 拒绝绝对路径与 .. 越界，防止文件服务穿越读写任意文件。
QString safeDatRelPath(const QString &name)
{
    QString rel = name;
    while (rel.startsWith(QLatin1Char('/')))
        rel.remove(0, 1);
    if (rel.isEmpty())
        rel = QStringLiteral(".");
    const QString datDir = MMSServer::getPathByRootDir("dat");
    if (datDir.isEmpty())
        return QString();
    const QString cleaned = QDir::cleanPath(rel);
    if (QFileInfo(cleaned).isAbsolute())
        return QString();
    const QDir root(datDir);
    const QString abs = QDir::cleanPath(root.filePath(cleaned));
    const QString rootAbs = QDir::cleanPath(datDir);
    const QString prefix = rootAbs + QLatin1Char('/');
#ifdef Q_OS_WIN
    const Qt::CaseSensitivity cs = Qt::CaseInsensitive;
#else
    const Qt::CaseSensitivity cs = Qt::CaseSensitive;
#endif
    if (abs == rootAbs || abs.startsWith(prefix, cs))
        return cleaned;
    return QString();
}
} // namespace

P61850Server::P61850Server(MMSHandler* pHandler,QObject *parent) : MMSServer(pHandler,parent)
{
    qDebug()<<"(QThread::currentThreadId())=" << (QThread::currentThreadId());
	m_p61850Handler = new P61850Handler(this);
    QObject::connect(m_p61850Handler, &P61850Handler::sigProgress, this, &P61850Server::sigProgress);
}

QStringList P61850Server::GetLDs()
{
   
    QStringList sl;
    foreach(P6IED* ied,m_p61850Handler->m_lstIED){
        if(!InCurrentServer(ied->GetName())){
            continue;
        }
        foreach (P6LD* pld, ied->findChildren<P6LD*>()) {
            sl+= pld->GetRefName();
        }
    }
    return sl;
}

QList<MMSData*> P61850Server::FindDataBySAddr(const QString &ldName, const QString &sAddr)
{

    P6LD* ld =m_p61850Handler->m_mapLD.value(ldName,0);
    if(!ld){
        QList<MMSData*> list;
        P6IED* ied= m_p61850Handler->m_mapNameToIED.value(ldName,0);
        if(!ied){
            qDebug()<<"no ied"<<ldName;
            return list;
        }
        foreach (QObject* c,ied->children()) {
            P6LD* ld=qobject_cast<P6LD*>(c);
            if(ld){
                //qDebug()<<ld->GetName();
                list+=ld->m_mapSAddrToDatas.value(sAddr).toList();
            }
        }
        return list;
    }
    return ld->m_mapSAddrToDatas.value(sAddr).toList();
}

void P61850Server::SetValue(const QString &ref, const QVariant &val, bool bReport)
{
    //qDebug()<<ref;
    MMSData* data = FindData(ref.section("/",0,0),ref.section("/",1));
    if(data){
        //qDebug()<<"f";
        data->SetValue(val,bReport);
    }
    else{
        qWarning()<<"SetValue:"<<"not found";
    }
}


static int g_index_num=1;

static void _process_data(QTextStream& ts,P6Data*d)
{
    //qDebug()<<d->GetRefInIed();
    if(d->children().isEmpty()){
        if(d->GetName()!="t" && d->GetName()!="q"){
            ts<<(g_index_num++)<<","<<d->GetDesc()<<","<<d->GetRefInIed()<<",\n";
        }
    }
    else{
        foreach (QObject* c, d->children()) {
            P6Data* cd=qobject_cast<P6Data*>(c);
            if(cd){
                _process_data(ts,cd);
            }
        }
    }
}

void P61850Server::ExportPoints(const QString& ied,const QString& file)
{
     P6IED* p ;
    if(ied.isEmpty()){
        p= m_p61850Handler->m_lstIED.at(0);
    }
    else{
        p= m_p61850Handler->m_mapNameToIED.value(ied,0);
    }
    if(!p){
        qWarning()<<"ied not exist"<<ied;
        return;
    }
    qDebug()<<file;
    QFile f(file);
    if(!f.open(QIODevice::WriteOnly)){
        qWarning()<<"file open error"<<file;
        return;
    }
    QTextStream ts(&f);
    ts.setCodec("gbk");
    ts<<QString("遥信序号,名称,引用名,Modbus地址,取反\n");
    g_index_num=1;
    foreach (P6LN* ln, p->findChildren<P6LN*>()) {
        foreach (P6DataSet* ds, ln->GetDSList()) {
            if(ds->m_lstReport.isEmpty()){
                continue;
            }
            ReportHandler* h=ds->m_lstReport.at(0);
            if(!h->m_buffered){
                continue;
            }
            foreach (P6Data* d, ds->m_lstVars) {
                if(!d){
                    continue;
                }
                if(d->GetCDC()=="INC"){
                    continue;
                }
                _process_data(ts,d);
            }
        }
    }
    ts<<QString("遥测序号,名称,引用名,Modbus地址,系数,偏移\n");
    g_index_num=1;
    foreach (P6LN* ln, p->findChildren<P6LN*>()) {
        foreach (P6DataSet* ds, ln->GetDSList()) {
            if(ds->m_lstReport.isEmpty()){
                continue;
            }
            ReportHandler* h=ds->m_lstReport.at(0);
            if(h->m_buffered){
                foreach (P6Data* d, ds->m_lstVars) {
                    if(!d){
                        continue;
                    }
                    if(d->GetCDC()!="INC"){
                        continue;
                    }
                    _process_data(ts,d);
                }
            }
            else{
                foreach (P6Data* d, ds->m_lstVars) {
                    if(!d){
                        continue;
                    }
                    _process_data(ts,d);
                }
            }
        }
    }
    ts<<QString("定值序号,名称,引用名,Modbus地址,系数,偏移\n");
    g_index_num=1;
    foreach (P6LN* ln, p->findChildren<P6LN*>()) {
        foreach (P6DataSet* ds, ln->GetDSList()) {
            if(ds->m_lstVars.isEmpty()){
                continue;
            }
            P6Data* d0=ds->m_lstVars.at(0);
            if(d0->GetRefName().contains("$SG$")){
                foreach (P6Data* d, ds->m_lstVars) {
                    if(!d){
                        continue;
                    }
                    _process_data(ts,d);
                }
            }
        }
    }

    ts<<QString("遥控序号,名称,引用名,Modbus地址,取反\n");
    g_index_num=1;
    foreach (P6LN* ln, p->findChildren<P6LN*>()) {
        QList<P6FC*> fcs;
        P6FC* fc = qobject_cast<P6FC*>(ln->FindChild("CO"));
        if(fc){
            fcs.append(fc);
        }
        fc = qobject_cast<P6FC*>(ln->FindChild("SP"));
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
                P6Data* ctlModel = qobject_cast<P6Data*>(ln->FindChild(ref));
                //qDebug()<<ctlModel;
                int nctlModel=4;
                if(ctlModel){
                    nctlModel=ctlModel->GetValue().toInt();
                }
                P6Data* Oper = qobject_cast<P6Data*>(co->FindChild("Oper"));
                if(!Oper){
                    continue;
                }
                P6Data* d=co;
                if(nctlModel!=0){
                    ts<<(g_index_num++)<<","<<d->GetDesc()<<","<<d->GetRefInIed()<<"\n";
                }
            }
        }
    }
}

int P61850Server::abortIEDConnect(const QString &ied, int timeout)
{
    Q_ASSERT(m_p61850Handler);
    P6IED* p = m_p61850Handler->m_mapNameToIED.value(ied,0);
    if(!p){
        return -2;
    }

    auto client = getNetInfo(p);
    if(client)    {emit DisConnected(client);}
    else          {DEBUG_MARK_POS;return -3;}

    /*resume*/
    if(timeout<0)
    {
       p->m_tm_abort = 0;
       return 0;
    }

    AbortConnect(p);
    DEBUG_MARK_POS;
    qDebug()<<"release all in "<<p->GetName();

    if(timeout>5 && timeout<3600)
    {
        p->m_tm_abort = time(0) + timeout;
    }else
    {
        p->m_tm_abort = 0;
    }
    return 0;
}

int P61850Server::getClientNum(const QString &ied)
{
    Q_ASSERT(m_p61850Handler);
    P6IED* p = m_p61850Handler->m_mapNameToIED.value(ied,0);
    if(!p){
        return 0;
    }

    return GetClientNum(p);
}

QList<MMSData*> P61850Server::GetDataForIED(const QString& ied)
{
    QList<MMSData*> list;
	Q_ASSERT(m_p61850Handler);
    P6IED* p = m_p61850Handler->m_mapNameToIED.value(ied,0);
    if(!p){
        return list;
    }
    foreach (P6LN* ln, p->findChildren<P6LN*>()) {
        foreach (P6DataSet* ds, ln->GetDSList()) {
            if(ds->m_lstReport.isEmpty()){
                continue;
            }
            foreach (P6Data* d, ds->m_lstVars) {
                if(!d){
                    continue;
                }
                d->AddDataToList(list);
            }
        }
    }
    return list;
}

QList<MMSData*> P61850Server::GetCtrlDataForIED(const QString & ied)
{
	    QList<MMSData*> list;
	Q_ASSERT(m_p61850Handler);
    P6IED* p = m_p61850Handler->m_mapNameToIED.value(ied,0);
    if(!p){
        return list;
    }
    foreach (P6LN* ln, p->findChildren<P6LN*>()) {
		QList<P6FC*> fcs;
		P6FC* fc = qobject_cast<P6FC*>(ln->FindChild("CO"));
		if (fc) {
			fcs.append(fc);
		}
		fc = qobject_cast<P6FC*>(ln->FindChild("SP"));
		if (fc) {
			fcs.append(fc);
		}
		foreach(fc, fcs) {
			foreach(QObject* o, fc->children()) {
				P6Data* co = qobject_cast<P6Data*>(o);
				if (!co) {
					continue;
				}
				QString ref = co->GetRefName().section("$", 2);
				ref.prepend("CF$");
				ref += "$ctlModel";
				//qDebug()<<ref;
				P6Data* ctlModel = qobject_cast<P6Data*>(ln->FindChild(ref));
				//qDebug()<<ctlModel;
				int nctlModel = 4;
				if (ctlModel) {
					nctlModel = ctlModel->GetValue().toInt();
				}
				P6Data* Oper = qobject_cast<P6Data*>(co->FindChild("Oper"));
				if (!Oper) {
					continue;
				}
				P6Data* d = co;
				if (nctlModel != 0) {
					list.append(d);
				}
			}
		}

    }
    return list;
}

QVariant P61850Server::GetModel(const QString &iedName)
{
    P6IED* ied = m_p61850Handler->m_mapNameToIED.value(iedName,0);
    if(!ied){
        return QVariant();
    }
    return ied->GetModel();
}

QVariantList P61850Server::GetIEDList()
{
    QVariantList sl;
    foreach (P6IED* ied, m_p61850Handler->m_lstIED ) {
        QVariantMap map;
        map["name"]=ied->GetName();
        map["desc"]=ied->GetDesc();
        map["ip"]=ied->GetIP();
        sl.append(map);
    }
    return sl;
}
QStringList P61850Server::GetIEDNames()
{
    QStringList sl;
    foreach (P6IED* ied, m_p61850Handler->m_lstIED ) {
        sl.append(ied->GetName());
    }
    return sl;
}

void P61850Server::ControlSelectResult(MMSData* data, int result,bool finish,AddCause ac)
{
    P6Data* d = (P6Data*)data;
    ControlHandler * ch = qobject_cast<ControlHandler*>(d->GetHandler());
    if(!ch){
        return;
    }
    ch->SelectResult(result,finish,ac);
}

void P61850Server::ControlOperResult(MMSData *data, int result, bool finish, AddCause ac)
{
    P6Data* d = (P6Data*)data;
    ControlHandler * ch = qobject_cast<ControlHandler*>(d->GetHandler());
    if(!ch){
        return;
    }
    ch->OperResult(result,finish,ac);
}

MMSData* P61850Server::FindData(const QString& ldName,const QString& refName)
{
    P6LD* ld = ldForCurrentServer(ldName);
    if(!ld){
        qWarning()<<"no LD or cross-IED:"<<ldName;
        return 0;
    }
    return qobject_cast<P6Data*>(ld->FindChild(refName));
}

P6LD* P61850Server::ldForCurrentServer(const QString &ldName)
{
    P6LD* ld = m_p61850Handler->m_mapLD.value(ldName, nullptr);
    if (!ld)
        return nullptr;
    // 无客户端上下文（模型加载等内部路径）不拦截；
    // 有当前关联 IED 时，仅允许访问属于该 IED 的域。
    P6IED* cur = m_p61850Handler->m_ied;
    if (!cur)
        return ld;
    P6IED* owner = qobject_cast<P6IED*>(ld->GetParent("P6IED"));
    if (owner && owner != cur)
        return nullptr;
    return ld;
}

bool P61850Server::UpdateValue(MMSData *data, QVariant& value)
{
    if(data){
        QString ref=data->GetDataName();
        if(ref.endsWith("$Mod$stVal")
           || ref.endsWith("$Health$stVal")
           || ref.endsWith("$Beh$stVal")
           || ref.endsWith("$PhyHealth$stVal")){
            // 默认"投入/健康"：仅当模型尚未写入值（无效/空）时补 1；
            // 一旦工具/点表写入过真实值则按真实值返回，
            // 避免"召唤恒为 1、报告却是实际值"的读写不一致。
            if (!value.isValid() || value.isNull())
                value = 1;
            return true;
        }
    }
    return false;
}

int P61850Server::WriteValue(MMSData *data, bool &update, const QVariant &value)
{
	DEBUG_MARK_POS;
    update=true;
    Q_UNUSED(data);
    Q_UNUSED(value);
    return MMS_DA_OK;
}

void P61850Server::ControlSelect(MMSData *data, const QVariant &v)
{
    Q_UNUSED(data);
    Q_UNUSED(v);
}

void P61850Server::ControlOper(MMSData *data, const QVariant &v)
{
    Q_UNUSED(data);
    Q_UNUSED(v);
}

void P61850Server::ControlCancel(MMSData *data, const QVariant &v)
{
    Q_UNUSED(data);
    Q_UNUSED(v);
}

void P61850Server::WriteSetting(MMSData* data,const QVariant& v)
{
    Q_UNUSED(data);
    Q_UNUSED(v);
}

void P61850Server::WriteSettingDone()
{

}

bool P61850Server::InCurrentServer(const QString &iedName)
{
    if(m_p61850Handler->m_ied){
        return m_p61850Handler->m_ied->GetName()==iedName;
    }
    return false;
}

QVariantMap P61850Server::QueryLog(const QVariantMap &q)
{
    QString name = q.value("name").toString();
    QVariantMap map;
    LogHandler* log = m_p61850Handler->m_mapLogHandler.value(name,0);
    if(!log){
        return map;
    }
    return log->Query(q);
}

bool P61850Server::MMSDeleteFile(const QString& name)
{
    // 删除仅允许落在 dat 根目录内，拒绝绝对路径与 .. 越界。
    const QString datDir = MMSServer::getPathByRootDir("dat");
    if (datDir.isEmpty())
        return false;
    const QString cleaned = safeDatRelPath(name);
    if (cleaned.isEmpty() || cleaned == QStringLiteral("."))
        return false;
    const QString abs = QDir::cleanPath(QDir(datDir).filePath(cleaned));
    qDebug() << "Delete file:" << abs;
    return QDir(datDir).remove(cleaned);
}

static void _process_file_dir(QVariantList & list,QDir d,const QString& prefix)
{
    foreach (QFileInfo fi, d.entryInfoList()) {
        if(fi.fileName()=="." || fi.fileName()==".."){
            continue;
        }
        if(fi.isDir()){
            QString sd=fi.fileName();
            if(!prefix.isEmpty()){
                sd=prefix+"/"+sd;
            }
            _process_file_dir(list,QDir(fi.absoluteFilePath()),sd);
        }
        else{
            QString fileName = fi.fileName();
            if(fileName.count("_")>=1){
                QString lname=fileName.toLower();
                if(lname.endsWith(".dat") || lname.endsWith(".cfg") || lname.endsWith(".hdr") ||
                        lname.endsWith(".des")  || lname.endsWith(".mid") ){
                    QString iedName;
                    if(fileName.count("_")>=5){
                        iedName=fileName.section("_",0,-6);
                    }
                    else{
                        iedName=fileName.section("_",0,-4);
                    }
                    qWarning()<<"iedName:"<<iedName;

					P61850Server* p61850server = dynamic_cast<P61850Server*>(MMSServer::Instance());
					if (!p61850server || !p61850server->InCurrentServer(iedName))
					{
						qWarning() << "fail iedName:" << iedName;
					}

                }
            }
            QVariantMap map;
            if(!prefix.isEmpty()){
                fileName=prefix+"/"+fileName;
            }
            map["name"]=fileName;
            map["time"]=fi.lastModified().toTime_t();
            map["size"]=fi.size();
            list.append(map);
        }
    }
}

QVariantList P61850Server::Dir(const QString dir, const QString &after, bool &more)
{
    // 目录列举同样限制在 dat 根目录内
    const QString datDir = MMSServer::getPathByRootDir("dat");
    if (datDir.isEmpty())
        return QVariantList();
    const QString cleaned = safeDatRelPath(dir);
    if (cleaned.isEmpty())
        return QVariantList();
    QString adir = datDir + "/" + cleaned;
    qDebug()<<"Get ---Dir"<<adir;
    QDir d(adir);
    QVariantList list;
    _process_file_dir(list,d,"");
    int start=0;
    if(!after.isEmpty()){
        while(start<list.size()){
            if(list.at(start).toMap().value("name").toString()==after){
                break;
            }
            start++;
        }
        start++;
    }
    more=false;
    if(start>=list.size()){
        return QVariantList();
    }
    int end=start+32;
    if(end<list.size()){
        more=true;
        list = list.mid(start,32);
    }
    else{
        list= list.mid(start);
    }
    qDebug()<<list;
    return list;
}


void P61850Server::SetCurrentServer(void *server)
{
    Q_UNUSED(server);
	m_p61850Handler->m_ied=(P6IED*)server;
    return;
}

void* P61850Server::BindServer(quint32 remoteip, quint32 localip)
{
    Q_UNUSED(remoteip);
    P6IED* ied = m_p61850Handler->m_mapIpToIED.value(localip,0);
    if(ied &&  ied->m_tm_abort>time(nullptr))
    {
        DEBUG_MARK_POS;
        qWarning()<<"bind IED:"<<ied->GetName()+" not allowed";
       return nullptr;
    }
    if(ied){
        QHostAddress host(remoteip) ;
        qWarning()<<"bind IED:"<<(ied->GetName()+" bind ok from "+host.toString());
    }
    return ied;
}

MMSDataSet* P61850Server::FindDataSet(const QString &ldName, const QString &refName)
{
    P6LD* ld = ldForCurrentServer(ldName);
    if(!ld){
        return 0;
    }
    return ld->FindDataSet(refName);
}

QStringList P61850Server::GetNameList(const QString &ldName, int max, bool &more, bool after, const QString &afterName)
{
    more=false;
    QStringList sl;

    P6LD* ld = ldForCurrentServer(ldName);
    if(!ld){
        return sl;
    }
    bool aft = after;
    sl = ld->GetNameList(more,aft,max,afterName);
    return sl;
}

QStringList P61850Server::GetDSNameList(const QString &ldName, int max, bool &more, bool after, const QString &afterName)
{
    more=false;
    QStringList sl;

    P6LD* ld = ldForCurrentServer(ldName);
    if(!ld){
        return sl;
    }
    sl = ld->GetDSNameList(more,after,max,afterName);
    return sl;
}

bool P61850Server::LoadDir(const QString& dir)
{
    DEBUG_PARA1(dir);
    bool ret = m_p61850Handler->LoadDir(dir);
    emit Loaded();
    return ret;
}

bool P61850Server::LoadSCD(const QString &file, QStringList lstFilter)
{
    bool ret = m_p61850Handler->LoadSCD(file,lstFilter);
    emit Loaded();
    return ret;
}


bool P61850Server::LoadCID(const QString &file, const QString &name)
{
    bool ret = m_p61850Handler->LoadCID(file,name);
    emit Loaded();
    return ret;
}

int  P61850Server::getDeviceStatus()
{
	return 0;
}
