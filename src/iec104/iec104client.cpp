#include "iec104client.h"
#include "iec104defs.h"
#include "logging/logcategories.h"
#include <QDebug>
#include <cstring>

// ================= 构造 =================
Iec104Client::Iec104Client(QObject *parent)
    : QObject(parent)
{
    m_socket = new QTcpSocket(this);
    connect(m_socket, &QTcpSocket::connected,
            this, &Iec104Client::onSocketConnected);
    connect(m_socket, &QTcpSocket::disconnected,
            this, &Iec104Client::onSocketDisconnected);
    connect(m_socket, &QTcpSocket::readyRead,
            this, &Iec104Client::onSocketReadyRead);
    connect(m_socket, &QAbstractSocket::errorOccurred,
            this, &Iec104Client::onSocketError);

    // T1：I帧确认超时 15s
    m_t1.setInterval(15000);
    m_t1.setSingleShot(true);
    connect(&m_t1, &QTimer::timeout, this, &Iec104Client::onT1Timeout);

    // T3：链路空闲测试 20s
    m_t3.setInterval(20000);
    connect(&m_t3, &QTimer::timeout, this, &Iec104Client::onT3Timeout);

    // 重连定时器 5s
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
    m_socket->connectToHost(ip, port);
}

void Iec104Client::disconnect()
{
    m_userDisconnect = true;    // 标记主动断开，onSocketDisconnected 不再自动重连
    m_reconnectTimer.stop();
    if (m_socket->state() != QAbstractSocket::UnconnectedState)
        m_socket->disconnectFromHost();
    reset();
    setState(Disconnected);
    emit eventOccurred("断开连接");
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
    a.append(char(0));                   // COT 高字节（PN/测试位=0）
    a.append(char(m_asduAddr & 0xFF));   // 公共地址低
    a.append(char((m_asduAddr >> 8) & 0xFF)); // 公共地址高
    a.append(char(0));                   // IOA 低
    a.append(char(0));                   // IOA 中
    a.append(char(0));                   // IOA 高
    a.append(char(0x14));                // QOI = 20 (总召唤)

    sendIFrame(a);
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
    a.append(char(0));                   // COT 高字节（PN/测试位=0）
    a.append(char(m_asduAddr & 0xFF));   // 公共地址低
    a.append(char((m_asduAddr >> 8) & 0xFF)); // 公共地址高
    a.append(char(0));                   // IOA = 0
    a.append(char(0));
    a.append(char(0));

    // CP56Time2a：当前时间（ms = second*1000 + msec）
    QDateTime now = QDateTime::currentDateTime();
    qint16 ms = now.time().second() * 1000 + now.time().msec();
    a.append(char(ms & 0xFF));                       // 毫秒低
    a.append(char((ms >> 8) & 0xFF));                // 毫秒高
    a.append(char(now.time().minute()));              // 分钟
    a.append(char(now.time().hour()));                // 小时
    // 星期：Qt dayOfWeek() 1=周一…7=周日，与 CP56Time2a 定义一致；
    // 直接用原值，周日必须是 7（取模会把 7 变成 0=“不采用”）
    a.append(char((now.date().dayOfWeek() & 0x07)   // 星期(低3位)
               | ((now.date().day() & 0x1F) << 3)));     // 日(高5位)
    a.append(char(now.date().month()));              // 月
    a.append(char(now.date().year() % 100));          // 年

    sendIFrame(a);
    emit eventOccurred("发送时钟同步");
}

void Iec104Client::sendTestFrame()
{
    sendUFrame(U_TESTFR_ACT);
    emit eventOccurred("发送测试帧");
}

void Iec104Client::sendLinkReset()
{
    m_linkResetPending = true;
    sendUFrame(U_STOPDT_ACT);
    emit eventOccurred("发送链路复位（停止数据）");
}

// ================= 遥信遥测 =================
void Iec104Client::sendYX(quint32 ioa, bool on)
{
    QByteArray a;
    a.append(char(M_SP_NA_1));           // TI
    a.append(char(1));                   // VSQ
    a.append(char(COT_SPONT));           // COT: 自发
    a.append(char(0));                   // COT 高字节（PN/测试位=0）
    a.append(char(m_asduAddr & 0xFF));   // 公共地址低
    a.append(char((m_asduAddr >> 8) & 0xFF)); // 公共地址高
    a.append(char(ioa & 0xFF));
    a.append(char((ioa >> 8) & 0xFF));
    a.append(char((ioa >> 16) & 0xFF));  // IOA 高字节（24 位）
    a.append(char(on ? 1 : 0));          // SPI
    a.append(char(0));                   // QDS: 品质描述符

    sendIFrame(a);
    emit eventOccurred(QString("发送遥信 IOA=%1 值=%2").arg(ioa).arg(on ? "合" : "分"));
}

void Iec104Client::sendYC(quint32 ioa, float value)
{
    QByteArray a;
    a.append(char(M_ME_NC_1));           // TI: 短浮点遥测
    a.append(char(1));                   // VSQ
    a.append(char(COT_SPONT));           // COT: 自发
    a.append(char(0));                   // COT 高字节（PN/测试位=0）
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
    sendIFrame(a);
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

bool Iec104Client::sendRemoteCancel(quint32 ioa)
{
    CmdStep s;
    s.type = C_SC_NA_1;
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
    a.append(char(0));                   // COT 高字节（PN/测试位=0）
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

    sendIFrame(a);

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

// SCO 命令字节：S/E 位按格式放置
//   国标标准：DCS=bit4-5（合=2<<4、分=1<<4），S/E=bit0（选择=1/执行=0）
//   南网扩展：DCS=bit4-5 同标准，S/E=bit7（选择=0x80/执行=0x00）
quint8 Iec104Client::buildSco(const CmdStep &s) const
{
    if (s.deactivate)
        return 0x00;   // 取消：DCS=0、S/E=0，两种格式一致
    const quint8 dcs = s.close ? 0x20 : 0x10;
    if (m_cmdFormat == CmdFormatNARI)
        return static_cast<quint8>(dcs | (s.select ? 0x80 : 0x00));
    return static_cast<quint8>(dcs | (s.select ? 0x01 : 0x00));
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
    m_sendSeq = 0;
    m_recvSeq = 0;
    m_txCount = 0;
    m_rxCount = 0;
    m_startdtConfirmed = false;
    m_linkResetPending = false;
    m_recvBuffer.clear();
    m_t1.stop();
    m_t3.stop();
    m_giTimer.stop();
    // 清空命令状态机：连接复位后旧命令不再视为在途
    m_cmdTimer.stop();
    m_cmdBusy = false;
    m_cmdQueue.clear();
}

// ================= Socket 回调 =================
void Iec104Client::onSocketConnected()
{
    reset();
    m_connectTime = QDateTime::currentDateTime();
    emit eventOccurred("TCP 已连接，发送 STARTDT");
    m_t3.start();   // 启动链路空闲测试定时器（T3）
    sendStartDTAct();
}

void Iec104Client::onSocketDisconnected()
{
    m_t1.stop();
    m_t3.stop();
    setState(Disconnected);
    emit eventOccurred("TCP 已断开");

    // 用户主动断开（disconnect）不再自动重连
    if (m_userDisconnect) {
        m_userDisconnect = false;
        return;
    }

    // 异常断开 → 自动重连
    if (!m_remoteIp.isEmpty())
        m_reconnectTimer.start();
}

void Iec104Client::onSocketReadyRead()
{
    // 追加到缓冲区，循环提取完整 APDU（处理粘包）
    m_recvBuffer.append(m_socket->readAll());
    m_t3.start();

    while (m_recvBuffer.size() >= 6) {
        // 帧头校验
        if (static_cast<quint8>(m_recvBuffer.at(0)) != 0x68) {
            m_recvBuffer.clear();
            return;
        }

        quint8 apduLen = static_cast<quint8>(m_recvBuffer.at(1));
        if (apduLen < 4) {
            // 异常长度帧：清空缓冲，避免后续数据持续堆积导致卡死
            m_recvBuffer.clear();
            return;
        }

        int totalLen = apduLen + 2; // 0x68 + length + control fields + payload
        if (m_recvBuffer.size() < totalLen)
            return; // 数据不足，等下次 readyRead

        // 取出一个完整 APDU
        QByteArray frame = m_recvBuffer.left(totalLen);
        m_recvBuffer.remove(0, totalLen);

        processApdu(frame);
    }
}

void Iec104Client::onSocketError(QAbstractSocket::SocketError error)
{
    Q_UNUSED(error);
    m_lastError = m_socket->errorString();

    // 自动重连：Connecting 阶段失败（连不上服务器），定时重试
    if (m_state == Connecting && !m_remoteIp.isEmpty()) {
        if (!m_userDisconnect) {
            // 回到已断开状态：界面停止"连接中..."并显示失败原因；
            // 同时让 onReconnectTimeout 的 Disconnected 条件成立，自动重连才能真正生效
            setState(Disconnected);
            emit eventOccurred(QString("连接失败: %1，5秒后自动重连").arg(m_lastError));
            if (!m_reconnectTimer.isActive())
                m_reconnectTimer.start();
        }
        return;
    }

    emit errorOccurred(m_lastError);
    emit eventOccurred("连接错误: " + m_lastError);
}

// ================= APCI 处理 =================
void Iec104Client::processApdu(const QByteArray &data)
{
    if (data.size() < 6)
        return;

    quint8 ctrl1 = static_cast<quint8>(data.at(2));
    quint8 ctrl2 = static_cast<quint8>(data.at(3));

    // U-frame: ctrl1 bit0 == 1 且 bit1 == 1
    if ((ctrl1 & 0x03) == 0x03) {
        handleUFrame(ctrl1);
        return;
    }

    // S-frame: ctrl1 == 0x01
    if ((ctrl1 & 0x03) == 0x01) {
        quint16 seq = static_cast<quint16>(
            static_cast<quint8>(data.at(4))
            | (static_cast<quint8>(data.at(5)) << 8));
        handleSFrame(seq >> 1);
        return;
    }

    // I-frame: ctrl1 bit0 == 0
    if ((ctrl1 & 0x01) == 0x00) {
        // 服务端发送序号（bytes 2-3）：当前帧序号 → 更新我方接收确认
        quint16 sendSeq = static_cast<quint16>(
            (static_cast<quint8>(ctrl2) << 8)
            | (ctrl1 & 0xFE)) >> 1;
        // 15 位序号取模，回绕（32767 → 0）后内存值仍保持一致
        m_recvSeq = (sendSeq + 1) & 0x7FFF;

        // 服务端接收序号（bytes 4-5）：服务端已收到我方哪些帧
        // 若 >= m_sendSeq，说明我方发送的帧已被确认，停止 T1
        quint16 serverRecvSeq = static_cast<quint16>(
            static_cast<quint8>(data.at(4))
            | (static_cast<quint8>(data.at(5)) << 8)) >> 1;
        if (serverRecvSeq >= m_sendSeq)
            m_t1.stop();

        quint8 apduLen = static_cast<quint8>(data.at(1));
        QByteArray asdu = data.mid(6, apduLen - 4);
        handleIFrame(asdu);
        m_rxCount++;
        m_t3.start();
        // 收到 I 帧后立即回复 S 帧确认
        sendSFrame();
    }
}

void Iec104Client::handleUFrame(quint8 ctrl1)
{
    if (ctrl1 == U_STARTDT_CON) {
        m_startdtConfirmed = true;
        setState(Connected);
        emit eventOccurred("STARTDT 确认");
    } else if (ctrl1 == U_TESTFR_ACT) {
        sendUFrame(U_TESTFR_CON);
        emit eventOccurred("收到测试帧，回复确认");
    } else if (ctrl1 == U_TESTFR_CON) {
        emit eventOccurred("收到测试帧确认");
    } else if (ctrl1 == U_STOPDT_CON) {
        setState(Disconnected);
        emit eventOccurred("停止确认");
        // 若处于链路复位流程，收到 STOPDT_CON 后立即发起 STARTDT
        if (m_linkResetPending) {
            m_linkResetPending = false;
            sendUFrame(U_STARTDT_ACT);
            emit eventOccurred("链路复位（重新激活数据）");
        }
    }
}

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

    // 单点/双点遥信（可带时标 CP56Time2a）
    const bool isYx     = (type == M_SP_NA_1 || type == M_SP_TB_1
                        || type == M_DP_NA_1 || type == M_DP_TB_1);
    const bool isDouble = (type == M_DP_NA_1 || type == M_DP_TB_1);
    const bool hasTs    = (type == M_SP_TB_1 || type == M_DP_TB_1);
    if (isYx) {
        // 对象结构：SPI/DPI(1) + QDS(1) [+ CP56Time2a(7)]
        const int objBytes = hasTs ? 9 : 2;
        if (objCount <= 0) objCount = 1;
        quint32 baseIoa = 0;
        for (int i = 0; i < objCount; ++i) {
            const int needBytes = (i == 0 || !seqMode) ? (objBytes + 3) : objBytes;
            if (dataPos + needBytes > asdu.size()) break;

            if (!seqMode || i == 0)
                baseIoa = readIoa();

            const quint8 info = static_cast<quint8>(asdu.at(dataPos));
            const quint8 quality = static_cast<quint8>(asdu.at(dataPos + 1));
            dataPos += 2;

            bool value;
            if (isDouble) {
                // 双点：0=不确定 1=分(断开) 2=合(闭合) 3=中间状态
                value = ((info & 0x03) == 2);
            } else {
                value = (info & 0x01) != 0;
            }

            QDateTime ts;
            if (hasTs && dataPos + 7 <= asdu.size()) {
                ts = parseCp56Time2a(asdu, dataPos);
                dataPos += 7;
            }

            const quint32 ioaSeq = seqMode ? (baseIoa + i) : baseIoa;
            emit yxDataReceived(ioaSeq, value, quality, ts);
        }
    } else if (type == M_ME_NA_1 || type == M_ME_NB_1 || type == M_ME_ND_1
               || type == M_ME_NC_1 || type == M_ME_TD_1 || type == M_ME_TE_1
               || type == M_ME_TF_1) {
        // 遥测族：各类型“值+品质”字节数与数值格式
        int valueBytes = 3;                       // 默认归一化+QDS
        bool isFloat   = false;
        if (type == M_ME_NA_1) {
            valueBytes = 2;                       // 归一化无品质：NVA(2)
        } else if (type == M_ME_NB_1) {
            valueBytes = 3;                       // 归一化带品质：NVA(2)+QDS(1)
        } else if (type == M_ME_ND_1 || type == M_ME_NC_1 || type == M_ME_TF_1) {
            valueBytes = 5;                       // 短浮点：R32(4)+QDS(1)
            isFloat    = true;
        } else {
            valueBytes = 3;                       // M_ME_TD_1/TE_1：NVA(2)+QDS(1)
        }
        const bool tsFlag = (type == M_ME_TD_1 || type == M_ME_TE_1 || type == M_ME_TF_1);

        if (objCount <= 0) objCount = 1;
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
            // M_ME_NA_1 无品质字节，一律视为品质良好
            const quint8 quality = (valueBytes == 2)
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
        m_giTimer.stop();
        emit generalInterrogationComplete();
        emit eventOccurred("总召结束");
    } else if ((type == C_SC_NA_1 || type == C_SE_NC_1) && cotBase == COT_ACT_CON) {
        // 遥控/遥调激活确认：区分 P/N 位，否定确认不再被当作成功
        const bool ok = !cotNegative;
        const bool isYt = (type == C_SE_NC_1);
        // 尝试读取确认帧内的 IOA（3 字节），与本地待确认命令匹配
        quint32 confirmIoa = 0;
        if (dataPos + 3 <= asdu.size())
            confirmIoa = readIoa();

        if (m_cmdBusy && m_cmdCurrent.type == type
            && (confirmIoa == 0 || m_cmdCurrent.ioa == confirmIoa)) {
            // 命中本地状态机：按格式生成描述并推进/结束命令
            const QString desc = ok
                ? (isYt ? "遥调激活确认（肯定）" : "遥控激活确认（肯定）")
                : (isYt ? "遥调激活确认（否定）" : "遥控激活确认（否定）");
            completeCommand(ok, desc);
        } else {
            // 非本地命令（或 IOA 不匹配）：仅记日志，不影响状态机
            emit eventOccurred(QString("%1收到%2确认（无待确认命令或 IOA 不匹配）")
                .arg(isYt ? "遥调" : "遥控").arg(ok ? "肯定" : "否定"));
        }
    } else if (type == C_CS_NA_1 && cotBase == COT_ACT_CON) {
        emit eventOccurred("收到时钟同步确认");
    }

    // 报文日志（hex 单帧一行；发布版默认 Info 级可用）
    qCInfo(logCommPacket104, "RX %s", asdu.toHex(' ').toUpper().constData());
    emit frameReceived(asdu);
}

void Iec104Client::handleSFrame(quint16 recvSeq)
{
    // 仅当服务端确认序号 ≥ 我方最新发送序号时才停止 T1；
    // 直接停止会导致部分 I 帧未确认时确认超时检测失效
    if (recvSeq >= m_sendSeq)
        m_t1.stop();
}

// ================= 帧发送 =================
void Iec104Client::sendStartDTAct()
{
    sendUFrame(U_STARTDT_ACT);
}

void Iec104Client::sendStartDTCon()
{
    sendUFrame(U_STARTDT_CON);
}

void Iec104Client::sendUFrame(quint8 ctrl1)
{
    QByteArray a;
    a.append(char(0x68));
    a.append(char(0x04));
    a.append(char(ctrl1));
    a.append(char(0x00));
    a.append(char(0x00));
    a.append(char(0x00));
    m_socket->write(a);
    qCInfo(logCommPacket104, "TX %s", a.toHex(' ').toUpper().constData());
    m_txCount++;
}

void Iec104Client::sendIFrame(const QByteArray &asdu)
{
    QByteArray apdu = buildApdu(asdu);
    m_socket->write(apdu);
    qCInfo(logCommPacket104, "TX %s", apdu.toHex(' ').toUpper().constData());
    // IEC 104 序号为 15 位（0~32767）：递增后取模，保证内存比较在回绕后仍有效
    m_sendSeq = (m_sendSeq + 1) & 0x7FFF;
    m_txCount++;
    m_t1.start();
    emit frameSent(apdu);
}

void Iec104Client::sendSFrame()
{
    QByteArray a;
    a.append(char(0x68));
    a.append(char(0x04));
    a.append(char(0x01));
    a.append(char(0x00));

    quint16 recv = m_recvSeq << 1;
    a.append(char(recv & 0xFF));
    a.append(char((recv >> 8) & 0xFF));
    m_socket->write(a);
    qCInfo(logCommPacket104, "TX %s", a.toHex(' ').toUpper().constData());
}

QByteArray Iec104Client::buildApdu(const QByteArray &asdu)
{
    // APDU 头（6 字节）：
    //   [0]   0x68 起始符
    //   [1]   APDU 长度（= 控制域4字节 + ASDU）
    //   [2-3] 发送序号（I 帧，低字节在前）
    //   [4-5] 接收序号（低字节在前）
    QByteArray apdu;
    apdu.append(char(0x68));
    apdu.append(char(asdu.size() + 4));

    quint16 send = m_sendSeq << 1;
    quint16 recv = m_recvSeq << 1;

    apdu.append(char(send & 0xFF));
    apdu.append(char((send >> 8) & 0xFF));
    apdu.append(char(recv & 0xFF));
    apdu.append(char((recv >> 8) & 0xFF));
    apdu.append(asdu);

    return apdu;
}

// ================= 定时器 =================
void Iec104Client::onT1Timeout()
{
    emit errorOccurred("T1 超时，断开连接");
    emit eventOccurred("T1 超时");
    m_socket->disconnectFromHost();
}

void Iec104Client::onT3Timeout()
{
    sendTestFrame();
}

void Iec104Client::onReconnectTimeout()
{
    if (m_state == Disconnected && !m_remoteIp.isEmpty()) {
        emit eventOccurred("自动重连...");
        connectTo(m_remoteIp, m_remotePort);
    }
}

void Iec104Client::onGITimeout()
{
    emit generalInterrogationComplete();
    emit eventOccurred("总召超时");
}
