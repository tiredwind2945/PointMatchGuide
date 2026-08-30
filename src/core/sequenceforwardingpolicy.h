#pragma once

#include <QString>
#include <QHash>
#include <QVector>

#include "dbtypes.h"
#include "sequenceforwardingtypes.h"

/// 顺序转发模式的纯函数规则集合。
///
/// 该头文件只包含可独立测试、无 UI 无网络依赖的判定与计算逻辑，
/// 供 Engine（Core）和 Controller 复用，避免规则散落到界面层。
namespace SequenceForwardingPolicy {

/// 一批任务项是否属于同一点类型（遥信或遥测）。
bool isHomogeneous(const QVector<SequenceForwardingItem> &items);

/// 顺序合法性：同类型集合内 orderIndex 必须全部大于 0 且唯一。
/// 需求 5.3 要求顺序值不连续但必须唯一且可排序。
bool isOrderValid(const QVector<SequenceForwardingItem> &items);

/// 计算遥测测试值。
/// 发送值固定为 RCD 点号加上运行参数中的偏移量。
/// 返回 false 表示无法生成合法值（NaN/Inf/超范围），value 不保证有效。
bool ycTestValue(const SequenceForwardingConfig &config, int pointNo, double &value);

/// 校验手动遥信设置值；只有明确的 bool 值可以进入发送队列。
bool manualYxValue(const QVariant &configuredValue, bool &value);

/// 校验手动遥测设置值；拒绝无效、NaN 和 Inf。
bool manualYcValue(const QVariant &configuredValue, double &value);

/// 记录值可无损转换回发送目标，避免固定小数位截断。
QString formatYcValue(double value);

/// 同工程刷新保留按 RCD 主键记录的选择；已失效点不可勾选，新点仅首次加载默认勾选。
bool restoredSelection(int rcdPointId, bool executable,
                       const QHash<int, bool> &previous, bool firstLoad);

/// 判定 RCD 点是否为可执行点，并返回稳定的不可执行原因代码。
/// 返回空串表示可执行；否则返回原因代码（需求 7 节：
/// UNMAPPED / MAPPING_CONFLICT / SCD_POINT_MISSING / REFERENCE_EMPTY /
/// TYPE_MISMATCH / DIRECTION_UNSUPPORTED / ORDER_INVALID 等）。
QString executabilityCode(int pointType, const RcdPointRecord &rcd,
                          const PointMappingRecord &mapping);

/// 顺序转发任务表的一行描述。
/// 行以主站点表为基准：masterPointId > 0 为主站行；对应到 RCD 时 rcdPointId > 0。
struct SequenceForwardingRow {
    int masterPointId = 0;
    int rcdPointId = 0;
    int masterPointNo = 0;   // 主站行排序依据
};

/// 构建顺序转发任务表的行集合。
/// 当前类型的全部主站点都作为主站行，主站经映射对应到 RCD 点时携带该 RCD；
/// RCD 中无主站对应归属的点仍以“RCD 兜底行”保留，保证页面显示全部 RCD 点。
/// 返回值按“主站行在前（点号升序）、RCD 兜底行在后”排序。
QVector<SequenceForwardingRow> buildTaskRows(
    int pointType,
    const QVector<RcdPointRecord> &rcdPoints,
    const QVector<MasterPointRecord> &masterPoints,
    const QVector<PointMappingRecord> &mappings);

}  // namespace SequenceForwardingPolicy
