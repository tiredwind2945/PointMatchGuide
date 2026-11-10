#pragma once

#include <QString>
#include <QVector>
#include <QDateTime>
#include <QStringList>

/// 验收报告中的类型统计
struct ReportTypeStat
{
    QString type;            // 遥信/遥测/遥控/遥调
    int total = 0;           // 点表中可测试点数
    int executed = 0;
    int pass = 0;
    int fail = 0;
    int unexecuted = 0;
    double rate = 0.0;
};

/// 验收报告明细行（对点结果 + 后台验证结果）
struct ReportRow
{
    int mappingId = 0;       ///< 冻结来源内的点关联身份，不以名称猜测专项归属。
    QString status;          // PASS / FAIL / TIMEOUT
    QString name;
    int ioa = 0;
    QString pointNumber;     ///< 原始点表点号，与协议 IOA 分别保存。
    QString ref;
    QString type;
    QString sent;
    QString recv;
    double error = 0.0;
    QString reason;          // 失败/超时原因
    QString testTime;
    QString actionTime;
    QString resetTime;
    QString acceptanceTime;
    QString acceptorName;
    QString channelResults;
    QString channelValues;   ///< 验收时逐通道实收值；缺报保持明确标记。
    // 后台验证列
    QString backendStatus;   // PASS / SUSPECT / NOT_FOUND
    QString backendPointName;// 后台验证使用的主站点表名称
    QString backendObject;
    QString backendAction;
    QString backendTime;
    // 主厂站自动对点专用字段；其他模式保持为空。
    QString converted;
    QString quality;
    QString ied;
};

/// 后台验证事件级结果（报告展示用，与本产品点匹配模块解耦的普通值对象）
///
/// report 层只消费该值对象，不依赖点匹配模块内部的 BackendVerifyResult 定义。
struct ReportBackendResult
{
    int mappingId = 0;
    int masterEventIndex = -1;
    int backendEventIndex = -1;
    int channel = 0;
    QString name;
    int ioa = 0;
    QString sent;
    QDateTime sourceTime;
    QDateTime receivedTime;
    QString backendStation;
    QString backendBay;
    QString backendDevice;
    QString backendObject;
    QString backendAction;
    QDateTime backendTime;
    QString status;
    QString note;
    qint64 deltaMs = 0;
    bool hasDelta = false;
    QString timeQuality;
    QString stage;
};

/// SOE 专项证据独立于本地点验收；原始事件与规则完整保留供导出。
struct ReportSoeEvidence
{
    int runId = 0;
    QString sourceKind, sourceRunId, operatorName, sourceFile, runState;
    QString sourceSha256, checkedBy, checkedAt;
    int historyRevisionId=0, checkRevisionId=0, sourceEventCount=0;
    QString status = QStringLiteral("NOT_VERIFIED");
    QString checkKind, basis, reason;
    int toleranceMs = 0;
    double nameThreshold = 0.5;
    int windowSeconds = 60;
    int pass = 0, suspect = 0, missing = 0;
    QStringList resultHeaders, masterHeaders, historyHeaders;
    QVector<QStringList> resultRows, masterRows, historyRows;
    QVector<QStringList> allMasterRows;
    QStringList historyRevisionHeaders, checkRevisionHeaders, lifecycleHeaders;
    QStringList historicalLogHeaders, historicalResultHeaders;
    QVector<QStringList> historyRevisionRows, checkRevisionRows, lifecycleRows;
    QVector<QStringList> historicalLogRows, historicalResultRows;
};

/// 验收报告数据
struct ReportData
{
    QString mode;            ///< 生成报告时固化的对点模式
    QString title;
    QString projectName;
    QString station;
    QString voltage;
    QString manufacturer;
    QString createTime;
    QString generatedTime;
    QString elapsed;         // 对点耗时

    int total = 0;           // 点表中可测试点数
    int executed = 0;
    int pass = 0;
    int fail = 0;
    int unexecuted = 0;
    double rate = 0.0;
    int backendPass = 0;
    int backendSuspect = 0;
    int backendNotFound = 0;
    int paused = 0;
    QString runState;
    QString runStartTime;
    QString runFinishTime;
    int runId = 0;
    QString taskId;
    QString operatorName;    ///< 任务创建时冻结的操作员，与报告签署人分别保留。
    QString taskBasis;       ///< 冻结工程依据的完整 JSON，仅用于报告证据输出。
    QString reportId;
    QString signedBy;
    QString signedAt;

    QStringList contextNotes;
    QStringList auditHeaders;
    QVector<QStringList> auditRows;
    QStringList lifecycleHeaders;
    QVector<QStringList> lifecycleRows;
    QVector<ReportTypeStat> typeStats;
    QVector<ReportRow> rows;
    QVector<ReportBackendResult> backendResults; ///< 事件级结果，保留同一点多次变位
    ReportSoeEvidence soe;
    ReportSoeEvidence backendLog; ///< 普通日志核对的独立证据，不绑定验收批次。
};
