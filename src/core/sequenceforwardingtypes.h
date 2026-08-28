#pragma once

#include <QDateTime>
#include <QString>
#include <QVariant>

#include "dbtypes.h"

/// 遥测测试值生成策略（需求 14 节：固定值/加偏移/乘比例）。
enum class SequenceForwardingYcStrategy
{
    OffsetByIndex = 0,  ///< 初值 + 队列索引偏移（保持既有行为）
    FixedValue,         ///< 全部使用 ycFixedValue
    MultiplyByIndex,    ///< 初值 × (1 + 索引 × ycStepRatio)
};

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
    bool yxFirstValue = true;
    double ycInitialValue = 50.0;
    SequenceForwardingYcStrategy ycStrategy = SequenceForwardingYcStrategy::OffsetByIndex;
    double ycStepRatio = 0.0;   ///< MultiplyByIndex 策略的递增比例（例如 0.1 表示每次 +10%）
    int retryCount = 0;          ///< 单点在失败后的安全上行更新重试次数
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
    QString action;   ///< YX_WRITE / YC_WRITE / RETRY / UNKNOWN
    QString value;
    bool success = false;
    QString reason;
    QDateTime startedAt;
    QDateTime finishedAt;
};
