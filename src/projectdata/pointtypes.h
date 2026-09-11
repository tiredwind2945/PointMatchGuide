#pragma once

#include <QString>

// PointType is owned by PowerCommCore.  Keep this product header as the
// QString-based helper layer so including it together with core protocol
// headers cannot redeclare the same namespace constants.
#include <powercomm/common/pointtype.h>

/// 点类型编号转换为界面和报告使用的中文名。
inline QString pointTypeName(int type)
{
    switch (type) {
    case PointType::YX: return QStringLiteral("遥信");
    case PointType::YC: return QStringLiteral("遥测");
    case PointType::YK: return QStringLiteral("遥控");
    case PointType::YT: return QStringLiteral("遥调");
    default: return QStringLiteral("未知(%1)").arg(type);
    }
}

/// SCD FC 功能码转换为统一点类型。
inline int pointTypeFromFc(const QString &fc)
{
    if (fc == QStringLiteral("ST")) return PointType::YX;
    if (fc == QStringLiteral("MX")) return PointType::YC;
    if (fc == QStringLiteral("CO")) return PointType::YK;
    if (fc == QStringLiteral("SP")) return PointType::YT;
    return PointType::Unknown;
}

/// 点类型中文名转换为统一点类型，未知名称返回 Unknown。
inline int pointTypeFromName(const QString &name)
{
    if (name == QStringLiteral("遥信")) return PointType::YX;
    if (name == QStringLiteral("遥测")) return PointType::YC;
    if (name == QStringLiteral("遥控")) return PointType::YK;
    if (name == QStringLiteral("遥调")) return PointType::YT;
    return PointType::Unknown;
}

/// 把点表 IOA 归一化为 IEC 104 线上信息体地址。
///
/// 遥测段从 0x4001 开始；旧数据若仍保存 Excel 序号，则在读取边界补齐偏移。
/// 遥控和遥调的起始位置随工程变化，因此不在这里换算。
inline int normalize104Ioa(int pointType, int ioa)
{
    if (pointType == PointType::YC && ioa > 0 && ioa < 0x4000)
        return ioa + 0x4000;
    return ioa;
}
