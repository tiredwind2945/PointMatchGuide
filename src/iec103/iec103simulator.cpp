#include "iec103simulator.h"
#include "iec103defs.h"
#include "logging/logcategories.h"

#include <QDateTime>
#include <QDebug>

Iec103Simulator::Iec103Simulator(QObject *parent)
    : QObject(parent)
    , m_ft12(this)
{
    // 主站帧解析结果 → 本类应答处理
    connect(&m_ft12, &Iec103Ft12Parser::frameReceived,
            this, &Iec103Simulator::handleFrame);
    connect(&m_ft12, &Iec103Ft12Parser::parseError,
            this, [this](const QString &msg) { emit eventOccurred(QStringLiteral("链路解析错误：%1").arg(msg)); });
}

void Iec103Simulator::setPointTable(const Iec103PointTable &table)
{
    m_points = table;
    // 初始化测量/状态缓存
    m_measured.clear();
    m_status.clear();
    for (const Iec103Point &p : m_points.points()) {
        const quint16 key = p.funInfKey();
        if (p.type == PointType::YC)
            m_measured.insert(key, 0.0);
        else if (p.type == PointType::YX)
            m_status.insert(key, false);
    }
}

// ====================================================================
// 主站帧处理
// ====================================================================

void Iec103Simulator::appendData(const QByteArray &data)
{
    m_ft12.appendData(data);
}

void Iec103Simulator::feedFrame(const Iec103Frame &frame)
{
    handleFrame(frame);
}

void Iec103Simulator::handleFrame(const Iec103Frame &frame)
{
    // 地址域不匹配的帧忽略（非发给本装置）
    if (frame.address != m_address) {
        emit eventOccurred(QStringLiteral("忽略非本装置地址帧：%1").arg(frame.address));
        return;
    }

    // ---- 固定帧（链路管理命令）----
    if (frame.fixed) {
        switch (frame.control) {
        case CTRL_RESET_LINK:   // 复位链路
            emit eventOccurred(QStringLiteral("收到复位链路"));
            replyLinkAck();
            break;
        case CTRL_RESET_USER:   // 复位用户进程
            m_pendingEvents.clear();
            emit eventOccurred(QStringLiteral("收到复位用户进程"));
            replyLinkAck();
            break;
        case CTRL_TEST_LINK:    // 链路测试
            replyLinkConfirm();
            break;
        case CTRL_REQ_DATA_0:
        case CTRL_REQ_DATA_1:
        case CTRL_REQ_DATA_V0:   // 数据请求（轮询，含 0x6C 同字节的链路状态请求）
            replyMeasurements();
            break;
        case CTRL_REQ_RESP_0:
        case CTRL_REQ_RESP_1:
        case CTRL_REQ_RESP_V0:   // 数据请求（要求回答）
            replyMeasurements();
            break;
        case CTRL_RESET_FCB:    // 复位 FCB
            replyLinkAck();
            break;
        default:
            emit eventOccurred(QStringLiteral("未处理固定帧控制域 0x%1").arg(frame.control, 2, 16, QLatin1Char('0')));
            break;
        }
        return;
    }

    // ---- 可变帧（应用请求，从地址校验后解析 ASDU 决定应答）----
    const Iec103Asdu asdu = Iec103AsduDecoder::decode(frame.asdu);
    if (!asdu.valid) {
        emit eventOccurred(QStringLiteral("收到无法解析的可变帧"));
        return;
    }

    // 按 FUN/INF 请求分发（系统/通用功能）
    for (const Iec103InfoObject &obj : asdu.objects) {
        if (obj.fun == FUN_SYSTEM) {
            switch (obj.inf) {
            case INF_SYS_GI:       // 总召唤：回送测量 + 状态
                replyMeasurements();
                replyStatus();
                break;
            case INF_SYS_CLOCK:    // 时钟同步：回送确认
                emit eventOccurred(QStringLiteral("收到时钟同步"));
                replyLinkAck();
                break;
            case INF_SYS_TEST:     // 测试
                replyLinkConfirm();
                break;
            default:
                break;
            }
        } else if (obj.fun == FUN_GENERAL) {
            switch (obj.inf) {
            case INF_GEN_MEASURE:  // 读测量值
                replyMeasurements();
                break;
            case INF_GEN_STATUS:   // 读状态量
                replyStatus();
                break;
            case INF_GEN_EVENTS:   // 读事件
                replyEvents();
                break;
            default:
                break;
            }
        } else if (obj.fun == FUN_GENERIC || obj.fun == FUN_GENERIC_APP) {
            // 通用分类：暂以文本回执记录（定值操作属第三阶段，预留）
            emit eventOccurred(QStringLiteral("收到通用分类请求 GIN=%1").arg(obj.value.text));
        }
    }
}

// ====================================================================
// 模拟操作
// ====================================================================

void Iec103Simulator::setMeasuredValue(int fun, int inf, double rawValue)
{
    m_measured.insert(static_cast<quint16>((fun << 8) | inf), rawValue);
    emit eventOccurred(QStringLiteral("测量值修改 FUN=%1 INF=%2 = %3").arg(fun).arg(inf).arg(rawValue));
}

void Iec103Simulator::setStatusValue(int fun, int inf, bool on)
{
    m_status.insert(static_cast<quint16>((fun << 8) | inf), on);
    emit eventOccurred(QStringLiteral("状态修改 FUN=%1 INF=%2 = %3").arg(fun).arg(inf).arg(on ? "合" : "分"));
}

void Iec103Simulator::simulateProtectionAction(int fun, int inf, bool on)
{
    setStatusValue(fun, inf, on);
    // 保护动作同时产生一条带时标事件并自发上送
    m_pendingEvents.append(buildObjectEvent(static_cast<quint8>(fun),
                                            static_cast<quint8>(inf), on));
    emit eventOccurred(QStringLiteral("模拟保护动作 FUN=%1 INF=%2 %3").arg(fun).arg(inf).arg(on ? "动作" : "复归"));
    replyEvents();
}

void Iec103Simulator::sendSpontaneousEvent(int fun, int inf, bool on)
{
    m_pendingEvents.append(buildObjectEvent(static_cast<quint8>(fun),
                                            static_cast<quint8>(inf), on));
    emit eventOccurred(QStringLiteral("主动上送事件 FUN=%1 INF=%2 %3").arg(fun).arg(inf).arg(on ? "动作" : "复归"));
    replyEvents();
}

void Iec103Simulator::sendSpontaneousMessage(int inf)
{
    emit eventOccurred(QStringLiteral("主动上送报文 INF=%1").arg(inf));
    // 报文对象：FUN(系统=240) INF + CP24Time2a
    QByteArray obj;
    obj.append(static_cast<char>(FUN_SYSTEM));
    obj.append(static_cast<char>(inf));
    obj.append(encodeTime24());
    const QByteArray asdu = buildAsdu(TYP_TIME_TAGGED, COT_SPONTANEOUS, {obj});
    sendVariableFrame(CTRL_DATA, asdu);
}

double Iec103Simulator::measuredValue(int fun, int inf) const
{
    return m_measured.value(static_cast<quint16>((fun << 8) | inf), 0.0);
}

bool Iec103Simulator::statusValue(int fun, int inf) const
{
    return m_status.value(static_cast<quint16>((fun << 8) | inf), false);
}

// ====================================================================
// 应答组帧
// ====================================================================

void Iec103Simulator::replyLinkAck()
{
    const QByteArray frame = Iec103Ft12Parser::buildFixedFrame(CTRL_ACK, m_address);
    emit frameToSend(frame);
}

void Iec103Simulator::replyLinkConfirm()
{
    const QByteArray frame = Iec103Ft12Parser::buildFixedFrame(CTRL_LINK_CONFIRM, m_address);
    emit frameToSend(frame);
}

void Iec103Simulator::replyNoData()
{
    const QByteArray frame = Iec103Ft12Parser::buildFixedFrame(CTRL_NO_DATA, m_address);
    emit frameToSend(frame);
}

void Iec103Simulator::replyMeasurements()
{
    QVector<QByteArray> objects;
    for (const Iec103Point &p : m_points.points()) {
        if (p.type != PointType::YC)
            continue;
        const quint16 key = p.funInfKey();
        if (m_measured.contains(key))
            objects.append(buildObjectMeasured(static_cast<quint8>(p.fun),
                                               static_cast<quint8>(p.inf),
                                               m_measured.value(key)));
    }
    if (objects.isEmpty()) {
        replyNoData();
        return;
    }
    sendVariableFrame(CTRL_DATA,
                      buildAsdu(TYP_MEASURED, COT_REQUEST, objects));
}

void Iec103Simulator::replyStatus()
{
    QVector<QByteArray> objects;
    for (const Iec103Point &p : m_points.points()) {
        if (p.type != PointType::YX)
            continue;
        const quint16 key = p.funInfKey();
        if (m_status.contains(key))
            objects.append(buildObjectStatus(static_cast<quint8>(p.fun),
                                             static_cast<quint8>(p.inf),
                                             m_status.value(key)));
    }
    if (objects.isEmpty()) {
        replyNoData();
        return;
    }
    sendVariableFrame(CTRL_DATA,
                      buildAsdu(TYP_STATUS, COT_REQUEST, objects));
}

void Iec103Simulator::replyEvents()
{
    if (m_pendingEvents.isEmpty()) {
        replyNoData();
        return;
    }
    const QByteArray asdu = buildAsdu(TYP_EVENT, COT_SPONTANEOUS, m_pendingEvents);
    m_pendingEvents.clear();
    sendVariableFrame(CTRL_UNSOLICITED, asdu);
}

void Iec103Simulator::sendVariableFrame(quint8 ctrl, const QByteArray &asdu)
{
    const QByteArray frame = Iec103Ft12Parser::buildVariableFrame(ctrl, m_address, asdu);
    // 组帧失败（ASDU 超长）时放弃发送，避免把空帧/截断数据发到线上
    if (frame.isEmpty()) {
        emit eventOccurred(QStringLiteral("组帧失败，放弃发送（ASDU 超长）"));
        return;
    }
    emit frameToSend(frame);
}

// ====================================================================
// ASDU / 对象构造
// ====================================================================

QByteArray Iec103Simulator::buildAsdu(quint8 typeId, quint8 cot,
                                      const QVector<QByteArray> &objects) const
{
    QByteArray asdu;
    asdu.append(static_cast<char>(typeId));
    asdu.append(static_cast<char>(qBound(0, objects.size(), 127)));   // VSQ：个数，SQ=0
    asdu.append(static_cast<char>(cot));
    asdu.append(static_cast<char>(m_address));                        // 公共地址
    for (const QByteArray &obj : objects)
        asdu.append(obj);
    return asdu;
}

QByteArray Iec103Simulator::buildObjectMeasured(quint8 fun, quint8 inf, double rawValue)
{
    QByteArray obj;
    obj.append(static_cast<char>(fun));
    obj.append(static_cast<char>(inf));
    const qint16 nva = static_cast<qint16>(qBound(-32768.0,
                                                 static_cast<double>(qRound(rawValue)),
                                                 32767.0));
    obj.append(static_cast<char>(nva & 0xFF));
    obj.append(static_cast<char>((nva >> 8) & 0xFF));
    return obj;
}

QByteArray Iec103Simulator::buildObjectStatus(quint8 fun, quint8 inf, bool on)
{
    QByteArray obj;
    obj.append(static_cast<char>(fun));
    obj.append(static_cast<char>(inf));
    obj.append(static_cast<char>(on ? 0x01 : 0x00));
    return obj;
}

QByteArray Iec103Simulator::buildObjectEvent(quint8 fun, quint8 inf, bool on)
{
    QByteArray obj;
    obj.append(static_cast<char>(fun));
    obj.append(static_cast<char>(inf));
    obj.append(static_cast<char>(on ? 0x01 : 0x00));
    obj.append(encodeTime24());
    return obj;
}

QByteArray Iec103Simulator::encodeTime24()
{
    QByteArray b(3, 0);
    const QDateTime now = QDateTime::currentDateTime();
    const int msTotal = now.time().second() * 1000 + now.time().msec();
    b[0] = static_cast<char>(msTotal & 0xFF);
    b[1] = static_cast<char>((msTotal >> 8) & 0xFF);
    b[2] = static_cast<char>(now.time().minute() & 0x3F);
    return b;
}
