#pragma once

#include <QString>

/// 主厂站自动对点结果表的行筛选口径（纯逻辑，供控制器与单元测试共用）。
/// 筛选索引与界面下拉条目顺序一一对应，文本匹配以界面显示文案为准，
/// 因此同时兼容预填充点表行（待接收/不可转发）与实时结果行。
namespace MasterStationRowFilter {

/// 类型筛选下拉索引（cmb_master_station_type）
enum TypeIndex { TypeAll = 0, TypeYX = 1, TypeYC = 2, TypeYK = 3, TypeYT = 4 };
/// 状态筛选下拉索引（cmb_master_station_status）
enum StatusIndex { StatusAll = 0, StatusUpdated = 1, StatusAbnormal = 2, StatusPaused = 3 };

/// 类型筛选：全部 / 遥信 / 遥测 / 遥控 / 遥调
inline bool typeMatches(int typeIndex, const QString &typeText)
{
    switch (typeIndex) {
    case TypeYX: return typeText == QStringLiteral("遥信");
    case TypeYC: return typeText == QStringLiteral("遥测");
    case TypeYK: return typeText == QStringLiteral("遥控");
    case TypeYT: return typeText == QStringLiteral("遥调");
    default: return true;
    }
}

/// 状态筛选：“异常”= 处理失败类状态（未映射/映射歧义/数据无效/发送失败/不可转发），
/// 不含“待接收”（尚未收到数据）与“暂停期间收到”（单独口径，与汇总统计一致）。
inline bool statusMatches(int statusIndex, const QString &statusText)
{
    switch (statusIndex) {
    case StatusUpdated: return statusText == QStringLiteral("模型已更新");
    case StatusPaused: return statusText == QStringLiteral("暂停期间收到");
    case StatusAbnormal:
        return !statusText.isEmpty()
            && statusText != QStringLiteral("模型已更新")
            && statusText != QStringLiteral("暂停期间收到")
            && statusText != QStringLiteral("待接收");
    default: return true;
    }
}

/// 行是否可见：类型与状态筛选同时满足
inline bool rowMatches(int typeIndex, int statusIndex, const QString &typeText,
                       const QString &statusText)
{
    return typeMatches(typeIndex, typeText) && statusMatches(statusIndex, statusText);
}

} // namespace MasterStationRowFilter
