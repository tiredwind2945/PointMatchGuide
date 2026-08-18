#include "iec104serverworker.h"
#include "iec104defs.h"
#include "dbtypes.h"

#include <QTimer>
#include <QDateTime>
#include <algorithm>
#include <cstring>

// ================= 构造 / 析构 =================
Iec104ServerWorker::Iec104ServerWorker(QObject *parent)
    : QObject(parent)
{
}

Iec104ServerWorker::~Iec104ServerWorker()
{
    // 服务端资源在 shutdown() 中已释放；此处仅兜底清理轮询定时器
    stopPollTimer();
}

// ================= 服务端管理 =================
void Iec104ServerWorker::startServer(const QString &ip, int port, quint16 asduAddr)
{
    stopServer();
    m_asduAddr = asduAddr;

    m_slave = CS104_Slave_create(100, 100);
    if (m_slave == nullptr) {
        emit serverStartFailed(QStringLiteral("创建 104 服务端实例失败"));
        return;
    }

    // 应用层参数：COT/CA 均按两字节（与主站模拟客户端一致）
    CS101_AppLayerParameters alParams = CS104_Slave_getAppLayerParameters(m_slave);
    alParams->sizeOfCOT = 2;
    alParams->sizeOfCA = 2;

    CS104_Slave_setLocalAddress(m_slave, ip.toUtf8().constData());
    CS104_Slave_setLocalPort(m_slave, port);
    CS104_Slave_setMaxOpenConnections(m_slave, 4);
    CS104_Slave_setServerMode(m_slave, CS104_MODE_SINGLE_REDUNDANCY_GROUP);

    // 注册回调（均在工作者线程调用）
    CS104_Slave_setConnectionRequestHandler(m_slave,
                                            &Iec104ServerWorker::connectionRequestHandler, this);
    CS104_Slave_setConnectionEventHandler(m_slave,
                                          &Iec104ServerWorker::connectionEventHandler, this);
    CS104_Slave_setInterrogationHandler(m_slave,
                                        &Iec104ServerWorker::interrogationHandler, this);
    CS104_Slave_setClockSyncHandler(m_slave, &Iec104ServerWorker::clockSyncHandler, this);
    CS104_Slave_setASDUHandler(m_slave, &Iec104ServerWorker::asduHandler, this);
    CS104_Slave_setRawMessageHandler(m_slave, &Iec104ServerWorker::rawMessageHandler, this);

    // 非阻塞启动监听：绑定成功即开始接受连接，具体成败由 isRunning 判定
    CS104_Slave_startThreadless(m_slave);
    if (CS104_Slave_isRunning(m_slave) == false) {
        const QString reason = QString("启动 104 服务端失败（IP=%1:%2）").arg(ip).arg(port);
        CS104_Slave_destroy(m_slave);
        m_slave = nullptr;
        emit serverStartFailed(reason);
        return;
    }

    startPollTimer();
    emit eventOccurred(QString("104 服务端已启动（%1:%2，公共地址 %3）")
                           .arg(ip).arg(port).arg(m_asduAddr));
    emit serverStarted();
}

void Iec104ServerWorker::stopServer()
{
    stopPollTimer();
    m_pendingCommands.clear();

    if (m_slave == nullptr)
        return;

    if (CS104_Slave_isRunning(m_slave))
        CS104_Slave_stopThreadless(m_slave);
    CS104_Slave_destroy(m_slave);
    m_slave = nullptr;
    emit serverStopped();
    emit eventOccurred("104 服务端已停止");
}

void Iec104ServerWorker::shutdown()
{
    stopServer();
    emit shutdownFinished();
}

void Iec104ServerWorker::setPointValue(int ioa, int type, bool yxOn, float ycValue,
                                       quint8 quality, bool spontaneous)
{
    ServerPoint pt;
    pt.type = type;
    pt.yxOn = yxOn;
    pt.ycValue = ycValue;
    pt.quality = quality;
    m_points.insert(ioa, pt);

    if (!spontaneous || m_slave == nullptr || !CS104_Slave_isRunning(m_slave))
        return;

    // 自发上送：与总召应答同一字节构造（现场线规：遥信带 QDS、遥测 TI=13 float+QDS）
    const quint8 cot = COT_SPONT;
    const QByteArray asduBytes = buildPointAsdu(ioa, pt, cot, m_asduAddr);
    CS101_AppLayerParameters alParams = CS104_Slave_getAppLayerParameters(m_slave);
    CS101_ASDU asdu = CS101_ASDU_createFromBuffer(
        alParams, reinterpret_cast<uint8_t *>(const_cast<char *>(asduBytes.constData())),
        asduBytes.size());
    if (asdu == nullptr)
        return;
    CS104_Slave_enqueueASDU(m_slave, asdu);
    CS101_ASDU_destroy(asdu);
    emit eventOccurred(QString("自发上送 IOA=%1").arg(ioa));
}

void Iec104ServerWorker::removePoint(int ioa)
{
    m_points.remove(ioa);
    emit eventOccurred(QString("删除点 IOA=%1").arg(ioa));
}

// ================= lib60870 回调 =================
bool Iec104ServerWorker::connectionRequestHandler(void *parameter, const char *ipAddress)
{
    auto *self = static_cast<Iec104ServerWorker *>(parameter);
    emit self->eventOccurred(QString("连接请求：%1").arg(QString::fromUtf8(ipAddress)));
    return true;   // 全部接受（测试/验收场景）
}

void Iec104ServerWorker::connectionEventHandler(void *parameter, IMasterConnection connection,
                                                CS104_PeerConnectionEvent event)
{
    // 获取客户端 IP 地址（连接未就绪时返回空串）
    char ipBuf[64] = {0};
    if (connection)
        IMasterConnection_getPeerAddress(connection, ipBuf, sizeof(ipBuf));
    const QString peerIp = QString::fromUtf8(ipBuf);

    auto *self = static_cast<Iec104ServerWorker *>(parameter);
    switch (event) {
    case CS104_CON_EVENT_CONNECTION_OPENED:
        emit self->eventOccurred(QString("客户端已连接（%1）").arg(peerIp));
        emit self->clientConnected(peerIp);
        break;
    case CS104_CON_EVENT_CONNECTION_CLOSED:
        self->m_pendingCommands.remove(reinterpret_cast<quintptr>(connection));
        emit self->eventOccurred(QString("客户端已断开（%1）").arg(peerIp));
        emit self->clientDisconnected(peerIp);
        break;
    case CS104_CON_EVENT_ACTIVATED:
        emit self->eventOccurred("链路激活（STARTDT 确认）");
        break;
    case CS104_CON_EVENT_DEACTIVATED:
        self->m_pendingCommands.remove(reinterpret_cast<quintptr>(connection));
        emit self->eventOccurred("链路去激活（STOPDT）");
        break;
    }
}

bool Iec104ServerWorker::interrogationHandler(void *parameter, IMasterConnection connection,
                                              CS101_ASDU asdu, uint8_t qoi)
{
    auto *self = static_cast<Iec104ServerWorker *>(parameter);
    self->handleInterrogation(connection, asdu, qoi);
    return true;
}

bool Iec104ServerWorker::clockSyncHandler(void *parameter, IMasterConnection connection,
                                          CS101_ASDU asdu, CP56Time2a newTime)
{
    Q_UNUSED(connection);
    Q_UNUSED(asdu);
    auto *self = static_cast<Iec104ServerWorker *>(parameter);
    emit self->eventOccurred(QString("收到时钟同步（时标 %1:%2:%3.%4）")
                                 .arg(CP56Time2a_getHour(newTime))
                                 .arg(CP56Time2a_getMinute(newTime))
                                 .arg(CP56Time2a_getSecond(newTime))
                                 .arg(CP56Time2a_getMillisecond(newTime)));
    return true;   // 返回 true 由库自动回 ACT_CON
}

bool Iec104ServerWorker::asduHandler(void *parameter, IMasterConnection connection,
                                     CS101_ASDU asdu)
{
    auto *self = static_cast<Iec104ServerWorker *>(parameter);
    const quint8 type = static_cast<quint8>(CS101_ASDU_getTypeID(asdu));
    if (type == C_SC_NA_1 || type == C_SE_NC_1) {
        self->handleCommand(connection, asdu);
        return true;
    }
    // 主站上送的遥信/遥测（主站模拟“发送遥信/遥测”功能）：更新点值并展示
    if (type == M_SP_NA_1 || type == M_DP_NA_1
        || type == M_SP_TA_1 || type == M_DP_TA_1
        || type == M_SP_TB_1 || type == M_DP_TB_1
        || type == M_ME_NA_1 || type == M_ME_NB_1 || type == M_ME_NC_1
        || type == PMG_M_ME_NB_1 || type == PMG_M_ME_ND_1
        || type == M_ME_TD_1 || type == M_ME_TE_1 || type == M_ME_TF_1) {
        self->handleDataAsdu(connection, asdu);
        return true;
    }
    // 其它类型：仅记录，不确认
    emit self->eventOccurred(QString("收到未处理 ASDU：TI=%1").arg(type));
    return true;
}

void Iec104ServerWorker::rawMessageHandler(void *parameter, IMasterConnection connection,
                                           uint8_t *msg, int msgSize, bool sent)
{
    Q_UNUSED(connection);
    auto *self = static_cast<Iec104ServerWorker *>(parameter);
    const QByteArray frame(reinterpret_cast<const char *>(msg), msgSize);
    if (sent)
        emit self->frameSent(frame);
    else
        emit self->frameReceived(frame);
}

// ================= 总召应答 =================
void Iec104ServerWorker::handleInterrogation(IMasterConnection connection,
                                             CS101_ASDU asdu, uint8_t qoi)
{
    const int reqCa = CS101_ASDU_getCA(asdu);
    emit eventOccurred(QString("收到总召（QOI=%1，CA=%2）").arg(qoi).arg(reqCa));
    if (qoi != 20) {
        // 非总召唤（分组召唤）：按否定确认处理
        IMasterConnection_sendACT_CON(connection, asdu, true);
        return;
    }

    IMasterConnection_sendACT_CON(connection, asdu, false);

    // 按 IOA 升序上送当前全部点值（COT=20 总召唤，单对象一帧）
    QList<int> ioas = m_points.keys();
    std::sort(ioas.begin(), ioas.end());
    for (int ioa : ioas) {
        const ServerPoint &pt = m_points.value(ioa);
        const QByteArray asduBytes = buildPointAsdu(ioa, pt, COT_INTROGEN,
                                                    static_cast<quint16>(reqCa));
        sendAsduTo(connection, asduBytes);
    }

    // 总召结束（ACT_TERM）：标准 C_IC_NA_1 + COT=10，信息体 IOA=0/QOI=20。
    // 不直接使用库 sendACT_TERM（其不设置类型 ID，接收侧按 TI=100 识别会失败）。
    QByteArray term;
    term.append(char(C_IC_NA_1));
    term.append(char(1));                 // VSQ 单对象
    term.append(char(COT_ACT_TERM));      // 10
    term.append(char(0));                 // OA
    term.append(char(reqCa & 0xFF));
    term.append(char((reqCa >> 8) & 0xFF));
    term.append(char(0));                 // IOA 低
    term.append(char(0));                 // IOA 中
    term.append(char(0));                 // IOA 高
    term.append(char(20));                // QOI = 20（总召唤）
    sendAsduTo(connection, term);
    emit eventOccurred(QString("总召应答完成（%1 点）").arg(m_points.size()));
}

// ================= 遥控/遥调命令 =================
void Iec104ServerWorker::handleCommand(IMasterConnection connection, CS101_ASDU asdu)
{
    const quint8 type = static_cast<quint8>(CS101_ASDU_getTypeID(asdu));
    const int cot = CS101_ASDU_getCOT(asdu);
    const bool isYt = (type == C_SE_NC_1);

    // 直接按字节解析信息体（与 Iec104Client 发送侧字节布局一致）：
    //   IOA(3) + SCO/SEP(1) [+ float(4) + QDS(1)（遥调）]
    const uint8_t *payload = CS101_ASDU_getPayload(asdu);
    const int size = CS101_ASDU_getPayloadSize(asdu);
    if (size < 4) {
        emit eventOccurred("收到命令但信息体长度不足");
        return;
    }

    const quint32 ioa = static_cast<quint32>(payload[0])
                      | (static_cast<quint32>(payload[1]) << 8)
                      | (static_cast<quint32>(payload[2]) << 16);
    const quint8 cmd = payload[3];
    const quint16 reqCa = static_cast<quint16>(CS101_ASDU_getCA(asdu));

    bool select = false;
    bool close  = false;
    float value = 0.0f;
    QString desc;

    if (isYt) {
        // 遥调 SEP：S/E 位兼容国标 bit0 与南网 bit7
        select = ((cmd & 0x01) != 0) || ((cmd & 0x80) != 0);
        if (size >= 8) {
            quint32 raw = static_cast<quint32>(payload[4])
                        | (static_cast<quint32>(payload[5]) << 8)
                        | (static_cast<quint32>(payload[6]) << 16)
                        | (static_cast<quint32>(payload[7]) << 24);
            memcpy(&value, &raw, sizeof(value));
        }
        desc = QString("%1 IOA=%2 值=%3")
                   .arg(cot == COT_DEACT ? "遥调撤销"
                        : (select ? "遥调预置" : "遥调执行"))
                   .arg(ioa).arg(value, 0, 'f', 2);
    } else {
        // 遥控 SCO 两种现场布局兼容解析：
        //   国标标准：bit0=S/E（1选择/0执行），bit4-5=DCS（01=分、10=合）
        //   南网扩展（南瑞 PCS）：bit0=SCS（0=分、1=合），bit7=S/E（1选择/0执行）
        // 判定：bit7 置位→南网选择；bit4/5 置位→国标（按 DCS 取合/分）；
        //       两者皆无→南网执行（合/分取 bit0）
        const bool nariSelect = (cmd & 0x80) != 0;
        const bool stdDcs     = (cmd & 0x30) != 0;
        if (nariSelect || !stdDcs) {
            select = nariSelect;
            close  = (cmd & 0x01) != 0;   // 南网 SCS：1=合 0=分
        } else {
            select = (cmd & 0x01) != 0;
            close  = (cmd & 0x20) != 0;   // 国标 DCS：0x20=合 0x10=分
        }
        desc = QString("%1 IOA=%2 %3")
                   .arg(cot == COT_DEACT ? "遥控撤销"
                        : (select ? "遥控选择" : "遥控执行"))
                   .arg(ioa).arg(close ? "控合" : "控分");
    }
    emit commandReceived(type, ioa, desc);
    emit eventOccurred("收到命令：" + desc);

    // 选择成功后按连接保存预置；执行必须与同一连接的预置严格匹配。
    const quintptr connectionKey = reinterpret_cast<quintptr>(connection);
    bool accepted = true;
    if (cot == COT_DEACT) {
        accepted = m_pendingCommands.remove(connectionKey) > 0;
    } else if (select) {
        PendingCommand pending;
        pending.type = type;
        pending.ioa = ioa;
        pending.close = close;
        pending.value = value;
        pending.selectedAtMs = QDateTime::currentMSecsSinceEpoch();
        m_pendingCommands.insert(connectionKey, pending);
    } else {
        const auto pending = m_pendingCommands.constFind(connectionKey);
        const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
        accepted = pending != m_pendingCommands.constEnd()
                && pending->type == type
                && pending->ioa == ioa
                && nowMs - pending->selectedAtMs <= 30000
                && (isYt ? pending->value == value : pending->close == close);
        if (accepted)
            m_pendingCommands.remove(connectionKey);
    }

    // 回确认：拒绝无预置/不匹配的执行，并通过 COT 的 P/N 位明确返回否定确认。
    QByteArray a;
    a.append(char(type));
    a.append(char(1));                 // VSQ 单对象
    quint8 confirmCot = cot == COT_DEACT ? COT_DEACT_CON : COT_ACT_CON;
    if (!accepted)
        confirmCot |= 0x40;
    a.append(char(confirmCot));
    a.append(char(0));                 // OA
    a.append(char(reqCa & 0xFF));
    a.append(char((reqCa >> 8) & 0xFF));
    a.append(reinterpret_cast<const char *>(payload), size);
    sendAsduTo(connection, a);

    if (!accepted) {
        emit eventOccurred(QString("拒绝命令：未找到匹配的预置（TI=%1，IOA=%2）")
                               .arg(type).arg(ioa));
        return;
    }

    // 执行（非选择/非撤销）联动：模拟装置动作——更新点值并自发上送变位/遥测，
    // 使“主站模拟 → 104服务端”闭环可见（点表需包含该 IOA 的反馈点）
    const bool execute = !select && cot != COT_DEACT;
    if (!execute)
        return;
    auto it = m_points.find(static_cast<int>(ioa));
    if (it == m_points.end()) {
        emit eventOccurred(QString("遥控/遥调执行 IOA=%1：点表无此点，仅确认未联动")
                               .arg(ioa));
        return;
    }
    ServerPoint &pt = it.value();
    if (isYt) {
        pt.type    = PointType::YC;
        pt.ycValue = value;
        pt.quality = 0;
        emit pointUpdated(static_cast<int>(ioa), pt.type, pt.yxOn, pt.ycValue, pt.quality);
        emit eventOccurred(QString("遥调执行联动：IOA=%1 值=%2，上送遥测")
                               .arg(ioa).arg(value, 0, 'f', 2));
    } else {
        // 保持原类型（遥控点显示“遥控”，值显示合/分）；
        // 发送帧由 buildPointAsdu 按非 YC 类型自动用单点遥信
        pt.yxOn    = close;
        pt.quality = 0;
        emit pointUpdated(static_cast<int>(ioa), pt.type, pt.yxOn, pt.ycValue, pt.quality);
        emit eventOccurred(QString("遥控执行联动：IOA=%1 %2，上送变位遥信")
                               .arg(ioa).arg(close ? "控合" : "控分"));
    }
    sendAsduTo(connection, buildPointAsdu(static_cast<int>(ioa), pt, COT_SPONT, m_asduAddr));
}

// 处理主站上送的遥信/遥测（主站模拟“发送遥信/遥测”）：
// 更新点值作为总召数据源，并转发界面展示。数据帧无需回确认。
void Iec104ServerWorker::handleDataAsdu(IMasterConnection connection, CS101_ASDU asdu)
{
    Q_UNUSED(connection);
    const quint8 type = static_cast<quint8>(CS101_ASDU_getTypeID(asdu));
    const quint8 vsq  = static_cast<quint8>(CS101_ASDU_getVSQ(asdu));
    const int objCount = (vsq & 0x7F) > 0 ? (vsq & 0x7F) : 1;
    const bool seq = (vsq & 0x80) != 0;
    const uint8_t *payload = CS101_ASDU_getPayload(asdu);
    const int size = CS101_ASDU_getPayloadSize(asdu);

    // 按类型判定数据分类与各字段字节数
    // 遥信类型（值 1 字节）：含无时标/带CP24Time2a/带CP56Time2a
    const bool isYx = (type == M_SP_NA_1 || type == M_DP_NA_1
                    || type == M_SP_TA_1 || type == M_DP_TA_1
                    || type == M_SP_TB_1 || type == M_DP_TB_1);
    const bool isDouble = (type == M_DP_NA_1 || type == M_DP_TA_1 || type == M_DP_TB_1);

    // 时标字节数：CP24Time2a=3、CP56Time2a=7、无=0
    int tsBytes = 0;
    if (type == M_SP_TA_1 || type == M_DP_TA_1)
        tsBytes = 3;
    else if (type == M_SP_TB_1 || type == M_DP_TB_1
             || type == M_ME_TD_1 || type == M_ME_TE_1 || type == M_ME_TF_1)
        tsBytes = 7;

    // 遥测值字节数与格式判定
    int valBytes = 1;
    bool isFloat = false;
    if (!isYx) {
        if (type == M_ME_NC_1 || type == PMG_M_ME_ND_1 || type == M_ME_TF_1) {
            valBytes = 4;
            isFloat = true;
        } else {
            valBytes = 2;  // M_ME_NA_1、M_ME_NB_1、PMG_M_ME_NB_1、M_ME_TD_1、M_ME_TE_1
        }
    }

    // QDS 判定：M_ME_NA_1(9) 无 QDS；M_ME_NC_1(13) 双布局（有/无 QDS）；
    // 遥信标准类型(1/3) 可选 QDS；其余均有 QDS；带时标的遥信(2/4/30/31)按标准无 QDS
    bool hasQds = true;
    if (type == M_ME_NA_1) {
        hasQds = false;
    } else if (type == M_ME_NC_1) {
        int totalWithQds = 0;
        int totalNoQds   = 0;
        for (int i = 0; i < objCount; ++i) {
            const int ioaBytes = (i == 0 || !seq) ? 3 : 0;
            totalWithQds += ioaBytes + valBytes + 1;
            totalNoQds   += ioaBytes + valBytes;
        }
        hasQds = (totalWithQds == size) || (totalNoQds != size);
    } else if (type == M_SP_NA_1 || type == M_DP_NA_1) {
        int totalWithQds = 0;
        int totalNoQds   = 0;
        for (int i = 0; i < objCount; ++i) {
            const int ioaBytes = (i == 0 || !seq) ? 3 : 0;
            totalWithQds += ioaBytes + 1 + 1;
            totalNoQds   += ioaBytes + 1;
        }
        hasQds = (totalWithQds == size) || (totalNoQds != size);
    }
    // 带时标的遥信(2/4/30/31)按标准 IEC 布局无 QDS
    if (type == M_SP_TA_1 || type == M_DP_TA_1 || type == M_SP_TB_1 || type == M_DP_TB_1)
        hasQds = false;

    int pos = 0;
    quint32 baseIoa = 0;
    for (int i = 0; i < objCount; ++i) {
        const int needIoa = (i == 0 || !seq) ? 3 : 0;
        const int objBytes = needIoa + valBytes + (hasQds ? 1 : 0) + tsBytes;
        if (pos + objBytes > size)
            break;

        quint32 ioa = baseIoa;
        if (needIoa > 0) {
            ioa = static_cast<quint32>(payload[pos])
                | (static_cast<quint32>(payload[pos + 1]) << 8)
                | (static_cast<quint32>(payload[pos + 2]) << 16);
            baseIoa = ioa;
            pos += 3;
        } else {
            ioa = baseIoa + i;
        }

        const quint8 quality = hasQds ? payload[pos + valBytes] : 0;
        const int tsOffset = pos + valBytes + (hasQds ? 1 : 0);

        if (isYx) {
            const bool on = isDouble
                ? ((payload[pos] & 0x03) == 2)
                : ((payload[pos] & 0x01) != 0);
            ServerPoint pt;
            pt.type    = PointType::YX;
            pt.yxOn    = on;
            pt.quality = quality;
            m_points.insert(static_cast<int>(ioa), pt);
            emit pointUpdated(static_cast<int>(ioa), pt.type, pt.yxOn, pt.ycValue, pt.quality);
            emit eventOccurred(QString("收到主站上送遥信 IOA=%1 值=%2")
                                   .arg(ioa).arg(on ? "合" : "分"));
        } else {
            float v = 0.0f;
            if (isFloat) {
                quint32 raw = static_cast<quint32>(payload[pos])
                            | (static_cast<quint32>(payload[pos + 1]) << 8)
                            | (static_cast<quint32>(payload[pos + 2]) << 16)
                            | (static_cast<quint32>(payload[pos + 3]) << 24);
                memcpy(&v, &raw, sizeof(v));
            } else {
                const qint16 nva = static_cast<qint16>(
                    static_cast<quint8>(payload[pos])
                    | (static_cast<quint8>(payload[pos + 1]) << 8));
                v = static_cast<float>(nva) / 32767.0f;
            }
            ServerPoint pt;
            pt.type    = PointType::YC;
            pt.ycValue = v;
            pt.quality = quality;
            m_points.insert(static_cast<int>(ioa), pt);
            emit pointUpdated(static_cast<int>(ioa), pt.type, pt.yxOn, pt.ycValue, pt.quality);
            emit eventOccurred(QString("收到主站上送遥测 IOA=%1 值=%2")
                                   .arg(ioa).arg(v, 0, 'f', 2));
        }
        pos = tsOffset + tsBytes;
    }
}

// ================= ASDU 构造与发送 =================
QByteArray Iec104ServerWorker::buildPointAsdu(int ioa, const ServerPoint &pt, quint8 cot,
                                              quint16 ca) const
{
    QByteArray a;
    a.append(char(pt.type == PointType::YC ? M_ME_NC_1 : M_SP_NA_1));
    a.append(char(1));                 // VSQ 单对象
    a.append(char(cot));
    a.append(char(0));                 // OA
    a.append(char(ca & 0xFF));
    a.append(char((ca >> 8) & 0xFF));
    a.append(char(ioa & 0xFF));
    a.append(char((ioa >> 8) & 0xFF));
    a.append(char((ioa >> 16) & 0xFF));
    if (pt.type == PointType::YC) {
        // 短浮点遥测：IEEE 754 32bit 小端 + QDS（现场线规，与 Iec104Client::sendYC 一致）
        quint32 raw;
        memcpy(&raw, &pt.ycValue, sizeof(raw));
        a.append(char(raw & 0xFF));
        a.append(char((raw >> 8) & 0xFF));
        a.append(char((raw >> 16) & 0xFF));
        a.append(char((raw >> 24) & 0xFF));
        a.append(char(pt.quality));
    } else {
        // 单点遥信：SPI + QDS（现场线规，与 Iec104Client::sendYX 一致）
        a.append(char(pt.yxOn ? 1 : 0));
        a.append(char(pt.quality));
    }
    return a;
}

void Iec104ServerWorker::sendAsduTo(IMasterConnection connection, const QByteArray &asduBytes)
{
    if (connection == nullptr || asduBytes.size() < 6)
        return;
    CS101_AppLayerParameters alParams = IMasterConnection_getApplicationLayerParameters(connection);
    CS101_ASDU asdu = CS101_ASDU_createFromBuffer(
        alParams, reinterpret_cast<uint8_t *>(const_cast<char *>(asduBytes.constData())),
        asduBytes.size());
    if (asdu == nullptr)
        return;
    IMasterConnection_sendASDU(connection, asdu);
    CS101_ASDU_destroy(asdu);
}

// ================= 轮询 =================
void Iec104ServerWorker::startPollTimer()
{
    stopPollTimer();
    m_pollTimer = new QTimer(this);
    m_pollTimer->setInterval(20);
    connect(m_pollTimer, &QTimer::timeout, this, [this]() {
        if (m_slave != nullptr)
            CS104_Slave_tick(m_slave);
    });
    m_pollTimer->start();
}

void Iec104ServerWorker::stopPollTimer()
{
    if (m_pollTimer) {
        m_pollTimer->stop();
        delete m_pollTimer;
        m_pollTimer = nullptr;
    }
}
