#pragma once

#include <QString>
#include <QVector>
#include <QDateTime>
#include "integration/powercomm/dataparsers.h"
#include "pointmatch/stationremotecheck/core/backendverifier.h"
#include "pointmatch/masterstationpointmatch/store/masterstationpointmatchstore.h"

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

    QVector<ReportTypeStat> typeStats;
    QVector<ReportRow> rows;
    QVector<BackendVerifyResult> backendResults; ///< 事件级结果，保留同一点多次变位
};

/// 验收报告构建器（纯逻辑，可测试）
///
/// 按报告固化的模式汇总工程信息、厂站侧执行结果及该模式允许的验证结果，
/// 供 page_acceptance_report 展示与 Excel/PDF 导出使用。
class ReportBuilder
{
public:
    /// 构建报告数据；events 为空时后台验证列为空
    static ReportData build(const QString &projectDir, int projectId,
                            const QVector<HistoryEvent> &events,
                            double nameThreshold = 0.5, int timeWindowSec = 60,
                            const QString &mode = QString(),
                            const QVector<BackendVerifyResult> &backendResults = {});

    /// 纯逻辑构建主厂站报告，便于独立覆盖状态映射和统计口径。
    static ReportData buildMasterStation(const ReportData &base,
                                  const MasterStationPointMatchRunRecord &run,
                                  const QVector<MasterStationPointMatchResult> &results);
};
