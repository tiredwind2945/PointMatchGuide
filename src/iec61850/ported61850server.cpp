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
#include <QSettings>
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
}

Ported61850Server::~Ported61850Server()
{
    stopServer();
}

void Ported61850Server::setPointModel(Simu61850Model *model)
{
    m_pointModel = model;
}

void Ported61850Server::setScdFile(const QString &path)
{
    m_scdFile = path;
}

bool Ported61850Server::startServer(const QString &ip, int port, QString *errMsg)
{
    if (m_state == Running)
        return true;

    setState(Starting);

    // 1. 写运行时配置文件（<appDir>/../etc/p61850.ini）：
    //    MMSLite 栈与 P61850Handler 均从该文件读取监听地址/端口等参数。
    const QString iniDir = QCoreApplication::applicationDirPath() + "/../etc";
    QDir().mkpath(iniDir);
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

    // 2. 加载 SCD 到 P6 数据模型（过滤列表取点表中的 IED，保证全部加载）
    if (!m_scdFile.isEmpty() && QFile::exists(m_scdFile)) {
        QStringList filter;
        if (m_pointModel)
            filter = m_pointModel->uniqueIEDNames();
        if (!LoadSCD(m_scdFile, filter)) {
            const QString err = QString("SCD 加载失败: %1").arg(m_scdFile);
            if (errMsg) *errMsg = err;
            emit errorOccurred(err);
            setState(Stopped);
            return false;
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
                                    .arg(port, privErr.isEmpty() ? "未知原因" : privErr);
            if (errMsg) *errMsg = err;
            emit errorOccurred(err);
            setState(Stopped);
            return false;
        }
        if (sockSetExternalListenSock(static_cast<SOCKET>(fd)) != SD_SUCCESS) {
            const QString err = "监听句柄注入 gensock 失败";
            if (errMsg) *errMsg = err;
            emit errorOccurred(err);
            setState(Stopped);
            return false;
        }
        emit eventOccurred(QString("已通过提权获得端口 %1 监听句柄").arg(port));
    }
#endif

    // 4. 启动 MMSLite 协议栈（绑定 <ip>:<port>，事件线程常驻）
    if (!MMSHandler::GetInstance()->InitServer()) {
        const QString err = "MMS 协议栈初始化失败（端口可能被占用）";
        if (errMsg) *errMsg = err;
        emit errorOccurred(err);
        setState(Stopped);
        return false;
    }

    setState(Running);
    emit eventOccurred(QString("61850 Server 启动: %1:%2").arg(ip).arg(port));
    return true;
}

void Ported61850Server::stopServer()
{
    if (m_state == Stopped)
        return;
    // 通知事件线程退出（MMSHandler 析构/重启时等待线程结束）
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
    Q_UNUSED(ied);
    Q_UNUSED(quality);

    P6Data *data = findP6Data(ref);
    if (!data) {
        qDebug() << "Ported61850: 未找到 P6 节点，忽略" << ref;
        return;
    }
    // 同步 P6 模型并触发 RCB 报告（客户端启用 RptEna 后才会真正上送）
    data->SetValue(value, true);
    ++m_reportCount;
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
    if (m_state == s)
        return;
    m_state = s;
    emit stateChanged(s);
}
