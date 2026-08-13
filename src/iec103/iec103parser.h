#pragma once

#include <QObject>
#include <QVector>

#include "iec103asdu.h"
#include "iec103ft12.h"
#include "iec103point.h"

// ====================================================================
// IEC103 数据解析门面（解析流水线）
//
// 数据流：串口原始字节 → FT1.2 链路解析 → ASDU 解析 → 信息对象
//         → FUN/INF 点表匹配 → 统一点模型（DevicePoint）
//
// 使用方式：
//   Iec103Parser parser;
//   parser.setPointTable(points);
//   parser.appendData(serialData);          // 串口接收回调直接喂入
//   connect(&parser, &Iec103Parser::pointValueUpdated, ...);
//
// 本类不持有串口/线程，纯事件驱动；注意 appendData/reset 不是线程安全的，
// 调用方需保证在固定线程（如串口所在线程）串行调用。跨线程投递数据时，
// 应通过 queued connection 将字节流投递到同一线程后再调用，而非多线程直调。
// ====================================================================

/// IEC103 数据解析器
class Iec103Parser : public QObject
{
    Q_OBJECT
public:
    explicit Iec103Parser(QObject *parent = nullptr);

    /// 清空链路缓冲与内部状态（链路复位时调用）
    void reset();

    /// 串口原始数据入口（接收回调直接调用）
    void appendData(const QByteArray &data);

    /// 手动喂入一帧（工具/测试用）
    void feedFrame(const Iec103Frame &frame);

    // ---- 点表 ----
    void setPointTable(const Iec103PointTable &table) { m_points = table; }
    void setPointTable(const QVector<Iec103Point> &points);
    const Iec103PointTable &pointTable() const { return m_points; }

    /// 设置期望的从站地址（地址域/公共地址），0=不做校验（默认）
    void setExpectedAddress(int address) { m_expectedAddress = address; }
    int expectedAddress() const { return m_expectedAddress; }

    /// 是否报告未匹配到点表的对象（默认 true）
    void setReportUnmatched(bool on) { m_reportUnmatched = on; }

signals:
    /// 链路层完整帧（含固定帧，调试/报文监视用）
    void frameReceived(const Iec103Frame &frame);
    /// 链路层解析错误（校验失败/噪声重同步）
    void parseError(const QString &message);
    /// 一条 ASDU 解析完成
    void asduParsed(const Iec103Asdu &asdu);
    /// 一个信息对象解析完成（FUN/INF + 值）
    void objectParsed(const Iec103InfoObject &object);
    /// 匹配点表后产生的统一点模型（对点/展示消费）
    void pointValueUpdated(const DevicePoint &point);
    /// 未匹配到点表的信息对象（可能为系统/通用功能报文）
    void unmatchedObject(const Iec103InfoObject &object);

private:
    void handleFrame(const Iec103Frame &frame);
    void handleAsdu(const Iec103Asdu &asdu);
    /// 信息对象 → 统一点模型（应用点表倍率/名称）
    DevicePoint toDevicePoint(const Iec103InfoObject &object);
    /// 信息对象值 → 显示文本
    static QString formatValue(const Iec103InfoObject &object, double scale);

    Iec103Ft12Parser m_ft12;   ///< FT1.2 链路层解析器（本对象子对象）
    Iec103PointTable m_points; ///< FUN/INF 点表
    int m_expectedAddress = 0; ///< 期望从站地址（0=不校验）
    bool m_reportUnmatched = true;
};
