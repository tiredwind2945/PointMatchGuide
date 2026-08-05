#ifdef _WIN32
// 必须先于任何 Qt/Windows 头文件包含 winsock2.h，避免与 windows.h 内的
// winsock.h 重复定义（gensock2.h 依赖 winsock2.h）。
#include <winsock2.h>
#endif

#include "ported61850server.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QHostAddress>
#include <QMetaObject>
#include <QMutexLocker>
#include <QSettings>
#include <QThread>
#include <QtDebug>

#include "mmshandler.h"
#include "mmsserver.h"
#include "p6data.h"
#include "p61850handler.h"
#include "gensock2.h"
#include "privport.h"
#include "include/network_helper.h"
#include "models/simu61850_model.h"

namespace {
/// 本工程 reference 剥掉 "<IED>" 前缀得到 P6 内部引用（LD/LN$FC$DO$DA）
QString stripIedPrefix(const QString &ref, const QString &ied)
{
    if (!ied.isEmpty() && ref.startsWith(ied))
        return ref.mid(ied.size());
    return ref;
}
} // namespace

Ported61850Server::Ported61850Server(QObject *parent)
    : P61850Server(nullptr, parent)
{
    // 客户端断开（协议栈回调线程）→ 转发为 Qt 信号
    connect(this, &MMSServer::DisConnected, this, [this](void *client) {
        const QString ip = MMSHandler::GetInstance()->GetIpOfNetInfo(
            static_cast<MVL_NET_INFO *>(client));
        emit clientDisconnected(ip);
        emit eventOccurred(QString("Client 断开: %1").arg(ip));
    });

    // 工作线程：SCD 加载、协议栈初始化、MMS 事件处理全部离开 UI 线程，
    // 避免大 SCD 启动时界面卡死。服务器及其持有的 P6 模型/MMS 处理统一
    // 归到该线程，与 UI 只通过信号（自动排队）交互。
    m_worker.setObjectName("Iec61850Worker");
    m_worker.start();
    moveToThread(&m_worker);
    if (getP61850Handler())
        getP61850Handler()->moveToThread(&m_worker);
    if (MMSHandler::GetInstance())
        MMSHandler::GetInstance()->moveToThread(&m_worker);
}

Ported61850Server::~Ported61850Server()
{
    // 先停 MMS 事件线程，防止回调访问已析构对象；
    // 再等工作线程退出（若正在加载 SCD，最多等待数秒）。
    if (MMSHandler::GetInstance())
        MMSHandler::GetInstance()->stopThread();
    m_worker.quit();
    m_worker.wait(5000);
    // 子对象移回当前（主）线程，让基类析构安全删除
    if (getP61850Handler())
        getP61850Handler()->moveToThread(QThread::currentThread());
    if (MMSHandler::GetInstance())
        MMSHandler::GetInstance()->moveToThread(QThread::currentThread());
}

void Ported61850Server::setPointModel(Simu61850Model *model)
{
    if (QThread::currentThread() != thread()) {
        QMetaObject::invokeMethod(this, [this, model] {
            setPointModel(model);
        }, Qt::QueuedConnection);
        return;
    }
    m_pointModel = model;
}

void Ported61850Server::setScdFile(const QString &path)
{
    if (QThread::currentThread() != thread()) {
        QMetaObject::invokeMethod(this, [this, path] {
            setScdFile(path);
        }, Qt::QueuedConnection);
        return;
    }
    m_scdFile = path;
}

void Ported61850Server::setIedByIpMap(const QMap<QString, QString> &map)
{
    if (QThread::currentThread() != thread()) {
        QMetaObject::invokeMethod(this, [this, map] {
            setIedByIpMap(map);
        }, Qt::QueuedConnection);
        return;
    }
    m_iedByIp = map;
}

bool Ported61850Server::startServer(const QString &ip, int port, QString *errMsg)
{
    if (state() == Running)
        return true;
    if (state() == Starting) {
        if (errMsg) *errMsg = "61850 服务正在启动中，请稍候";
        return false;
    }

    // 主线程只做快速校验与写配置，耗时部分异步到工作线程执行
    if (port <= 0 || port > 65535) {
        if (errMsg) *errMsg = QString("端口号非法: %1").arg(port);
        return false;
    }
    if (!writeIni(ip, port, errMsg))
        return false;

    setState(Starting);
    QMetaObject::invokeMethod(this, [this, ip, port] {
        doStartServer(ip, port);
    }, Qt::QueuedConnection);
    return true;
}

bool Ported61850Server::writeIni(const QString &ip, int port, QString *errMsg)
{
    const QString iniDir = QCoreApplication::applicationDirPath() + "/../etc";
    if (!QDir().mkpath(iniDir)) {
        if (errMsg) *errMsg = QString("无法创建配置目录: %1").arg(iniDir);
        return false;
    }
    {
        QSettings set(iniDir + "/p61850.ini", QSettings::IniFormat);
        set.beginGroup("MMSServer");
        set.setValue("listen_addr", ip);
        set.setValue("listen_port", port);
        set.setValue("maxConnection", 1000);
        set.setValue("maxMsgSize", 64000);
        set.setValue("maxReqCalling", 10);
        set.setValue("maxReqCalled", 10);
        set.endGroup();
        set.beginGroup("MMS");
        set.setValue("event_wait", 50);
        set.setValue("pdu_size", 1024);
        set.endGroup();
        set.beginGroup("P61850erver");   // 注意：原工程此组名拼写即如此
        set.setValue("maxDataPerReport", 64);
        set.setValue("maxBufferCount", 256);
        set.endGroup();
    }
    return true;
}

void Ported61850Server::doStartServer(const QString &ip, int port)
{
    // 工作线程内执行：加载 SCD 到 P6 数据模型（过滤列表取点表中的 IED）
    if (!m_scdFile.isEmpty() && QFile::exists(m_scdFile)) {
        QStringList filter;
        if (m_pointModel)
            filter = m_pointModel->uniqueIEDNames();
        if (!LoadSCD(m_scdFile, filter)) {
            const QString err = QString("SCD 加载失败: %1").arg(m_scdFile);
            emit errorOccurred(err);
            setState(Stopped);
            return;
        }
        buildRefMap();
        emit eventOccurred(QString("SCD 已加载: %1").arg(m_scdFile));
    } else if (!m_scdFile.isEmpty()) {
        const QString err = QString("SCD 文件不存在: %1").arg(m_scdFile);
        emit errorOccurred(err);
        // 不视为致命错误：仍可启动空服务（与旧实现行为一致）
    }

    // 3. Linux：绑定特权端口(<1024)需 root，走 pkexec 提权绑定，
    //    并把 root 子进程返回的监听 fd 注入 MMSLite gensock 监听。
#ifndef Q_OS_WIN
    if (port > 0 && port < 1024 && !WISCOM::NETWORK::isRoot()) {
        emit eventOccurred(QString("端口 %1 为特权端口，正在请求授权提权绑定...").arg(port));
        QString privErr;
        const qintptr fd = PrivPort::bindPrivilegedPort(
            ip, static_cast<quint16>(port), &privErr);
        if (fd <= 0) {
            const QString err = QString("端口 %1 特权绑定提权失败：%2")
                                    .arg(port)
                                    .arg(privErr.isEmpty() ? "未知原因" : privErr);
            emit errorOccurred(err);
            setState(Stopped);
            return;
        }
        if (sockSetExternalListenSock(static_cast<SOCKET>(fd)) != SD_SUCCESS) {
            const QString err = "监听句柄注入 gensock 失败";
            emit errorOccurred(err);
            setState(Stopped);
            return;
        }
        emit eventOccurred(QString("已通过提权获得端口 %1 监听句柄").arg(port));
    }
#endif

    // 4. 启动 MMSLite 协议栈（绑定 <ip>:<port>，事件线程常驻）
    if (!MMSHandler::GetInstance()->InitServer()) {
        const QString err = "MMS 协议栈初始化失败（端口可能被占用）";
        emit errorOccurred(err);
        setState(Stopped);
        return;
    }

    setState(Running);
    emit eventOccurred(QString("61850 Server 启动: %1:%2").arg(ip).arg(port));
}

void Ported61850Server::stopServer()
{
    if (state() == Stopped)
        return;
    QMetaObject::invokeMethod(this, [this] {
        doStopServer();
    }, Qt::QueuedConnection);
}

void Ported61850Server::doStopServer()
{
    // 通知 MMS 事件线程退出（在工作线程内执行，保证与启动串行）
    if (MMSHandler::GetInstance())
        MMSHandler::GetInstance()->stopThread();
    setState(Stopped);
    emit eventOccurred("61850 Server 已停止");
}

int Ported61850Server::clientCount() const
{
    return 0;   // 远端连接数由协议栈内部管理，暂不统计（保留接口一致性）
}

void *Ported61850Server::BindServer(quint32 remoteip, quint32 localip)
{
    Q_UNUSED(localip);

    // 按远端 IP → IED 名称映射选择数据模型（与旧私有 GetNameList 过滤一致）
    P6IED *ied = nullptr;
    const QString ipStr = QHostAddress(remoteip).toString();
    const QString iedName = m_iedByIp.value(ipStr);
    if (!iedName.isEmpty())
        ied = getP61850Handler()->m_mapNameToIED.value(iedName, nullptr);
    if (!ied && !m_defaultIed.isEmpty())
        ied = getP61850Handler()->m_mapNameToIED.value(m_defaultIed, nullptr);
    if (!ied && !getP61850Handler()->m_lstIED.isEmpty())
        ied = getP61850Handler()->m_lstIED.first();

    if (!ied) {
        qWarning() << "BindServer: 无可用 IED 模型，拒绝关联 from" << ipStr;
        return nullptr;
    }
    emit clientConnected(ipStr);
    emit eventOccurred(QString("Client 连接: %1 (IED=%2)")
                           .arg(ipStr, ied->GetName()));
    return ied;
}

int Ported61850Server::WriteValue(MMSData *data, bool &update, const QVariant &value)
{
    update = true;
    const QString ref = refOfP6Data(data);
    if (ref.isEmpty())
        return MMS_OBJ_UNDEFINED;

    const int row = applyValueToModel(ref, value);
    if (row >= 0) {
        emit mmsWriteReceived(ref, value);
        emit eventOccurred(QString("MMS Write %1 = %2").arg(ref, value.toString()));
        return MMS_DA_OK;
    }
    return MMS_OBJ_UNDEFINED;
}

void Ported61850Server::ControlSelect(MMSData *data, const QVariant &v)
{
    const QString ref = refOfP6Data(data);
    if (!ref.isEmpty())
        emit eventOccurred(QString("遥控 Select %1 = %2").arg(ref, v.toString()));
    // 选择结果由 ControlHandler 状态机上报，此处仅记录
}

void Ported61850Server::ControlOper(MMSData *data, const QVariant &v)
{
    const QString ref = refOfP6Data(data);
    if (ref.isEmpty())
        return;

    // 遥控执行：落地点表 → 转发对点引擎 → 同步 P6 模型触发 Report
    const int row = applyValueToModel(ref, v);
    emit mmsWriteReceived(ref, v);
    emit eventOccurred(QString("遥控 Oper %1 = %2").arg(ref, v.toString()));

    if (row >= 0 && m_pointModel) {
        const Simu61850Point &pt = m_pointModel->pointAt(row);
        onDataChanged(pt.iedName, pt.reference, v, pt.quality);
    }
}

void Ported61850Server::ControlCancel(MMSData *data, const QVariant &v)
{
    const QString ref = refOfP6Data(data);
    if (!ref.isEmpty())
        emit eventOccurred(QString("遥控 Cancel %1 = %2").arg(ref, v.toString()));
}

void Ported61850Server::onDataChanged(const QString &ied, const QString &ref,
                                      const QVariant &value, quint8 quality)
{
    // 从其他线程调用时投递到工作线程（P6 模型由工作线程持有）
    if (QThread::currentThread() != thread()) {
        QMetaObject::invokeMethod(this, [this, ied, ref, value, quality] {
            onDataChanged(ied, ref, value, quality);
        }, Qt::QueuedConnection);
        return;
    }

    Q_UNUSED(ied);
    Q_UNUSED(quality);

    P6Data *data = findP6Data(ref);
    if (!data) {
        qDebug() << "Ported61850: 未找到 P6 节点，忽略" << ref;
        return;
    }
    // 同步 P6 模型并触发 RCB 报告（客户端启用 RptEna 后才会真正上送）
    data->SetValue(value, true);
    {
        QMutexLocker lock(&m_stateMutex);
        ++m_reportCount;
    }
    emit reportSent(ied, ref);
}

void Ported61850Server::buildRefMap()
{
    m_refMap.clear();
    m_defaultIed.clear();
    m_iedNames.clear();

    const auto ieds = getP61850Handler()->m_lstIED;
    for (P6IED *ied : ieds) {
        m_iedNames.append(ied->GetName());
        if (m_defaultIed.isEmpty())
            m_defaultIed = ied->GetName();
        const auto lds = ied->findChildren<P6LD *>();
        for (P6LD *ld : lds) {
            const auto datas = ld->findChildren<P6Data *>();
            for (P6Data *d : datas) {
                if (!d->children().isEmpty())
                    continue;   // 只索引叶子（DA）节点
                const QString key = d->GetFullRef();
                if (!key.isEmpty() && !m_refMap.contains(key))
                    m_refMap.insert(key, d);
            }
        }
    }
    qInfo() << "Ported61850: P6 模型索引建立，叶子节点数 =" << m_refMap.size();
}

P6Data *Ported61850Server::findP6Data(const QString &ref) const
{
    if (m_refMap.isEmpty())
        return nullptr;
    // 1) 直接匹配（本工程引用剥 IED 前缀后即 P6 内部引用）
    auto it = m_refMap.find(ref);
    if (it != m_refMap.end())
        return it.value();
    // 2) 逐 IED 剥前缀匹配
    for (const QString &iedName : m_iedNames) {
        const QString candidate = stripIedPrefix(ref, iedName);
        it = m_refMap.find(candidate);
        if (it != m_refMap.end())
            return it.value();
    }
    // 3) telemeter alias: MV/CMV value leaf is mag.f / cVal.mag.f,
    //    while point tables often write stVal (same habit as status).
    if (ref.contains("$MX$") && ref.endsWith("$stVal")) {
        const QString base = ref.left(ref.size() - QString("$stVal").size());
        const QStringList valueLeaves = { "$mag$f", "$cVal$mag$f" };
        for (const QString &leaf : valueLeaves) {
            const QString alias = base + leaf;
            auto it2 = m_refMap.find(alias);
            if (it2 != m_refMap.end())
                return it2.value();
            for (const QString &iedName : m_iedNames) {
                const QString candidate = stripIedPrefix(alias, iedName);
                it2 = m_refMap.find(candidate);
                if (it2 != m_refMap.end())
                    return it2.value();
            }
        }
    }
    return nullptr;
}

QString Ported61850Server::refOfP6Data(MMSData *data) const
{
    // MMSData 非 QObject，无法 qobject_cast；P6Data 多继承自 QObject+MMSData，
    // 且协议栈回调传入的 user_info 恒为 P6Data*，dynamic_cast 安全。
    P6Data *d = dynamic_cast<P6Data *>(data);
    if (!d)
        return QString();
    const QString p6Ref = d->GetFullRef();
    if (p6Ref.isEmpty())
        return QString();
    // P6 引用 → 本工程引用：前缀 IED 名。优先用点表里存在的引用形式。
    if (m_pointModel) {
        const auto &points = m_pointModel->points();
        for (const Simu61850Point &pt : points) {
            if (stripIedPrefix(pt.reference, pt.iedName) == p6Ref)
                return pt.reference;
        }
    }
    // 找不到点表行时退化为 IED 前缀 + P6 引用（IED 名取自数据所属 IED）
    const QString iedName = d->GetIEDName();
    return iedName + p6Ref;
}

int Ported61850Server::applyValueToModel(const QString &ref, const QVariant &value)
{
    if (!m_pointModel)
        return -1;
    const int row = m_pointModel->findRowByRef(ref);
    if (row < 0)
        return -1;
    const Simu61850Point &pt = m_pointModel->pointAt(row);
    if (pt.pointType == 1) {
        bool b = value.toBool();
        if (!value.canConvert<bool>() && value.canConvert<int>())
            b = value.toInt() != 0;
        m_pointModel->setYXValue(row, b);
    } else if (pt.pointType == 2) {
        m_pointModel->setYCSimValue(row, value.toDouble());
    } else {
        m_pointModel->setCurrentValue(row, value);
    }
    return row;
}

void Ported61850Server::setState(ServerState s)
{
    {
        QMutexLocker lock(&m_stateMutex);
        if (m_state == s)
            return;
        m_state = s;
    }
    emit stateChanged(s);
}

Ported61850Server::ServerState Ported61850Server::state() const
{
    QMutexLocker lock(&m_stateMutex);
    return m_state;
}

quint32 Ported61850Server::reportCount() const
{
    QMutexLocker lock(&m_stateMutex);
    return m_reportCount;
}
