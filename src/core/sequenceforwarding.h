#pragma once

#include <QDateTime>
#include <QHash>
#include <QVector>
#include <QString>
#include <QVariant>

#include "dbtypes.h"

/// 顺序转发的值生成方式。每个点类型各自保存当前选择，运行时固定为快照。
enum class SequenceForwardingTransferMode
{
    Manual,
    Automatic
};

/// 数据库存储和报告展示共用的稳定模式代码。
inline QString sequenceForwardingTransferModeCode(SequenceForwardingTransferMode mode)
{
    return mode == SequenceForwardingTransferMode::Automatic
        ? QStringLiteral("AUTOMATIC") : QStringLiteral("MANUAL");
}

/// 从持久化代码恢复模式；未知值按安全的手动模式处理。
inline SequenceForwardingTransferMode sequenceForwardingTransferModeFromCode(const QString &code)
{
    return code == QLatin1String("AUTOMATIC")
        ? SequenceForwardingTransferMode::Automatic
        : SequenceForwardingTransferMode::Manual;
}

inline QString sequenceForwardingTransferModeName(SequenceForwardingTransferMode mode)
{
    return mode == SequenceForwardingTransferMode::Automatic
        ? QStringLiteral("自动转发") : QStringLiteral("手动转发");
}

/// 顺序转发任务项。任务开始后由调用方固定本轮选中的点集合。
struct SequenceForwardingItem
{
    int mappingId = 0;
    int rcdPointId = 0;
    int scdPointId = 0;
    int orderIndex = 0;
    int pointNo = 0;
    int pointType = PointType::Unknown;
    QString pointName;
    QString rcdReference;
    QString scdReference;
    QString iedName;
    QVariant initialValue;
    QVariant testValue;
    QVariant restoreValue;
};

/// 参数在点击开始时复制到运行记录；运行中的界面修改不会影响已创建的快照。
struct SequenceForwardingConfig
{
    int sendIntervalMs = 200;
    /// 遥测发送值 = RCD 点号 + 此偏移量。
    double ycValueOffset = 0.0;
    int retryCount = 0;          ///< 每个写入阶段失败后的额外重试次数
    /// 两个 Tab 的模式独立保存，切换 Tab 不覆盖对方选择。
    SequenceForwardingTransferMode yxTransferMode = SequenceForwardingTransferMode::Manual;
    SequenceForwardingTransferMode ycTransferMode = SequenceForwardingTransferMode::Manual;
};

/// 返回某个点类型本轮执行应使用的转发模式。
inline SequenceForwardingTransferMode sequenceForwardingTransferModeForType(
    const SequenceForwardingConfig &config, int pointType)
{
    return pointType == PointType::YC ? config.ycTransferMode : config.yxTransferMode;
}

/// 顺序转发运行摘要，既用于页面展示，也用于报告导出。
struct SequenceForwardingRunRecord
{
    int id = 0;
    int projectId = 0;
    int pointType = PointType::Unknown;
    QString state;
    int totalCount = 0;
    int processedCount = 0;
    int succeededCount = 0;
    int failedCount = 0;
    SequenceForwardingConfig config;
    SequenceForwardingTransferMode transferMode = SequenceForwardingTransferMode::Manual;
    QString operatorName;
    QDateTime startedAt;
    QDateTime finishedAt;

    bool isValid() const { return id > 0; }
};

/// 一轮顺序转发中某个点的最终处理记录。
struct SequenceForwardingResultRecord
{
    int runId = 0;
    int projectId = 0;
    int queueIndex = 0;
    int mappingId = 0;
    int rcdPointId = 0;
    int scdPointId = 0;
    int orderIndex = 0;
    int pointNo = 0;
    int pointType = PointType::Unknown;
    QString pointName;
    QString rcdReference;
    QString scdReference;
    QString iedName;
    QString status;
    QString sentValue;
    QString reason;
    QDateTime finishedAt;
};

/// 一次单点更新尝试（需求 19 节 attempt 层级）。
/// 同一点失败重试会产生多条尝试记录，互不覆盖历史。
struct SequenceForwardingAttemptRecord
{
    int id = 0;
    int runId = 0;
    int queueIndex = 0;
    int rcdPointId = 0;
    int attemptNo = 0;
    QString action;   ///< YX_OFF / YX_ON / YX_WRITE / YC_WRITE（历史数据可保留其他动作）
    QString value;
    bool success = false;
    QString reason;
    QDateTime startedAt;
    QDateTime finishedAt;
};

/// 顺序转发模式的纯函数规则集合。
///
/// 规则与上面的领域数据共用一个入口，保持无 UI、无网络依赖，
/// 供 Engine（Core）和 Controller 复用，避免规则散落到界面层。
namespace SequenceForwardingPolicy {

/// 所有页面和导出使用同一状态语义；异常包括失败、部分完成和结果未知。
QString resultStatusText(const QString &status);
SequenceForwardingRunRecord summarizeResults(SequenceForwardingRunRecord run,
    const QVector<SequenceForwardingResultRecord> &results);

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
