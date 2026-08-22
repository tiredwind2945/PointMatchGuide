#include "iec104client.h"
#include "iec104worker.h"
#include "logging/logcategories.h"
#include <QDebug>
#include <cstring>

// ================= 构造 / 析构 =================
Iec104Client::Iec104Client(QObject *parent)
    : QObject(parent)
{
    // 工作线程：承载 lib60870 threadless 连接轮询（阻塞 connect 与全部库回调都在该线程）
    m_thread = new QThread(this);
    m_thread->setObjectName(QStringLiteral("iec104_worker"));
    m_worker = new Iec104Worker();
    m_worker->moveToThread(m_thread);
    // 线程结束时在 worker 自身线程内回收对象（QThread::finish 会处理 deferred delete），
    // 避免在析构函数里跨线程 delete 触发 Qt 断言（"Cannot send events to objects owned
    // by a different thread"）。
    connect(m_thread, &QThread::finished, m_worker, &QObject::deleteLater);
    // worker 先释放 lib60870 资源，完成后再退出线程事件循环。
    // quit() 是线程安全的；使用 DirectConnection 避免主线程 wait() 时信号无法投递。
    connect(m_worker, &Iec104Worker::shutdownFinished,
            m_thread, &QThread::quit, Qt::DirectConnection);

    // worker 信号 → 本类槽（自动队列连接，跨线程安全）
    connect(m_worker, &Iec104Worker::connectionEvent,
            this, &Iec104Client::onWorkerConnectionEvent);
    connect(m_worker, &Iec104Worker::asduReceived,
            this, &Iec104Client::onWorkerAsduReceived);
    connect(m_worker, &Iec104Worker::connectFailed,
            this, &Iec104Client::onWorkerConnectFailed);
    connect(m_worker, &Iec104Worker::frameSent,
            this, &Iec104Client::onFrameSent);
    connect(m_worker, &Iec104Worker::frameReceived,
            this, &Iec104Client::onFrameReceived);
    // TESTFR_CON 转发为可见事件（库内部已处理心跳，业务层仅作提示）
    connect(m_worker, &Iec104Worker::testFrameConfirmed,
            this, [this]() { emit eventOccurred("收到测试帧确认"); });
    // 发送失败（发送窗口已满等）：提示，避免命令/数据帧被静默丢弃
    connect(m_worker, &Iec104Worker::sendFailed,
            this, [this]() { emit eventOccurred("发送失败（发送窗口已满或连接不可用，帧被丢弃）"); });

    // 重连定时器 5s（异常断开后自动重连）
    m_reconnectTimer.setInterval(5000);
    m_reconnectTimer.setSingleShot(true);
    connect(&m_reconnectTimer, &QTimer::timeout, this, &Iec104Client::onReconnectTimeout);

    // 总召超时 30s
    m_giTimer.setSingleShot(true);
    m_giTimer.setInterval(30000);
    connect(&m_giTimer, &QTimer::timeout, this, &Iec104Client::onGITimeout);

    // 遥控/遥调命令确认超时（默认 5000ms，可经 setCommandTimeoutMs 配置）
    m_cmdTimer.setSingleShot(true);
    m_cmdTimer.setInterval(m_cmdTimeoutMs);
    connect(&m_cmdTimer, &QTimer::timeout, this, &Iec104Client::onCommandTimeout);

    m_thread->start();
}

Iec104Client::~Iec104Client()
{
    if (m_thread && m_thread->isRunning()) {
        // 异步进入 worker 线程清理；shutdownFinished 只有在资源完全释放后才触发 quit。
        // 不使用 BlockingQueuedConnection，避免关闭窗口时主线程与 worker 互等。
        qCInfo(logComm, "IEC104 client shutdown requested");
        QMetaObject::invokeMethod(m_worker, "shutdown", Qt::QueuedConnection);
        m_thread->wait();
        qCInfo(logComm, "IEC104 client shutdown completed");
    }
    // 线程已停止，worker 对象已由 QThread::finished → deleteLater 在自身线程释放；
    // 此处只清空指针，不再跨线程 delete（避免 Qt 线程归属断言）
    m_worker = nullptr;
}

// ================= 连接管理 =================
void Iec104Client::connectTo(const QString &ip, int port)
{
    m_remoteIp = ip;
    m_remotePort = port;
    m_userDisconnect = false;   // 新连接请求，取消主动断开标记
    reset();
    setState(Connecting);
    emit eventOccurred(QString("连接 %1:%2 ...").arg(ip).arg(port));
    // 工作线程中建立连接（阻塞 connect，超时受 APCI T0=3s 控制）
    QMetaObject::invokeMethod(m_worker, "startConnection", Qt::QueuedConnection,
                              Q_ARG(QString, ip), Q_ARG(int, port),
                              Q_ARG(QString, m_localIp));
}

void Iec104Client::disconnect()
{
    m_userDisconnect = true;    // 标记主动断开：worker 抑制 CLOSED，避免触发自动重连
    m_reconnectTimer.stop();
    reset();
    setState(Disconnected);
    emit eventOccurred("断开连接");
    QMetaObject::invokeMethod(m_worker, "stopConnection", Qt::QueuedConnection);
}

void Iec104Client::reconnect()
{
    disconnect();
    connectTo(m_remoteIp, m_remotePort);
}

// ================= 104 操作命令 =================
void Iec104Client::sendGeneralInterrogation()
{
    QByteArray a;
    a.append(char(C_IC_NA_1));           // TI
    a.append(char(1));                   // VSQ
    a.append(char(COT_ACT));             // COT: 激活
    a.append(char(0));                   // COT 高字节（OA，恒 0）
    a.append(char(m_asduAddr & 0xFF));   // 公共地址低
    a.append(char((m_asduAddr >> 8) & 0xFF)); // 公共地址高
    a.append(char(0));                   // IOA 低
    a.append(char(0));                   // IOA 中
    a.append(char(0));                   // IOA 高
    a.append(char(0x14));                // QOI = 20 (总召唤)

    sendAsdu(a);
    m_giTimer.start();
    emit generalInterrogationStarted();
    emit eventOccurred("发送总召");
}

void Iec104Client::sendClockSync()
{
    QByteArray a;
    a.append(char(C_CS_NA_1));           // TI
    a.append(char(1));                   // VSQ
    a.append(char(COT_ACT));             // COT
    a.append(char(0));                   // COT 高字节（OA，恒 0）
    a.append(char(m_asduAddr & 0xFF));   // 公共地址低
    a.append(char((m_asduAddr >> 8) & 0xFF)); // 公共地址高
    a.append(char(0));                   // IOA = 0
    a.append(char(0));
    a.append(char(0));

    // CP56Time2a：当前本地时间（ms = second*1000 + msec），与自研实现逐字节一致
    QDateTime now = QDateTime::currentDateTime();
    // 毫秒值最大 59999（59s*1000+999），int16 放不下；
    // 用 quint16 避免窄化转换依赖编译器截断行为
    quint16 ms = static_cast<quint16>(now.time().second() * 1000 + now.time().msec());
    a.append(char(ms & 0xFF));                       // 毫秒低
    a.append(char((ms >> 8) & 0xFF));                // 毫秒高
    a.append(char(now.time().minute()));              // 分钟
    a.append(char(now.time().hour()));                // 小时
    // 星期：Qt dayOfWeek() 1=周一…7=周日，与 CP56Time2a 定义一致；
    // 直接用原值，周日必须是 7（取模会把 7 变成 0=“不采用”）
    a.append(char((now.date().dayOfWeek() & 0x07)   // 星期(低3位)
               | ((now.date().day() & 0x1F) << 3)));      // 日(高5位)
    a.append(char(now.date().month()));              // 月
    a.append(char(now.date().year() % 100));          // 年

    sendAsdu(a);
    emit eventOccurred("发送时钟同步");
}

void Iec104Client::sendTestFrame()
{
    QMetaObject::invokeMethod(m_worker, "sendTestFrame", Qt::QueuedConnection);
    emit eventOccurred("发送测试帧");
}

void Iec104Client::sendLinkReset()
{
    // 防重入：链路复位流程未完成前忽略重复点击，
    // 避免连续 STOPDT_ACT 导致第二个 STOPDT_CON 到达时链路停在 INACTIVE
    if (m_linkResetPending)
        return;
    m_linkResetPending = true;
    QMetaObject::invokeMethod(m_worker, "sendStopDT", Qt::QueuedConnection);
    emit eventOccurred("发送链路复位（停止数据）");
}

// ================= 遥信遥测 =================
void Iec104Client::sendYX(quint32 ioa, bool on, quint8 cot)
{
    QByteArray a;
    a.append(char(M_SP_NA_1));           // TI
    a.append(char(1));                   // VSQ
    a.append(char(cot));                 // COT: 由调用方指定（默认自发）
    a.append(char(0));                   // COT 高字节（OA，恒 0）
    a.append(char(m_asduAddr & 0xFF));   // 公共地址低
    a.append(char((m_asduAddr >> 8) & 0xFF)); // 公共地址高
    a.append(char(ioa & 0xFF));
    a.append(char((ioa >> 8) & 0xFF));
    a.append(char((ioa >> 16) & 0xFF));  // IOA 高字节（24 位）
    a.append(char(on ? 1 : 0));          // SPI
    a.append(char(0));                   // QDS: 品质描述符

    sendAsdu(a);
    emit eventOccurred(QString("发送遥信 IOA=%1 值=%2").arg(ioa).arg(on ? "合" : "分"));
}

void Iec104Client::sendYC(quint32 ioa, float value, quint8 cot)
{
    QByteArray a;
    a.append(char(M_ME_NC_1));           // TI: 短浮点遥测
    a.append(char(1));                   // VSQ
    a.append(char(cot));                 // COT: 由调用方指定（默认自发）
    a.append(char(0));                   // COT 高字节（OA，恒 0）
    a.append(char(m_asduAddr & 0xFF));   // 公共地址低
    a.append(char((m_asduAddr >> 8) & 0xFF)); // 公共地址高
    a.append(char(ioa & 0xFF));
    a.append(char((ioa >> 8) & 0xFF));
    a.append(char((ioa >> 16) & 0xFF));  // IOA 高字节（24 位）

    // IEEE 754 32-bit float (小端序)
    quint32 raw;
    memcpy(&raw, &value, sizeof(raw));
    a.append(char(raw & 0xFF));
    a.append(char((raw >> 8) & 0xFF));
    a.append(char((raw >> 16) & 0xFF));
    a.append(char((raw >> 24) & 0xFF));

    a.append(char(0));  // QDS: 品质
    sendAsdu(a);
    emit eventOccurred(QString("发送遥测 IOA=%1 值=%2").arg(ioa).arg(value, 0, 'f', 2));
}

// ================= 遥控/遥调（命令状态机）==================
// 所有遥控/遥调命令均走统一状态机：单飞（一次只等一条确认）+ 确认超时 + 排队。
// UI 单步命令（sendRemoteSelect 等）忙时直接拒绝；对点引擎串联命令（sendRemoteControl/
// sendSetpoint）忙时自动排队，避免自动化链路丢命令。

bool Iec104Client::sendRemoteSelect(quint32 ioa, bool close)
{
    CmdStep s;
    s.type = C_SC_NA_1;
    s.ioa = ioa;
    s.close = close;
    s.select = true;   // S/E=1：选择/预置
    return startCommand({s}, true);
}

bool Iec104Client::sendRemoteExecute(quint32 ioa, bool close)
{
    CmdStep s;
    s.type = C_SC_NA_1;
    s.ioa = ioa;
    s.close = close;
    s.select = false;  // S/E=0：执行
    return startCommand({s}, true);
}

bool Iec104Client::sendRemoteCancel(quint32 ioa, quint8 type)
{
    // 撤销允许抢占在途命令：仅当存在同 IOA、同类型的待确认遥控/遥调时，
    // 直接把当前在途步骤替换为撤销步骤（COT=撤销），等待撤销确认
    if (m_cmdBusy && m_cmdCurrent.type == type && m_cmdCurrent.ioa == ioa
        && !m_cmdCurrent.deactivate) {
        m_cmdTimer.stop();
        m_cmdQueue.clear();
        CmdStep s;
        s.type = type;
        s.ioa = ioa;
        s.deactivate = true;
        s.silent = m_cmdCurrent.silent;
        m_cmdCurrent = s;
        m_cmdTimer.start();
        sendCmdStep(s);
        return true;
    }

    CmdStep s;
    s.type = type;
    s.ioa = ioa;
    s.deactivate = true;   // COT=撤销，SCO DCS=0、S/E=0
    return startCommand({s}, true);
}

bool Iec104Client::sendRemoteControl(quint32 ioa, bool close)
{
    CmdStep sel, exe;
    sel.type = C_SC_NA_1; sel.ioa = ioa; sel.close = close; sel.select = true;
    exe.type = C_SC_NA_1; exe.ioa = ioa; exe.close = close; exe.select = false;
    sel.silent = true;
    exe.silent = true;
    return startCommand({sel, exe}, false);
}

bool Iec104Client::sendSetpointCommand(quint32 ioa, float value, bool select)
{
    CmdStep s;
    s.type = C_SE_NC_1;
    s.ioa = ioa;
    s.value = value;
    s.select = select;   // S/E=1 预置 / S/E=0 执行
    return startCommand({s}, true);
}

bool Iec104Client::sendSetpoint(quint32 ioa, float value)
{
    CmdStep pre, exe;
    pre.type = C_SE_NC_1; pre.ioa = ioa; pre.value = value; pre.select = true;
    exe.type = C_SE_NC_1; exe.ioa = ioa; exe.value = value; exe.select = false;
    pre.silent = true;
    exe.silent = true;
    return startCommand({pre, exe}, false);
}

// 入队并启动状态机；rejectIfBusy=true 时通道繁忙直接失败（返回 false）
bool Iec104Client::startCommand(const QList<CmdStep> &steps, bool rejectIfBusy)
{
    if (!isConnected())
        return false;
    if (m_cmdBusy || !m_cmdQueue.isEmpty()) {
        if (rejectIfBusy) {
            emit eventOccurred("命令通道繁忙，请等待上一条命令确认完成");
            return false;
        }
    }
    for (const CmdStep &s : steps)
        m_cmdQueue.append(s);
    if (!m_cmdBusy)
        processNextCommand();
    return true;
}

// 从队列取出下一步发送，启动确认超时定时器
void Iec104Client::processNextCommand()
{
    if (m_cmdQueue.isEmpty())
        return;
    m_cmdCurrent = m_cmdQueue.takeFirst();
    m_cmdBusy = true;
    m_cmdTimer.start();
    sendCmdStep(m_cmdCurrent);
}

// 构建并发送一条遥控/遥调命令帧（格式由 m_cmdFormat 决定）
void Iec104Client::sendCmdStep(const CmdStep &s)
{
    QByteArray a;
    a.append(char(s.type));
    a.append(char(1));                   // VSQ：单对象
    a.append(char(s.deactivate ? COT_DEACT : COT_ACT));  // 取消用 COT=撤销
    a.append(char(0));                   // COT 高字节（OA，恒 0）
    a.append(char(m_asduAddr & 0xFF));   // 公共地址低
    a.append(char((m_asduAddr >> 8) & 0xFF)); // 公共地址高
    a.append(char(s.ioa & 0xFF));
    a.append(char((s.ioa >> 8) & 0xFF));
    a.append(char((s.ioa >> 16) & 0xFF));  // IOA 高字节（24 位）

    if (s.type == C_SC_NA_1) {
        a.append(char(buildSco(s)));      // SCO 单字节命令
    } else {
        a.append(char(buildSep(s)));      // SEP 单字节限定符
        // IEEE 754 32-bit float (小端序)
        quint32 raw;
        memcpy(&raw, &s.value, sizeof(raw));
        a.append(char(raw & 0xFF));
        a.append(char((raw >> 8) & 0xFF));
        a.append(char((raw >> 16) & 0xFF));
        a.append(char((raw >> 24) & 0xFF));
        a.append(char(0));                // QDS：品质
    }

    sendAsdu(a);

    if (s.type == C_SC_NA_1) {
        const QString op = s.deactivate ? "取消" : (s.select ? "选择" : "执行");
        emit eventOccurred(QString("发送遥控%1 IOA=%2 %3")
                               .arg(op).arg(s.ioa).arg(s.close ? "控合" : "控分"));
    } else {
        const QString op = s.select ? "预置" : "执行";
        emit eventOccurred(QString("发送遥调%1 IOA=%2 值=%3")
                               .arg(op).arg(s.ioa).arg(s.value, 0, 'f', 2));
    }
}

// SCO 命令字节：两种现场格式
//   国标标准（IEC 60870-5-101）：bit0=S/E（选择=1/执行=0），bit4-5=DCS（01=分、10=合）
//   南网扩展（南瑞 PCS 系装置）：bit0=SCS（0=分、1=合），bit7=S/E（选择=0x80/执行=0x00）
// 现场实测（上海金山35kV荡田变，南瑞 PCS）：国标格式命令装置确认但不动作，
// 回显 SCO 只保留 bit0（合/分值）、清空 bit4-5，确认其按南网布局解析，故必须用本编码。
quint8 Iec104Client::buildSco(const CmdStep &s) const
{
    if (s.deactivate)
        return 0x00;   // 取消：DCS=0、S/E=0，两种格式一致
    if (m_cmdFormat == CmdFormatNARI)
        // 南网：合/分走 bit0（SCS），选择/执行走 bit7
        return static_cast<quint8>((s.close ? 0x01 : 0x00) | (s.select ? 0x80 : 0x00));
    return static_cast<quint8>((s.close ? 0x20 : 0x10) | (s.select ? 0x01 : 0x00));
}

// SEP 限定符字节：仅 S/E 位按格式放置
quint8 Iec104Client::buildSep(const CmdStep &s) const
{
    if (m_cmdFormat == CmdFormatNARI)
        return static_cast<quint8>(s.select ? 0x80 : 0x00);
    return static_cast<quint8>(s.select ? 0x01 : 0x00);
}

// 命令完成（确认收到）：停止超时定时器，发出结果信号；
// 肯定确认且队列还有步骤（对点引擎串联）时自动发下一步，否定/超时则清空队列
void Iec104Client::completeCommand(bool ok, const QString &desc)
{
    m_cmdTimer.stop();
    m_cmdBusy = false;
    const CmdStep done = m_cmdCurrent;
    // 记录最近完成的命令，供识别重复/迟到确认
    m_lastDoneType = done.type;
    m_lastDoneIoa  = done.ioa;
    m_lastDoneOk   = ok;
    m_lastDoneTime = QDateTime::currentDateTime();
    emit commandFinished(done.type, done.ioa, ok, desc, done.silent);
    emit eventOccurred(QString("%1 IOA=%2").arg(desc).arg(done.ioa));
    if (ok)
        processNextCommand();
    else
        m_cmdQueue.clear();
}

// 命令确认超时：视为失败，清空排队中的后续步骤避免残留执行
void Iec104Client::onCommandTimeout()
{
    const CmdStep done = m_cmdCurrent;
    m_cmdTimer.stop();
    m_cmdBusy = false;
    m_cmdQueue.clear();
    m_lastDoneType = done.type;
    m_lastDoneIoa  = done.ioa;
    m_lastDoneOk   = false;
    m_lastDoneTime = QDateTime::currentDateTime();
    const QString desc = QString("命令确认超时（%1ms）").arg(m_cmdTimeoutMs);
    emit commandFinished(done.type, done.ioa, false, desc, done.silent);
    emit eventOccurred(QString("%1 IOA=%2").arg(desc).arg(done.ioa));
}

// ================= 状态 =================
qint64 Iec104Client::onlineSeconds() const
{
    if (m_state != Connected)
        return 0;
    return m_connectTime.secsTo(QDateTime::currentDateTime());
}

void Iec104Client::setState(ConnState s)
{
    if (m_state == s) return;
    m_state = s;
    emit stateChanged(s);
}

void Iec104Client::reset()
{
    m_txCount = 0;
    m_rxCount = 0;
    m_linkResetPending = false;
    m_giTimer.stop();
    // 清空命令状态机：连接复位后旧命令不再视为在途
    m_cmdTimer.stop();
    m_cmdBusy = false;
    m_cmdQueue.clear();
}

// ================= 工作线程回调桥接 =================
void Iec104Client::onWorkerConnectionEvent(int event)
{
    switch (event) {
    case Iec104Worker::EventOpened:
        if (m_userDisconnect) return;
        emit eventOccurred("TCP 已连接，发送 STARTDT");
        break;
    case Iec104Worker::EventStartdtCon:
        if (m_userDisconnect) return;
        m_connectTime = QDateTime::currentDateTime();
        setState(Connected);
        // 兜底：链路复位流程若未收到 STOPDT_CON（对端不回），
        // 在后续任何 STARTDT_CON 时清除悬挂的复位标记，避免状态残留
        m_linkResetPending = false;
        emit eventOccurred("STARTDT 确认");
        break;
    case Iec104Worker::EventStopdtCon:
        if (m_userDisconnect) return;
        // 链路复位（STOPDT→STARTDT）只是应用层短暂去激活，TCP/传输链路保持在线：
        // 不再置 Disconnected，避免页面状态闪烁、避免清空已预置的遥控/遥调状态
        emit eventOccurred("停止确认");
        if (m_linkResetPending) {
            // 链路复位流程：收到 STOPDT_CON 后立即发起 STARTDT 重新激活
            m_linkResetPending = false;
            QMetaObject::invokeMethod(m_worker, "sendStartDT", Qt::QueuedConnection);
            emit eventOccurred("链路复位（重新激活数据）");
        } else {
            // 非复位流程也收到 STOPDT_CON（如重复 STOPDT 的二次确认）：
            // 补发 STARTDT 恢复激活，避免链路停在 INACTIVE 而界面仍显示已连接
            QMetaObject::invokeMethod(m_worker, "sendStartDT", Qt::QueuedConnection);
            emit eventOccurred("停止确认（重新激活数据）");
        }
        break;
    case Iec104Worker::EventClosed:
        // 异常断开：在途遥控/遥调命令显式失败，避免监听方（UI/引擎）永久等待；
        // 用户主动断开（disconnect）时 worker 抑制 CLOSED，不会走到这里。
        if (m_cmdBusy) {
            const CmdStep done = m_cmdCurrent;
            const QString desc = QStringLiteral("连接断开，命令未确认");
            emit commandFinished(done.type, done.ioa, false, desc, done.silent);
            emit eventOccurred(QString("%1 IOA=%2").arg(desc).arg(done.ioa));
        }
        // 异常断开：在途总召显式结束，UI 的总召完成刷新不因断线而缺位
        if (m_giTimer.isActive()) {
            m_giTimer.stop();
            emit generalInterrogationComplete();
            emit eventOccurred("总召中断（连接断开）");
        }
        // 清理在途总召/遥控/遥调状态：断线后旧命令的确认不会再回来，
        // 避免重连成功后仍残留"命令忙"或总召计时
        reset();
        setState(Disconnected);
        emit eventOccurred("TCP 已断开");
        // 用户主动断开（disconnect）不再自动重连
        if (m_userDisconnect) {
            m_userDisconnect = false;
            return;
        }
        // 异常断开 → 自动重连
        if (!m_remoteIp.isEmpty() && !m_reconnectTimer.isActive())
            m_reconnectTimer.start();
        break;
    default:
        break;
    }
}

void Iec104Client::onWorkerAsduReceived(const QByteArray &asdu)
{
    // 用户主动断开期间可能仍有在途报文，直接丢弃
    if (m_userDisconnect)
        return;
    handleIFrame(asdu);
}

void Iec104Client::onWorkerConnectFailed()
{
    m_lastError = QStringLiteral("连接失败（目标不可达或拒绝）");
    setState(Disconnected);
    emit eventOccurred(QString("连接失败: %1，5秒后自动重连").arg(m_lastError));
    // 主动断开时不再自动重连；重连定时器已激活时不重复启动
    if (!m_userDisconnect && !m_remoteIp.isEmpty() && !m_reconnectTimer.isActive())
        m_reconnectTimer.start();
}

void Iec104Client::onFrameSent(const QByteArray &raw)
{
    ++m_txCount;
    emit frameSent(raw);
}

void Iec104Client::onFrameReceived(const QByteArray &raw)
{
    ++m_rxCount;
    emit frameReceived(raw);
}

// ================= 定时器 =================
void Iec104Client::onReconnectTimeout()
{
    if (m_state == Disconnected && !m_userDisconnect && !m_remoteIp.isEmpty()) {
        emit eventOccurred("自动重连...");
        connectTo(m_remoteIp, m_remotePort);
    }
}

void Iec104Client::onGITimeout()
{
    emit generalInterrogationComplete();
    emit eventOccurred("总召超时");
}

// ================= ASDU 处理 =================
// 解析 CP56Time2a（7 字节）：毫秒(2)+分钟+小时+星期/日+月+年
static QDateTime parseCp56Time2a(const QByteArray &d, int pos)
{
    if (pos + 7 > d.size())
        return {};
    const int ms     = static_cast<quint8>(d.at(pos))
                     | (static_cast<quint8>(d.at(pos + 1)) << 8);
    const int minute = static_cast<quint8>(d.at(pos + 2)) & 0x3F;
    const int hour   = static_cast<quint8>(d.at(pos + 3)) & 0x1F;
    const int dom    = (static_cast<quint8>(d.at(pos + 4)) >> 3) & 0x1F;
    const int month  = static_cast<quint8>(d.at(pos + 5)) & 0x0F;
    const int year   = static_cast<quint8>(d.at(pos + 6)) & 0x7F;
    return QDateTime(QDate(2000 + year, month > 0 ? month : 1, dom > 0 ? dom : 1),
                     QTime(hour, minute, ms / 1000, ms % 1000));
}

// 解析 CP24Time2a（3 字节）：毫秒(2)+分钟(1)；不含日期，返回占位日期的时刻
static QDateTime parseCp24Time2a(const QByteArray &d, int pos)
{
    if (pos + 3 > d.size())
        return {};
    const int ms     = static_cast<quint8>(d.at(pos))
                     | (static_cast<quint8>(d.at(pos + 1)) << 8);
    const int minute = static_cast<quint8>(d.at(pos + 2)) & 0x3F;
    return QDateTime(QDate(2000, 1, 1), QTime(0, minute, ms / 1000, ms % 1000));
}

// 收到完整 ASDU 字节（TI+VSQ+COT(2)+CA(2)+信息体，由 worker 重建）
void Iec104Client::handleIFrame(const QByteArray &asdu)
{
    if (asdu.size() < 6)
        return;

    quint8 type  = static_cast<quint8>(asdu.at(0));
    quint8 vsq   = static_cast<quint8>(asdu.at(1));
    quint8 cot   = static_cast<quint8>(asdu.at(2));
    // 公共地址为两字节（ASDU 头固定 6 字节：TI+VSQ+COT(2)+CA(2)）
    const quint16 asduAddr = static_cast<quint16>(static_cast<quint8>(asdu.at(4)))
                           | (static_cast<quint16>(static_cast<quint8>(asdu.at(5))) << 8);

    // 公共地址校验：与配置不一致的 ASDU 直接丢弃，避免误收其它子站数据
    if (asduAddr != m_asduAddr) {
        emit eventOccurred(QString("丢弃公共地址不匹配的 ASDU：期望 %1，实际 %2（TI=%3）")
                               .arg(m_asduAddr).arg(asduAddr).arg(type));
        return;
    }

    const quint8 cotBase   = cot & 0x3F;          // COT 低 6 位
    const bool cotNegative = (cot & 0x40) != 0;   // P/N 位：1=否定确认

    int objCount  = vsq & 0x7F;        // 低 7 位：对象数量
    bool seqMode  = (vsq & 0x80) != 0; // 最高位：SQ（连续/单个）
    int dataPos   = 6;                 // 数据起始位置（跳过 TI+VSQ+COT(2)+CA(2)）

    // IOA 读取辅助：3 字节（24位），返回 quint32
    auto readIoa = [&]() -> quint32 {
        quint32 v = static_cast<quint8>(asdu.at(dataPos))
                  | (static_cast<quint8>(asdu.at(dataPos + 1)) << 8)
                  | (static_cast<quint8>(asdu.at(dataPos + 2)) << 16);
        dataPos += 3;
        return v;
    };

    // 单点/双点遥信（可带短时标 CP24Time2a / 长时标 CP56Time2a）
    const bool isYx     = (type == M_SP_NA_1 || type == M_SP_TA_1 || type == M_SP_TB_1
                        || type == M_DP_NA_1 || type == M_DP_TA_1 || type == M_DP_TB_1);
    const bool isDouble = (type == M_DP_NA_1 || type == M_DP_TA_1 || type == M_DP_TB_1);
    const bool hasTs24  = (type == M_SP_TA_1 || type == M_DP_TA_1);   // CP24Time2a(3)
    const bool hasTs56  = (type == M_SP_TB_1 || type == M_DP_TB_1);   // CP56Time2a(7)
    const int  tsBytes  = hasTs56 ? 7 : (hasTs24 ? 3 : 0);
    if (isYx) {
        // 对象结构：
        //   现场线规：IOA(3) + SPI/DPI(1) + QDS(1) [+ CP56Time2a(7)]
        //   标准 IEC 60870-5-101：30/31 无 QDS（IOA+SIQ/DIQ+CP56Time2a），
        //   2/4 无 QDS（IOA+SIQ/DIQ+CP24Time2a）；
        //   部分装置（如南瑞 PCS 系列）总召遥信只发 IOA+SPI、省略 QDS。
        // 按整帧信息体长度判定布局：同时匹配两种布局时优先现场线规（带 QDS），
        // 只匹配"无 QDS"时按标准布局解析——修复多对象帧省略 QDS 导致的错位丢点。
        if (objCount <= 0) objCount = 1;

        int totalWithQds = 0;
        int totalNoQds   = 0;
        for (int i = 0; i < objCount; ++i) {
            const int ioaBytes = (i == 0 || !seqMode) ? 3 : 0;
            totalWithQds += ioaBytes + 1 + 1 + tsBytes;
            totalNoQds   += ioaBytes + 1 + tsBytes;
        }
        const int payload = asdu.size() - dataPos;
        const bool hasQds = (totalWithQds == payload)
                          || (totalNoQds != payload);   // 都不匹配时回退现场线规

        quint32 baseIoa = 0;
        for (int i = 0; i < objCount; ++i) {
            // 每个对象至少需要 IOA(3，仅首对象/非连续) + SPI/DPI(1)
            const int needIoa = (i == 0 || !seqMode) ? 3 : 0;
            if (asdu.size() - dataPos < needIoa + 1) break;

            if (needIoa > 0)
                baseIoa = readIoa();

            const quint8 info = static_cast<quint8>(asdu.at(dataPos));
            ++dataPos;

            // 品质：带 QDS 布局读取品质字节；缺 QDS（帧尾不足）按 GOOD 处理
            quint8 quality = 0;
            if (hasQds && dataPos < asdu.size()) {
                quality = static_cast<quint8>(asdu.at(dataPos));
                ++dataPos;
            }

            bool value;
            if (isDouble) {
                // 双点：0=不确定 1=分(断开) 2=合(闭合) 3=中间状态
                value = ((info & 0x03) == 2);
            } else {
                value = (info & 0x01) != 0;
            }

            QDateTime ts;
            if (tsBytes > 0) {
                if (dataPos + tsBytes > asdu.size()) break;
                ts = hasTs56 ? parseCp56Time2a(asdu, dataPos)
                             : parseCp24Time2a(asdu, dataPos);
                dataPos += tsBytes;
            }

            const quint32 ioaSeq = seqMode ? (baseIoa + i) : baseIoa;
            emit yxDataReceived(ioaSeq, value, quality, ts);
        }
    } else if (type == M_ME_NA_1 || type == M_ME_NB_1 || type == M_ME_ND_1
               || type == PMG_M_ME_NB_1 || type == PMG_M_ME_ND_1
               || type == M_ME_NC_1 || type == M_ME_TD_1 || type == M_ME_TE_1
               || type == M_ME_TF_1) {
        // 遥测族：各类型“值+品质”字节数与数值格式。
        // 注：本工程现场线规用 TI=10/12（PMG_ 命名），标准库类型 11（标度化）与
        //     21（短浮点）也一并支持，兼容通用 104 测试工具/模拟器。
        int valueBytes = 3;                       // 默认归一化+QDS
        bool isFloat   = false;
        if (type == M_ME_NA_1) {
            valueBytes = 2;                       // 归一化无品质：NVA(2)
        } else if (type == PMG_M_ME_NB_1 || type == M_ME_NB_1) {
            valueBytes = 3;                       // 归一化/标度化带品质：NVA/SVA(2)+QDS(1)
        } else if (type == PMG_M_ME_ND_1 || type == M_ME_ND_1
                   || type == M_ME_NC_1 || type == M_ME_TF_1) {
            valueBytes = 5;                       // 短浮点：R32(4)+QDS(1)
            isFloat    = true;
        } else {
            valueBytes = 3;                       // M_ME_TD_1/TE_1：NVA(2)+QDS(1)
        }
        const bool tsFlag = (type == M_ME_TD_1 || type == M_ME_TE_1 || type == M_ME_TF_1);

        if (objCount <= 0) objCount = 1;

        // M_ME_NC_1（TI=13）双布局：标准 R32(4 字节、无 QDS) / 现场线规 R32+QDS(5 字节)。
        // 按整帧信息体长度判定，避免标准装置多对象帧按 5 字节错位解析（与遥信侧同一机制）。
        int qdsBytes = 1;
        if (type == M_ME_NC_1) {
            int totalWithQds = 0;
            int totalNoQds   = 0;
            for (int i = 0; i < objCount; ++i) {
                const int ioaBytes = (i == 0 || !seqMode) ? 3 : 0;
                totalWithQds += ioaBytes + 4 + 1;
                totalNoQds   += ioaBytes + 4;
            }
            const int payload = asdu.size() - dataPos;
            if (totalNoQds == payload && totalWithQds != payload)
                qdsBytes = 0;
            valueBytes = 4 + qdsBytes;
        }

        quint32 baseIoa = 0;
        for (int i = 0; i < objCount; ++i) {
            const int needBytes = (i == 0 || !seqMode)
                ? (valueBytes + 3 + (tsFlag ? 7 : 0))
                : (valueBytes + (tsFlag ? 7 : 0));
            if (dataPos + needBytes > asdu.size()) break;

            if (!seqMode || i == 0)
                baseIoa = readIoa();

            float value = 0.0f;
            if (isFloat) {
                quint32 raw = static_cast<quint32>(static_cast<quint8>(asdu.at(dataPos)))
                            | (static_cast<quint32>(static_cast<quint8>(asdu.at(dataPos + 1))) << 8)
                            | (static_cast<quint32>(static_cast<quint8>(asdu.at(dataPos + 2))) << 16)
                            | (static_cast<quint32>(static_cast<quint8>(asdu.at(dataPos + 3))) << 24);
                memcpy(&value, &raw, sizeof(value));
            } else {
                const qint16 nva = static_cast<qint16>(
                    static_cast<quint8>(asdu.at(dataPos))
                    | (static_cast<quint8>(asdu.at(dataPos + 1)) << 8));
                value = static_cast<float>(nva) / 32767.0f;
            }
            // M_ME_NA_1 与标准布局的 M_ME_NC_1（qdsBytes==0）无品质字节，一律视为品质良好
            const quint8 quality = (valueBytes == 2 || qdsBytes == 0)
                ? 0
                : static_cast<quint8>(asdu.at(dataPos + valueBytes - 1));
            dataPos += valueBytes;

            QDateTime ts;
            if (tsFlag && dataPos + 7 <= asdu.size()) {
                ts = parseCp56Time2a(asdu, dataPos);
                dataPos += 7;
            }

            const quint32 ioaSeq = seqMode ? (baseIoa + i) : baseIoa;
            emit ycDataReceived(ioaSeq, value, quality, ts);
        }
    } else if (type == C_IC_NA_1 && cotBase == COT_ACT_TERM) {
        if (isInitializationCompleteAsdu(asdu, m_asduAddr)) {
            emit initializationComplete();
            emit eventOccurred(QStringLiteral("收到厂站初始化完成标志"));
        }
        // 只有本客户端主动发起总召且定时器仍在运行时，才结束常规总召流程；
        // 被动初始化标志不得伪装成一次由客户端发起的总召。
        if (m_giTimer.isActive()) {
            m_giTimer.stop();
            emit generalInterrogationComplete();
            emit eventOccurred("总召结束");
        }
    } else if ((type == C_SC_NA_1 || type == C_SE_NC_1) && cotBase == COT_ACT_CON) {
        // 遥控/遥调激活确认：区分 P/N 位，否定确认不再被当作成功
        const bool ok = !cotNegative;
        const bool isYt = (type == C_SE_NC_1);
        // 尝试读取确认帧内的 IOA（3 字节），与本地待确认命令严格匹配：
        // 帧内能读到 IOA 时必须相等才命中；只有帧内根本没有 IOA 时才放行，
        // 避免回读 IOA=0（或其它装置确认）误完成在途命令
        quint32 confirmIoa = 0;
        bool hasConfirmIoa = false;
        if (dataPos + 3 <= asdu.size()) {
            confirmIoa = readIoa();
            hasConfirmIoa = true;
        }

        // 撤销抢占后 m_cmdCurrent 为 deactivate 步骤，其确认走 DEACT_CON 分支；
        // 此处再收到原命令的 ACT_CON（报文顺序无保证）不得误完成撤销步骤
        if (m_cmdBusy && m_cmdCurrent.type == type && !m_cmdCurrent.deactivate
            && (!hasConfirmIoa || m_cmdCurrent.ioa == confirmIoa)) {
            // 命中本地状态机：按格式生成描述并推进/结束命令；
            // desc 含装置回读的 IOA，便于核对输入框 IOA 是否正确
            const QString desc = ok
                ? (isYt ? QString("遥调激活确认（肯定）回读IOA=%1").arg(confirmIoa)
                        : QString("遥控激活确认（肯定）回读IOA=%1").arg(confirmIoa))
                : (isYt ? QString("遥调激活确认（否定）回读IOA=%1").arg(confirmIoa)
                        : QString("遥控激活确认（否定）回读IOA=%1").arg(confirmIoa));
            completeCommand(ok, desc);
        } else {
            // 非本地命令（或 IOA 不匹配）：不影响状态机。
            // 先区分“重复/迟到确认”（模拟器/网关常重复回确认）：最近 10s 内同类型同 IOA
            // 的命令已完成/超时，则按正常情况温和提示，不再误报“无待确认命令”。
            const bool recentDone = m_lastDoneTime.isValid()
                && m_lastDoneType == type
                && (!hasConfirmIoa || m_lastDoneIoa == confirmIoa)
                && m_lastDoneTime.secsTo(QDateTime::currentDateTime()) <= 10;
            if (recentDone) {
                emit eventOccurred(QString("%1收到重复/迟到确认（命令已%2，忽略）回读IOA=%3")
                    .arg(isYt ? "遥调" : "遥控")
                    .arg(m_lastDoneOk ? "完成" : "超时/结束")
                    .arg(confirmIoa));
            } else {
                emit eventOccurred(QString("%1收到%2确认（无待确认命令或 IOA 不匹配："
                                           "期望IOA=%3，回读IOA=%4，busy=%5）")
                    .arg(isYt ? "遥调" : "遥控").arg(ok ? "肯定" : "否定")
                    .arg(m_cmdBusy ? QString::number(m_cmdCurrent.ioa)
                                   : QStringLiteral("-"))
                    .arg(hasConfirmIoa ? QString::number(confirmIoa)
                                       : QStringLiteral("-"))
                    .arg(m_cmdBusy ? 1 : 0));
            }
        }
    } else if (type == C_CS_NA_1 && cotBase == COT_ACT_CON) {
        emit eventOccurred("收到时钟同步确认");
    } else if (type == C_IC_NA_1 && cotBase == COT_ACT_CON) {
        // 总召激活确认：仅记录日志（总召结束以 ACT_TERM 或 30s 超时为准）
        emit eventOccurred(cotNegative ? "收到总召激活否定确认" : "收到总召激活确认");
    } else if ((type == C_SC_NA_1 || type == C_SE_NC_1)
               && (cotBase == COT_DEACT || cotBase == COT_DEACT_CON)) {
        // 命令撤销/撤销确认
        if (cotBase == COT_DEACT_CON && m_cmdBusy && m_cmdCurrent.deactivate
            && m_cmdCurrent.type == type) {
            // 命中本地撤销流程：完成命令状态机。
            // 注意校验 P/N 否定位：否定撤销（P/N=1）不视为撤销成功，防止 UI 误清预置状态
            completeCommand(!cotNegative, cotNegative
                ? QStringLiteral("撤销被拒绝")
                : QStringLiteral("撤销确认"));
        } else {
            // 非本地撤销（或撤销请求帧）：仅记录日志
            emit eventOccurred(QString("%1收到撤销%2（COT=%3）")
                                   .arg(type == C_SC_NA_1 ? "遥控" : "遥调")
                                   .arg(cotBase == COT_DEACT ? "请求" : "确认")
                                   .arg(cotBase == COT_DEACT ? COT_DEACT : COT_DEACT_CON));
        }
    } else if (type >= 1 && type <= 36) {
        // 遥信/遥测族中未支持的类型：直接提示，便于现场判断模拟器/装置发送的类型，
        // 避免“总召完成但数据不显示”时无从排查
        emit eventOccurred(QString("收到未支持的数据类型 ASDU：TI=%1（CA=%2，已忽略）")
                               .arg(type).arg(asduAddr));
    }

    // 报文日志（hex 单帧一行；发布版默认 Info 级可用）
    qCInfo(logCommPacket104, "RX %s", asdu.toHex(' ').toUpper().constData());
}

bool Iec104Client::isInitializationCompleteAsdu(const QByteArray &asdu,
                                                quint16 expectedAsduAddr)
{
    // 固定 ASDU：TI(1)+VSQ(1)+COT(2)+CA(2)+IOA(3)+QOI(1)。
    if (asdu.size() != 10)
        return false;
    const quint8 type = static_cast<quint8>(asdu.at(0));
    const quint8 vsq = static_cast<quint8>(asdu.at(1));
    const quint8 cot = static_cast<quint8>(asdu.at(2));
    const quint16 ca = static_cast<quint16>(static_cast<quint8>(asdu.at(4)))
        | (static_cast<quint16>(static_cast<quint8>(asdu.at(5))) << 8);
    const quint32 ioa = static_cast<quint8>(asdu.at(6))
        | (static_cast<quint32>(static_cast<quint8>(asdu.at(7))) << 8)
        | (static_cast<quint32>(static_cast<quint8>(asdu.at(8))) << 16);
    // OA（COT 第二字节）由发送端自行配置，不属于双方约定条件；只校验
    // Cause=ACT_TERM 且 Test/P-N 标志均未置位。
    return type == C_IC_NA_1 && vsq == 1
        && cot == COT_ACT_TERM
        && ca == expectedAsduAddr && ioa == 0
        && static_cast<quint8>(asdu.at(9)) == 20;
}

// ================= 帧发送 =================
void Iec104Client::sendAsdu(const QByteArray &asduBytes)
{
    // 未连接时直接丢弃（与库运行态判定一致，worker 内同样会做校验）
    if (!isConnected())
        return;

    // 报文日志：与自研旧版一致，发送方向同样记录 ASDU 十六进制（便于收发对照）
    qCInfo(logCommPacket104, "TX %s", asduBytes.toHex(' ').toUpper().constData());

    QMetaObject::invokeMethod(m_worker, "sendAsdu", Qt::QueuedConnection,
                              Q_ARG(QByteArray, asduBytes));
}
