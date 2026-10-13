#pragma once

#include <QDateTime>
#include <QHash>
#include <QVector>
#include <QString>
#include <QVariant>

#include "projectdata/pointtypes.h"
#include "store/pointdata/pointdatarecords.h"

/// 顺序转发的值生成方式。遥信和遥测共用当前选择，运行时固定为快照。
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

    /// 网关监视点没有 SCD 数据节点，执行目标保存在 RCD Reference 中。
    bool isGatewayNetworkAction() const;
};

/// 参数在点击开始时复制到运行记录；运行中的界面修改不会影响已创建的快照。
struct SequenceForwardingConfig
{
    int sendIntervalMs = 200;
    /// 自动遥测值和手动遥测初始值/单点步进共用此偏移量。
    double ycValueOffset = 0.1;
    int retryCount = 0;          ///< 每个写入阶段失败后的额外重试次数
    /// 页面上的全局转发方式，同时应用到遥信和遥测任务。
    SequenceForwardingTransferMode transferMode = SequenceForwardingTransferMode::Manual;
};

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

/// 一个 RCD 点向同一实际目标跨多轮发送累计的验收进度。
struct SequenceForwardingAcceptanceProgress
{
    bool yxOffSucceeded = false;
    bool yxOnSucceeded = false;
    bool ycSucceeded = false;

    /// 只记录已确认成功的 attempt；未知动作和值不改变进度。
    void recordSuccessfulAttempt(const QString &action, const QString &value);
    /// 遥信要求分、合均成功过；遥测任意一次成功即可验收。
    bool isAccepted(int pointType) const;
};

/// 子信号切换后不能把不同实际目标的分、合覆盖合并为一次验收。
using SequenceForwardingAcceptanceByTarget =
    QHash<int, QHash<QString, SequenceForwardingAcceptanceProgress>>;

/// 手动批次中某一类型的覆盖进度；失败尝试计入“已尝试”，不冒充“未转发”。
struct SequenceForwardingManualTypeProgress
{
    int totalCount = 0;
    int attemptedCount = 0;
    int unattemptedCount = 0;
    /// 仅用于遥信：本批次只成功发送过分、合其中一种状态的点数。
    int singleStateCount = 0;
};

/// 手动批次结束前使用的覆盖摘要；由 Core 计算，UI 只负责组织确认文案。
struct SequenceForwardingManualSessionProgress
{
    SequenceForwardingManualTypeProgress yx;
    SequenceForwardingManualTypeProgress yc;
    int attemptCount = 0;

    bool hasAnyAttempt() const { return attemptCount > 0; }
    bool hasCoverageWarning() const
    {
        return yx.unattemptedCount > 0 || yc.unattemptedCount > 0
            || yx.singleStateCount > 0;
    }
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

/// 按当前手动批次的快照和 attempt 计算未转发及遥信单状态数量。
SequenceForwardingManualSessionProgress summarizeManualSession(
    const QVector<SequenceForwardingResultRecord> &results,
    const QVector<SequenceForwardingAttemptRecord> &attempts);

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

/// 手动遥测首次展示值为 RCD 点号加统一偏移量，供页面初始化和空值恢复共用。
bool initialManualYcValue(int pointNo, double ycValueOffset, double &value);

/// 单点手动遥测成功后生成下一次发送值；每次递增统一偏移量。
bool nextManualYcValue(double sentValue, double ycValueOffset, double &value);

/// 按页面允许的业务精度生成简洁遥测文本，隐藏 double 的末尾二进制误差。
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
/// 将稳定原因代码转换为面向操作者的中文说明；未知代码保留原文，便于诊断。
QString executabilityReason(const QString &code);

/// 顺序转发任务表的一行描述。
/// 行以主站点表为基准：masterPointId > 0 为主站行；对应到 RCD 时 rcdPointId > 0。
struct SequenceForwardingRow {
    int masterPointId = 0;
    int rcdPointId = 0;
    int masterPointNo = 0;   // 主站行排序依据
};

/// 构建顺序转发任务表的行集合。
/// 当前类型的全部主站点都作为主站行，主站经映射对应到 RCD 点时携带该 RCD；
/// RCD 中无主站对应归属的点不进入页面，但不会被删除或改变业务数据。
/// 返回值严格按主站点号升序排列，行数等于当前类型的主站点数量。
QVector<SequenceForwardingRow> buildTaskRows(
    int pointType,
    const QVector<RcdPointRecord> &rcdPoints,
    const QVector<MasterPointRecord> &masterPoints,
    const QVector<PointMappingRecord> &mappings);

}  // namespace SequenceForwardingPolicy
