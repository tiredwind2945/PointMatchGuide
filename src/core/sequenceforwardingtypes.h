#pragma once

#include <QDateTime>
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

/// 顺序转发一次运行使用的发送参数。
///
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
