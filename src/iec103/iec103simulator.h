#pragma once

#include <QHash>
#include <QObject>
#include <QVector>

#include "iec103asdu.h"
#include "iec103ft12.h"
#include "iec103point.h"

// ====================================================================
// IEC103 保护装置模拟器（从站侧）
//
// 模拟保护/测控装置行为：
//   - 响应主站轮询（固定帧 FC=3/4）：回送测量/状态数据帧或"无数据"
//   - 响应链路复位/链路测试：回送确认
//   - 响应读测量/读状态/读事件请求（可变帧）：回送对应 ASDU
//   - 主动上送事件（自发帧）、修改测量值、模拟保护动作
//
// 输出经 frameToSend 信号交回主站/上层发送（本类不持有串口）。
// 测量值以归一化原始值（NVA）编码，工程值换算由主站点表 scale 完成。
// 说明：为简化模拟，暂不校验主站数据请求帧的 FCB/FCV 位（接受任意 FCB）。
// ====================================================================

/// IEC103 保护装置模拟器
class Iec103Simulator : public QObject
{
    Q_OBJECT
public:
    explicit Iec103Simulator(QObject *parent = nullptr);

    /// 设置装置（从站）地址（地址域/公共地址）
    void setAddress(quint8 address) { m_address = address; }
    quint8 address() const { return m_address; }

    /// 设置点表（测量/状态点的 FUN+INF 定义）
    void setPointTable(const Iec103PointTable &table);

    /// 主站原始字节入口（内部经 FT1.2 拆帧）
    void appendData(const QByteArray &data);
    /// 主站帧入口（测试/工具直接喂入）
    void feedFrame(const Iec103Frame &frame);

    // ---- 模拟操作 ----
    /// 修改测量值（归一化原始值），下一轮询回送
    void setMeasuredValue(int fun, int inf, double rawValue);
    /// 修改状态量并回送
    void setStatusValue(int fun, int inf, bool on);
    /// 模拟保护动作：修改状态并主动上送事件（Type 5，COT=自发）
    void simulateProtectionAction(int fun, int inf, bool on);
    /// 主动上送一条事件（不带状态修改）
    void sendSpontaneousEvent(int fun, int inf, bool on);
    /// 主动上送一条报文（Type 1，COT=自发；报文内容由 INF 序号表达）
    void sendSpontaneousMessage(int inf);

    /// 当前测量值（调试/对点验证）
    double measuredValue(int fun, int inf) const;
    /// 当前状态值（调试/对点验证）
    bool statusValue(int fun, int inf) const;

signals:
    /// 需要发送到主站的帧字节（主站负责写入串口）
    void frameToSend(const QByteArray &frameBytes);
    /// 模拟器行为事件（日志/界面提示）
    void eventOccurred(const QString &event);

private:
    void handleFrame(const Iec103Frame &frame);

    // 应答组帧
    void replyLinkAck();                 // 链路复位确认
    void replyLinkConfirm();             // 链路测试确认
    void replyNoData();                  // 无数据
    void replyMeasurements();            // 测量值 ASDU（Type 3）
    void replyStatus();                  // 状态量 ASDU（Type 4）
    void replyEvents();                  // 事件 ASDU（Type 5）

    /// 构造 ASDU（header + 若干 FUN/INF 数据对象），返回字节串
    QByteArray buildAsdu(quint8 typeId, quint8 cot,
                         const QVector<QByteArray> &objects) const;
    /// 组装测量值对象：FUN INF + NVA(2)
    static QByteArray buildObjectMeasured(quint8 fun, quint8 inf, double rawValue);
    /// 组装状态量对象：FUN INF + SPI(1)
    static QByteArray buildObjectStatus(quint8 fun, quint8 inf, bool on);
    /// 组装事件对象：FUN INF + 值(1) + CP24Time2a(3)
    static QByteArray buildObjectEvent(quint8 fun, quint8 inf, bool on);
    /// CP24Time2a 编码（当前时间）
    static QByteArray encodeTime24();

    /// 发送可变帧数据（控制域 = 数据或自发）
    void sendVariableFrame(quint8 ctrl, const QByteArray &asdu);

    Iec103Ft12Parser m_ft12;              ///< 接收主站帧的链路解析器
    Iec103PointTable m_points;            ///< 点表
    quint8 m_address = 1;                 ///< 从站地址
    QHash<quint16, double> m_measured;    ///< FUN+INF → 测量原始值
    QHash<quint16, bool> m_status;        ///< FUN+INF → 状态
    QVector<QByteArray> m_pendingEvents;  ///< 待上送事件对象（字节）
};
