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
    QString status;          // PASS / FAIL / TIMEOUT
    QString name;
    int ioa = 0;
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
    QString name;
    int ioa = 0;
    QString backendObject;
    QString backendAction;
    QDateTime backendTime;
    QString status;
    QString note;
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
    QString reportId;
    QString signedBy;
    QString signedAt;

    QStringList contextNotes;
    QStringList auditHeaders;
    QVector<QStringList> auditRows;
    QVector<ReportTypeStat> typeStats;
    QVector<ReportRow> rows;
    QVector<ReportBackendResult> backendResults; ///< 事件级结果，保留同一点多次变位
};
