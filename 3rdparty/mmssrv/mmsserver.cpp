#if _MSC_VER >= 1600
#pragma execution_character_set("utf-8")
#endif

#include <QStringList>
#include <QtDebug>
#include "mmsserver.h"
#include "mmshandler.h"
#include <QDir>
#include <qapplication.h>
MMSServer* MMSServer::m_instance = nullptr;
#include "mvl_defs.h"
static  QList<MVL_NET_INFO *> m_clients;

MMSServer::MMSServer(MMSHandler*  pHandler,QObject* parent) : QObject(parent)
{
    m_instance = this;
	if (pHandler == nullptr)
	{
		pHandler = new MMSHandler(this);
	}
	{
		m_handler = pHandler;
		connect(m_handler,
				SIGNAL(DisConnected(void*)),
				this,
				SIGNAL(DisConnected(void*))
			   );

		extern void mvl_init_type_ctrl();
		mvl_init_type_ctrl();
	}

}

bool MMSServer::Init()
{
    return MMSHandler::GetInstance()->InitServer();
}

MMSServer* MMSServer::Instance()
{
	Q_ASSERT(m_instance!=nullptr);
    return m_instance;
}

/*获取根目录*/
QString MMSServer::getRootDir()
{
#ifdef PLATFORM_DIR_DATA
    QString strDir = QString("%1/dat").arg(QString::fromLocal8Bit(qgetenv(PLATFORM_DIR_DATA)));
    return strDir;
#else
    if (qApp)
    {
        QDir dirBin(qApp->applicationDirPath());
        dirBin.cdUp();
        return dirBin.absolutePath();
    }
#endif
    return QString();
}

QString MMSServer::getPathByRootDir(const QString& child)
{
    QString strRoot = getRootDir();
    if (QFile::exists(strRoot))
    {
        if (!(strRoot.endsWith("/") || strRoot.endsWith("\\")) && !child.startsWith("/"))
        {
            strRoot.append("/");
        }        
        strRoot.append(child);
        return strRoot;
    }
    return QString();
}

QString MMSServer::GetIEDName()
{
    return QString();
}

QStringList MMSServer::GetLDs()
{
    return QStringList();
}

QStringList MMSServer::GetNameList(const QString& ldName,
                                   int max,
                                   bool& more,
                                   bool after,
                                   const QString& afterName)
{
    Q_UNUSED(ldName);
    Q_UNUSED(max);
    Q_UNUSED(more);
    Q_UNUSED(after);
    Q_UNUSED(afterName);
    return QStringList();
}

QStringList MMSServer::GetDSNameList(const QString& ldName,
                                     int max,
                                     bool& more,
                                     bool after,
                                     const QString& afterName)
{
    Q_UNUSED(ldName);
    Q_UNUSED(max);
    Q_UNUSED(more);
    Q_UNUSED(after);
    Q_UNUSED(afterName);
    return QStringList();
}

QStringList MMSServer::GetLogNameList(const QString& ldName,
                                      int max,
                                      bool& more,
                                      bool after,
                                      const QString& afterName)
{
    Q_UNUSED(ldName);
    Q_UNUSED(max);
    Q_UNUSED(more);
    Q_UNUSED(after);
    Q_UNUSED(afterName);
    return QStringList();
}

MMSData* MMSServer::FindData(const QString& ldName, const QString& refName)
{
    Q_UNUSED(ldName);
    Q_UNUSED(refName);
    return 0;
}

QVariant MMSServer::GetValueFromBuf(const QByteArray& buf, int typeID)
{
    return MMSHandler::GetInstance()->GetValueFromBuf(buf, typeID);
}

QByteArray MMSServer::LocalDataToAsn1(int typeID, const QByteArray& data)
{
    return MMSHandler::GetInstance()->LocalDataToAsn1(typeID, data);
}

QByteArray MMSServer::LocalDataFromAns1(int typeID, const QByteArray& data)
{
    QByteArray localData;
    int size = MMSHandler::GetInstance()->GetTypeSize(typeID);
    if(size <= 0) {
        return localData;
    }
    localData.resize(size);
    RUNTIME_TYPE* 	rt;
    ST_INT 		rt_len;
    if(mvl_get_runtime(typeID, &rt, &rt_len) == SD_SUCCESS) {
        if(ms_asn1_to_local(rt, rt_len, (u_char*)data.data(), data.size(), (ST_CHAR*)localData.data()) == SD_SUCCESS) {
            return localData;
        }
    }
    return QByteArray();
}

MMSDataSet* MMSServer::FindDataSet(const QString& ldName, const QString& refName)
{
    Q_UNUSED(ldName);
    Q_UNUSED(refName);
    return 0;
}

void MMSServer::SendOper(const QString& name, const MMSVarVal& var, void* client)
{
    QString ldName = name.section("/", 0, 0);
    QString objName = name.section("/", 1);

    QByteArray baLDName = ldName.toLatin1();
    QByteArray baObjName = objName.toLatin1();

    MVL_NVLIST_CTRL nvl;
    memset(&nvl, 0, sizeof(MVL_NVLIST_CTRL));
    nvl.num_of_entries = 1;
    nvl.name = (char*)"Oper";
    nvl.nvl_scope.scope = VMD_SPEC;
    nvl.entries = new MVL_VAR_ASSOC *[1];
    nvl.va_scope = new MVL_SCOPE[1];
    for(int i = 0 ; i < 1 ; i++) {
        memset(&nvl.va_scope[i], 0, sizeof(MVL_SCOPE));
        nvl.va_scope[i].scope = DOM_SPEC;
        MVL_DOM_CTRL* dom = new MVL_DOM_CTRL;
        memset(dom, 0, sizeof(MVL_DOM_CTRL));
        dom->name = (ST_CHAR*)baLDName.data();
        nvl.va_scope[i].dom = dom;

        const MMSVarVal& data = var;
        MVL_VAR_ASSOC* va = nvl.entries[i] = new MVL_VAR_ASSOC;
        memset(va, 0, sizeof(MVL_VAR_ASSOC));
        va->type_id = MMSHandler::GetInstance()->GetTypeIdFromTdl(
                          data.m_type);
        QVariant val = data.m_value;
        QByteArray ba = MMSHandler::GetInstance()
                        ->SetValueToBuf(va->type_id, val);
        va->data = new char[ba.size()];
        va->name = (char*)baObjName.data();
        memcpy(va->data, ba.data(), ba.size());
        //qWarning()<<"size:"<<ba.size();
    }
    int ret = mvl_info_variables((MVL_NET_INFO*)client,
                                 &nvl, 1);
    if(ret) {
        qWarning() << "Send report Error" << ret;
    }

    for(int i = 0 ; i < 1 ; i++) {
        delete nvl.va_scope[i].dom;
        MVL_VAR_ASSOC* va = nvl.entries[i];
        delete[](char*)va->data;
        delete va;
    }
    delete[] nvl.entries;
    delete[] nvl.va_scope;
}

void MMSServer::SendLastAppError(const MMSVarVal& var, void* client)
{
    MVL_NVLIST_CTRL nvl;
    memset(&nvl, 0, sizeof(MVL_NVLIST_CTRL));
    nvl.num_of_entries = 1;
    nvl.name = (char*)"LastApplError";
    nvl.nvl_scope.scope = VMD_SPEC;
    nvl.entries = new MVL_VAR_ASSOC *[1];
    nvl.va_scope = new MVL_SCOPE[1];
    for(int i = 0 ; i < 1 ; i++) {
        memset(&nvl.va_scope[i], 0, sizeof(MVL_SCOPE));
        nvl.va_scope[i].scope = VMD_SPEC;
        const MMSVarVal& data = var;
        MVL_VAR_ASSOC* va = nvl.entries[i] = new MVL_VAR_ASSOC;
        memset(va, 0, sizeof(MVL_VAR_ASSOC));
        va->type_id = MMSHandler::GetInstance()->GetTypeIdFromTdl(
                          data.m_type);
        QVariant val = data.m_value;
        QByteArray ba = MMSHandler::GetInstance()
                        ->SetValueToBuf(va->type_id, val);
        va->data = new char[ba.size()];
        va->name = (char*)"LastApplError";
        memcpy(va->data, ba.data(), ba.size());
    }
    mvl_info_variables((MVL_NET_INFO*)client,
                       &nvl, 1);

    for(int i = 0 ; i < 1 ; i++) {
        MVL_VAR_ASSOC* va = nvl.entries[i];
        delete[](char*)va->data;
        delete va;
    }
    delete[] nvl.entries;
    delete[] nvl.va_scope;
}

QByteArray MMSServer::SetValueToBuf(int typeID, const QVariant& val)
{
    return MMSHandler::GetInstance()->SetValueToBuf(typeID, val);
}

int MMSServer::GetTypeID(const QString& tdl)
{
    return MMSHandler::GetInstance()
           ->GetTypeIdFromTdl(tdl);
}

uint MMSServer::GetMaxPduSize(void* client)
{
    MVL_NET_INFO* net = (MVL_NET_INFO*)client;
    return net->max_pdu_size;
}

void MMSServer::SendReport(const QList<MMSVarVal>& list, void* client)
{
    MVL_NVLIST_CTRL nvl;
    memset(&nvl, 0, sizeof(MVL_NVLIST_CTRL));
    nvl.num_of_entries = list.count();
    nvl.name = (char*)"RPT";
    nvl.nvl_scope.scope = VMD_SPEC;
    nvl.entries = new MVL_VAR_ASSOC *[list.count()];
    nvl.va_scope = new MVL_SCOPE[list.count()];
    for(int i = 0 ; i < list.count() ; i++) {
        memset(&nvl.va_scope[i], 0, sizeof(MVL_SCOPE));
        nvl.va_scope[i].scope = VMD_SPEC;
        const MMSVarVal& data = list[i];
        MVL_VAR_ASSOC* va = nvl.entries[i] = new MVL_VAR_ASSOC;
        memset(va, 0, sizeof(MVL_VAR_ASSOC));
        va->type_id = MMSHandler::GetInstance()->GetTypeIdFromTdl(
                          data.m_type);
        QVariant val = data.m_value;
        QByteArray ba = MMSHandler::GetInstance()
                        ->SetValueToBuf(va->type_id, val);
        va->data = new char[ba.size()];
        memcpy(va->data, ba.data(), ba.size());
    }
    mvl_info_variables((MVL_NET_INFO*)client,
                       &nvl, 0);

    for(int i = 0 ; i < list.count() ; i++) {
        MVL_VAR_ASSOC* va = nvl.entries[i];
        delete[](char*)va->data;
        delete va;
    }
    delete[] nvl.entries;
    delete[] nvl.va_scope;
    //qDebug()<<"发送报告";
}

void* MMSServer::BindServer(quint32 remoteip, quint32 localip)
{
    Q_UNUSED(remoteip);
    Q_UNUSED(localip);
    return 0;
}

void MMSServer::SetCurrentServer(void* server)
{
    Q_UNUSED(server);
}

QVariantMap MMSServer::QueryLog(const QVariantMap& q)
{
    Q_UNUSED(q);
    return QVariantMap();
}

void MMSServer::SetTimeFail(bool v)
{
    MMSHandler::GetInstance()->SetTimeFail(v);
}

void MMSServer::SetTimeError(bool v)
{
    MMSHandler::GetInstance()->SetTimeError(v);
}

bool MMSServer::IsTimeFail()
{
    return MMSHandler::GetInstance()->IsTimeFail();
}

bool MMSServer::IsTimeError()
{
    return MMSHandler::GetInstance()->IsTimeError();
}

quint32 MMSServer::GetIPOfClient(void* client)
{
    return MMSHandler::GetInstance()->GetRemoteIpOfNetInfo((MVL_NET_INFO*)client);
}

void MMSServer::HandleMMSRead(const QList<MMSData*>& list)
{
    Q_UNUSED(list);
}

void MMSServer::PutFileOver(const QString& file)
{
    Q_UNUSED(file)
}

bool MMSServer::MMSDeleteFile(const QString& name)
{
    Q_UNUSED(name)
    qDebug() << "MMSDeleteFile" << "not impl";
    return false;
}

QVariantList MMSServer::Dir(const QString dir, const QString& after, bool& more)
{
    Q_UNUSED(dir)
    Q_UNUSED(after)
    Q_UNUSED(more)
    return QVariantList();
}

int MMSServer::GetClientNum(void* server)
{
    int cnt = 0;
    for(auto client : m_clients)
    {
        if(client->user_info==server &&  client->in_use)
        {
            cnt++;
        }
    }
    return cnt;
}

int MMSServer::AbortConnect(void* server)
{
    qDebug()<<"int MMSServer::AbortConnect(void* server)";
    QList<MVL_NET_INFO *> remove_clients;
    for(auto client : m_clients)
    {
        if(client->user_info==server &&  client->in_use)remove_clients.append(client);
    }

    for(auto client : remove_clients)
    {
        if(client->in_use)
        {
          mvl_abort_req(client);
        }
        m_clients.removeOne(client);
        client->user_info=0;
    }

    return SD_TRUE;
}

void *MMSServer::getNetInfo(void *server)
{

    for(auto client : qAsConst(m_clients))
    {
        if(client->user_info==server)return client;
    }
}

int mvl_add_client(MVL_NET_INFO *cc  ,void * server)
{

    QList<MVL_NET_INFO *> remove_clients;
    for(auto client : m_clients)
    {
        if(client->user_info==server)remove_clients.append(client);
    }
    for(auto client : remove_clients)
    {
        m_clients.removeOne(client);
    }
    if(!m_clients.contains(cc))
    {
        m_clients.append(cc);
    }
    return SD_TRUE;
}
