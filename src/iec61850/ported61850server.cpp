#ifdef _WIN32
// 必须先于任何 Qt/Windows 头文件包含 winsock2.h，避免与 windows.h 内的
// winsock.h 重复定义（gensock2.h 依赖 winsock2.h）。
#include <winsock2.h>
#endif

#include "ported61850server.h"

#include <QCoreApplication>
#include <QBitArray>
#include <QDir>
#include <QFile>
#include <QHostAddress>
#include <QMetaObject>
#include <QMutexLocker>
#include <QPointer>
#include <QSettings>
#include <QSemaphore>
#include <QSharedPointer>
#include <QThread>
#include <QtDebug>

#include "mmshandler.h"
#include "mmsserver.h"
#include "p6data.h"
#include "p61850handler.h"
#include "gensock2.h"
#include "tp0_sock.h"
#include "privport.h"
#include "include/networkhelper.h"

#include "logging/logcategories.h"

namespace {
QMutex g_trafficReceiversMutex;
QList<QPointer<Ported61850Server>> g_trafficReceivers;

/// 本工程 reference 剥掉 "<IED>" 前缀得到 P6 内部引用（LD/LN$FC$DO$DA）
QString stripIedPrefix(const QString &ref, const QString &ied)
{
    if (!ied.isEmpty() && ref.startsWith(ied))
        return ref.mid(ied.size());
    return ref;
}

/// 是否为"值叶子"：P6 叶子节点中真正的数据值节点（stVal/mag.f/setMag.f...），
/// 区别于品质/时标等附属节点（$q/$t/$ctlModel...）——前缀回退匹配时优先选值叶子
bool isValueLeaf(const QString &key)
{
    return key.endsWith("$stVal") || key.endsWith("$mag$f")
        || key.endsWith("$setMag$f") || key.endsWith("$cVal$mag$f")
        || key.endsWith("$posVal") || key.endsWith("$val");
}

/// 61850 MMS 原始报文流量钩子：由 SISCO RFC1006 传输层（tp0_socks.c）
/// 在每个完整 TPKT 帧收发后回调（后台协议栈服务线程），转为
/// log.comm.packet.mms 报文日志。回调为静态函数（不捕获 this），
/// 服务实例销毁后依然安全；报文 hex 过大时由 QLoggingCategory 规则过滤。
void onMmsTraffic(const char *direction, const unsigned char *data, int len)
{
    if (!data || len <= 0)
        return;
    const QByteArray raw(reinterpret_cast<const char *>(data), len);
    qCInfo(logCommPacketMms, "%s %s", direction,
           qUtf8Printable(raw.toHex(' ').toUpper()));

    // 协议栈只提供一个全局流量钩子，因此在此分发给当前存活的服务实例。
    // 持锁期间仅发射信号，确保实例析构注销与回调不会交叉访问悬空对象。
    QMutexLocker locker(&g_trafficReceiversMutex);
    const bool sent = QByteArray(direction).toUpper().startsWith("TX");
    for (const QPointer<Ported61850Server> &receiver : g_trafficReceivers) {
        if (!receiver)
            continue;
        if (sent)
            emit receiver->frameSent(raw);
        else
            emit receiver->frameReceived(raw);
    }
}
} // namespace

Ported61850Server::Ported61850Server(QObject *parent)
    : P61850Server(nullptr, parent)
{
    {
        QMutexLocker locker(&g_trafficReceiversMutex);
        g_trafficReceivers.append(this);
    }
    // 注册 RFC1006 传输层报文流量钩子，将 MMS 原始帧写入 log.comm.packet.mms
    np_set_traffic_hook(onMmsTraffic);

    // 客户端断开（协议栈回调线程）→ 转发为 Qt 信号；
    // 断开时按 IP 反查绑定的 IED，随信号一起上报（供 IED 树状态联动）
    connect(this, &MMSServer::DisConnected, this, [this](void *client) {
        const QString ip = MMSHandler::GetInstance()->GetIpOfNetInfo(
            static_cast<MVL_NET_INFO *>(client));
        QString iedName;
        auto it = m_clientIedMap.find(ip);
        if (it != m_clientIedMap.end() && !it.value().isEmpty()) {
            iedName = it.value().takeLast();
            if (it.value().isEmpty())
                m_clientIedMap.erase(it);
        }
        emit clientDisconnected(ip, iedName);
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
    {
        QMutexLocker locker(&g_trafficReceiversMutex);
        g_trafficReceivers.removeAll(this);
    }
    // 正常所有者会在释放前调用 shutdownAndWait()。保留析构兜底，防止测试或
    // 未来调用方遗漏显式关停；失败时记录严重错误，便于定位生命周期违规。
    if (m_worker.isRunning() && !shutdownAndWait(10000))
        qCritical() << "Ported61850Server 析构前协议线程未能安全退出";
}

bool Ported61850Server::shutdownAndWait(int timeoutMs)
{
    if (!m_worker.isRunning())
        return true;
    if (QThread::currentThread() == &m_worker) {
        qCritical() << "shutdownAndWait 不能在 61850 工作线程内等待自身";
        return false;
    }

    QThread *ownerThread = QThread::currentThread();
    const auto completed = QSharedPointer<QSemaphore>::create(0);
    const bool accepted = QMetaObject::invokeMethod(this, [this, ownerThread, completed] {
        // 与 SCD 加载、MMS DoEvent 同线程串行，确保不会并发拆除 ACSE 连接。
        doStopServer();
        m_stopPending.storeRelaxed(0);

        // P61850Handler 与 MMSHandler 都是本对象的 QObject 子对象；迁移父对象时
        // Qt 会将整棵对象树一起迁移，不能单独 moveToThread（会触发 parent 警告）。
        moveToThread(ownerThread);
        // 清空仍滞留在工作线程队列、捕获 this 的元调用：信号量释放后调用方
        // 可能立即析构本对象，滞留事件再执行会触碰已释放内存（在接收者
        // 所属线程内调用 removePostedEvents 是 Qt 认可的安全用法）
        QCoreApplication::removePostedEvents(this, QEvent::MetaCall);
        completed->release();
    }, Qt::QueuedConnection);
    if (!accepted || !completed->tryAcquire(1, qMax(1, timeoutMs))) {
        qCritical() << "61850 协议栈未在限定时间内完成关停";
        return false;
    }

    m_worker.quit();
    if (!m_worker.wait(qMax(1, timeoutMs))) {
        qCritical() << "61850 工作线程未在限定时间内退出";
        return false;
    }
    return true;
}

void Ported61850Server::setIedFilter(const QStringList &filter)
{
    if (QThread::currentThread() != thread()) {
        QMetaObject::invokeMethod(this, [this, filter] {
            setIedFilter(filter);
        }, Qt::QueuedConnection);
        return;
    }
    m_iedFilter = filter;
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
    // 停止是异步受理的：若停止尚未在工作线程执行完（m_stopPending），
    // 视为需要重启（排队先后保证停止先于本次启动执行），否则正在运行的
    // 服务直接返回成功，避免 "停止中点击启动被静默吞掉"。
    if (state() == Running && !m_stopPending.loadRelaxed())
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
        // 若停止尚未执行完，先完成停止（停止/启动的排队顺序保证状态一致）
        if (m_stopPending.loadRelaxed()) {
            doStopServer();
            m_stopPending.storeRelaxed(0);
        }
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
    // 工作线程内执行：加载 SCD 到 P6 数据模型（按启动前设置的 IED 过滤列表）
    if (!m_scdFile.isEmpty() && QFile::exists(m_scdFile)) {
        if (!LoadSCD(m_scdFile, m_iedFilter)) {
            const QString err = QString("SCD 加载失败: %1").arg(m_scdFile);
            emit errorOccurred(err);
            setState(Stopped);
            return;
        }
        buildRefMap();
        collectDoDescs();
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
    // 标记"停止已受理"，防止停止完成前用户立即启动被误判为"已在运行"
    m_stopPending.storeRelaxed(1);
    QMetaObject::invokeMethod(this, [this] {
        doStopServer();
        m_stopPending.storeRelaxed(0);
    }, Qt::QueuedConnection);
}

void Ported61850Server::doStopServer()
{
    // 通知 MMS 事件线程退出（在工作线程内执行，保证与启动串行）
    if (MMSHandler::GetInstance())
        MMSHandler::GetInstance()->stopThread();
    // 服务停止后客户端连接全部失效，清空绑定记录避免下次启动残留
    m_clientIedMap.clear();
    // 协议栈停止后 P6 模型随下次启动重建：清空节点索引，停止期间滞留的
    // 查找只会得到 nullptr（安全丢弃），不会触碰失效指针
    m_refMap.clear();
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
    // 同一远端 IP 可建立多个 association，逐连接保存，断开时保留其余连接。
    m_clientIedMap[ipStr].append(ied->GetName());
    emit clientConnected(ipStr, ied->GetName());
    emit eventOccurred(QString("Client 连接: %1 (IED=%2)")
                           .arg(ipStr, ied->GetName()));
    return ied;
}

int Ported61850Server::WriteValue(MMSData *data, bool &update, const QVariant &value)
{
    // update 必须保持 true：P6Data::WriteValue 中 `if(update) m_value = v;`
    // 决定值是否写入 P6 数据模型，置 false 会导致主站 Write 成功（81 00）
    // 但 Read 读回旧值。注意：有 m_handler 的节点（定值 SettingHandler、
    // RCB ReportHandler 等）不经过本回调，崩溃排查需沿 handler 链定位。
    update = true;
    // 协议栈回调传入的 user_info 恒为 P6Data*，dynamic_cast 安全
    P6Data *d = dynamic_cast<P6Data *>(data);
    if (!d)
        return MMS_OBJ_UNDEFINED;
    const QString p6Ref = d->GetFullRef();
    if (p6Ref.isEmpty())
        return MMS_OBJ_UNDEFINED;

    // MMS 工作线程不得直接读写 UI 线程的点表模型（数据竞争）：
    // 投递到主线程，由控制器落地点表后再回写 P6 模型并触发 RCB 报告。
    emit mmsWriteRequested(p6Ref, value);
    return MMS_DA_OK;
}

void Ported61850Server::ControlSelect(MMSData *data, const QVariant &v)
{
    P6Data *d = dynamic_cast<P6Data *>(data);
    const QString p6Ref = d ? d->GetFullRef() : QString();
    if (!p6Ref.isEmpty())
        emit eventOccurred(QString("遥控 Select %1 = %2").arg(p6Ref, v.toString()));
    // 上报选择结果：把 ControlHandler 状态机从 WaitForSelection 推进到 Ready。
    // 否则后续 Oper 会因 AddCause_Object_not_selected 被拒（加强安全型遥控
    // 必须先选择后执行），遥控链路将永远无法落地。
    ControlSelectResult(data, MMS_DA_OK, true, AddCause_Unknown);
}

void Ported61850Server::ControlOper(MMSData *data, const QVariant &v)
{
    P6Data *d = dynamic_cast<P6Data *>(data);
    if (!d)
        return;
    const QString p6Ref = d->GetFullRef();
    if (p6Ref.isEmpty())
        return;

    // Oper 是整包结构（ctlVal/origin/ctlNum/T/...）。点表落地与对点引擎需要的是
    // 期望结果值：遥控取 ctlVal（bool 合/分），遥调取 setMag.f（double 设定值），
    // 直接对整包 toBool()/toDouble() 会恒得 false/0.0。
    const QVariantMap oper = v.toMap();
    QVariant land = v;
    if (oper.contains("ctlVal"))
        land = oper.value("ctlVal");
    else if (oper.contains("setMag"))
        land = oper.value("setMag").toMap().value("f");

    // 遥控执行：投递到主线程落地点表 → 对点引擎 → 回写 P6 模型触发 Report
    emit mmsWriteRequested(p6Ref, land);
    emit eventOccurred(QString("遥控 Oper %1 = %2").arg(p6Ref, land.toString()));
}

void Ported61850Server::ControlCancel(MMSData *data, const QVariant &v)
{
    P6Data *d = dynamic_cast<P6Data *>(data);
    const QString p6Ref = d ? d->GetFullRef() : QString();
    if (!p6Ref.isEmpty())
        emit eventOccurred(QString("遥控 Cancel %1 = %2").arg(p6Ref, v.toString()));
}

bool Ported61850Server::onDataChanged(const QString &ied, const QString &ref,
                                      const QVariant &value, quint8 quality,
                                      const QDateTime &timestamp)
{
    // 从其他线程调用时投递到工作线程（P6 模型由工作线程持有）
    if (QThread::currentThread() != thread()) {
        bool updated = false;
        QMetaObject::invokeMethod(this, [this, ied, ref, value, quality, timestamp, &updated] {
            updated = onDataChanged(ied, ref, value, quality, timestamp);
        }, Qt::BlockingQueuedConnection);
        return updated;
    }

    // 停止/停止受理中：P6 模型与 RCB 报告链可能已释放或正在拆除，
    // 滞留队列的数据更新必须丢弃，否则触碰已释放的协议栈资源会直接崩溃
    if (m_stopPending.loadRelaxed() || state() != Running) {
        emit eventOccurred(QString("服务未运行，丢弃数据更新：%1").arg(ref));
        return false;
    }

    P6Data *data = findP6Data(ref);
    if (!data) {
        emit errorOccurred(QString("P6 模型未找到 Reference，未发送：%1").arg(ref));
        return false;
    }
    // 品质同步：模型品质字节为内部约定（bit5=BAD，非 IEC 104 QDS 位序），映射为
    // IEC 61850 Quality（validity=invalid 时置 bit0），写入 $q 节点
    // 并触发 QCHG，使主站收到的 Report 携带 BAD/GOOD 品质。
    // GetQData 返回 MMSData*（非 QObject），P6Data 多继承自 QObject+MMSData，
    // 用 dynamic_cast 下转（基类多态）。
    P6Data *qNode = dynamic_cast<P6Data *>(data->GetQData());
    if (qNode) {
        QBitArray q(2, false);       // 2 字节 BitString（61850 Quality）
        if (quality & 0x20)          // 内部约定 bit5=BAD → 61850 validity=invalid
            q.setBit(0, true);
        qNode->SetValue(q, true);
    }
    // 若目标 CDC 带 t 属性，则同步 104 源时标；无源时标时使用本机接收时间。
    P6Data *timeNode = dynamic_cast<P6Data *>(data->GetTimeData());
    if (timeNode)
        timeNode->SetValue(timestamp.isValid() ? timestamp : QDateTime::currentDateTime(), true);
    // 同步 P6 模型并触发 RCB 报告（客户端启用 RptEna 后才会真正上送）
    data->SetValue(value, true);
    {
        QMutexLocker lock(&m_stateMutex);
        ++m_reportCount;
    }
    emit reportSent(ied, ref);
    return true;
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

void Ported61850Server::collectDoDescs()
{
    // 遍历 P6 模型收集 DO 级（有子节点）节点的中文描述：
    // 叶子（DA）的 GetDesc() 是全链拼接（IED_LD_LN_DO_DA），
    // 最后一段是 DA 描述；DO 节点最后一段即 DOI 描述（如"检修状态"），
    // 与客户端（MMS 召唤）显示一致。启动后只读，供点表名称列使用。
    m_doDescs.clear();
    const auto ieds = getP61850Handler()->m_lstIED;
    for (P6IED *ied : ieds) {
        const auto lds = ied->findChildren<P6LD *>();
        for (P6LD *ld : lds) {
            const auto datas = ld->findChildren<P6Data *>();
            for (P6Data *d : datas) {
                if (d->children().isEmpty())
                    continue;                       // 只要 DO 级节点
                const QString ref = d->GetFullRef();
                const QString desc = d->GetDesc().section('_', -1);
                if (ref.isEmpty() || desc.isEmpty())
                    continue;
                if (!m_doDescs.contains(ref))
                    m_doDescs.insert(ref, desc);
            }
        }
    }
}

P6Data *Ported61850Server::findP6Data(const QString &ref) const
{
    if (m_refMap.isEmpty())
        return nullptr;

    // ---- 引用归一化 ----
    // 点表与 P6 引用存在多种写法差异（IED前缀/点号 vs $ 分隔/DA 层级），
    // 先归一化生成变体（去尾$、点号转$、剥 IED 前缀），再逐变体按
    // 精确 → 常见值叶子后缀 → MX别名 → 前缀兜底 四层匹配，
    // 保证 P6 模型存在的点都能命中（不再受单一格式限制）
    QString base = ref;
    while (base.endsWith('$'))
        base.chop(1);                       // FCDA 无 daName 时点表引用带尾 $
    QStringList variants;
    variants << base;
    const QString dotted = QString(base).replace('.', '$');   // SDO：PPV.phsAB → PPV$phsAB
    if (dotted != base)
        variants << dotted;
    for (const QString &iedName : m_iedNames) {
        const QString stripped = stripIedPrefix(base, iedName);
        if (!variants.contains(stripped))
            variants << stripped;
        const QString strippedDotted = stripIedPrefix(dotted, iedName);
        if (strippedDotted != stripped && !variants.contains(strippedDotted))
            variants << strippedDotted;
    }

    const QStringList valueLeaves = { "$stVal", "$mag$f", "$setMag$f", "$cVal$mag$f", "$posVal" };

    for (const QString &v : qAsConst(variants)) {
        // 1) 精确匹配
        auto it = m_refMap.find(v);
        if (it != m_refMap.end())
            return it.value();

        // 2) 常见值叶子后缀：DO 级/结构级引用补全 stVal/mag.f/setMag.f/...
        for (const QString &leaf : valueLeaves) {
            it = m_refMap.find(v + leaf);
            if (it != m_refMap.end())
                return it.value();
        }

        // 3) MX 遥测别名：点表写 stVal ↔ P6 值叶子 mag.f / cVal.mag.f
        if (v.contains("$MX$") && v.endsWith("$stVal")) {
            const QString base2 = v.left(v.size() - QString("$stVal").size());
            for (const QString &leaf : { "$mag$f", "$cVal$mag$f" }) {
                it = m_refMap.find(base2 + leaf);
                if (it != m_refMap.end())
                    return it.value();
            }
        }

        // 4) 前缀兜底：引用为 DO/结构级（P6 叶子以其为前缀）→ 取第一个值叶子
        for (auto it2 = m_refMap.lowerBound(v); it2 != m_refMap.end(); ++it2) {
            if (!it2.key().startsWith(v))
                break;
            if (isValueLeaf(it2.key()))
                return it2.value();
        }
    }
    return nullptr;
}

bool Ported61850Server::hasP6Data(const QString &ref) const
{
    if (QThread::currentThread() == thread())
        return findP6Data(ref) != nullptr;
    bool found = false;
    // m_refMap 属于 61850 工作线程，正式转发前同步确认，避免 Qt 点表存在但
    // P6 协议模型无对应节点时仍显示“模型已更新”。
    QMetaObject::invokeMethod(const_cast<Ported61850Server *>(this),
        [this, ref, &found]() { found = findP6Data(ref) != nullptr; },
        Qt::BlockingQueuedConnection);
    return found;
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
