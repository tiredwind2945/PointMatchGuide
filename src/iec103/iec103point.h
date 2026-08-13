#pragma once

#include <QDateTime>
#include <QHash>
#include <QString>
#include <QVector>

#include "dbtypes.h"

// ====================================================================
// IEC103 点模型与统一点模型映射
//
// IEC103 采用 FUN+INF 作为信息地址（区别于 104 的 IOA、61850 的 LD/LN/DO/DA），
// 点表（iec103_point 表）以 fun/inf 为主键描述装置遥信/遥测/遥控/遥调等点。
// DevicePoint 为面向应用层的统一模型，协议相关地址归一化为字符串。
// ====================================================================

/// IEC103 点表记录（对应 iec103_point 表）
struct Iec103Point
{
    int id = 0;              ///< 主键
    int deviceId = 0;        ///< 设备（保护装置）编号
    int fun = 0;             ///< 功能类型（0-255）
    int inf = 0;             ///< 信息序号（0-255）
    QString name;            ///< 点名称（如"过流一段保护动作"）
    int type = PointType::Unknown;  ///< 点类型（PointType：遥信/遥测/遥控/遥调）
    QString unit;            ///< 单位（如 A、V、Hz）
    double scale = 1.0;      ///< 倍率（测量值原始值 × scale = 工程值）
    QString remark;          ///< 备注

    /// FUN+INF 复合键（点表索引）
    quint16 funInfKey() const
    {
        return static_cast<quint16>((static_cast<quint16>(fun) << 8) | (inf & 0xFF));
    }

    /// 地址文本 "FUN:INF"
    QString addressText() const
    {
        return QStringLiteral("%1:%2").arg(fun).arg(inf);
    }
};

/// IEC103 点表容器（带 FUN/INF 快速索引）
class Iec103PointTable
{
public:
    void clear();
    void addPoint(const Iec103Point &point);
    bool removePoint(int fun, int inf);
    /// 按 FUN+INF 查询，找不到返回 nullptr
    const Iec103Point *find(int fun, int inf) const;
    /// 按 FUN+INF 查询，找不到返回默认点
    Iec103Point pointAt(int fun, int inf) const;
    int size() const { return m_points.size(); }
    const QVector<Iec103Point> &points() const { return m_points; }

private:
    QVector<Iec103Point> m_points;      ///< 顺序存储（保持导入顺序）
    QHash<quint16, int> m_index;        ///< funInfKey → m_points 下标
};

/// 统一设备点模型（协议无关，供 UI/对点引擎消费）
struct DevicePoint
{
    QString protocol;        ///< 协议标识（"IEC103"）
    QString address;         ///< 协议地址（103 为 "FUN:INF"）
    QString name;            ///< 点名称
    QString value;           ///< 值（文本表示，如 "合"/"12.5"）
    QString quality;         ///< 品质（"GOOD"/"BAD"）
    int pointType = PointType::Unknown;  ///< 点类型（PointType）
    QDateTime time;          ///< 更新时间（帧内时标或接收时刻）
};
