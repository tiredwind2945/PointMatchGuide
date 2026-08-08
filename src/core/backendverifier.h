#pragma once

#include <QVector>
#include <QDateTime>
#include "parser/historyeventparser.h"
#include "dbtypes.h"

/// 后台侧比对结果（装置发送 vs 监控后台告警记录）
struct BackendVerifyResult
{
    int mappingId = 0;
    QString name;            // 点名称（主站/RCD）
    int ioa = 0;
    QString sent;            // 对点发送值
    QDateTime sentTime;      // 对点发送时间（mapping.last_test_time）
    QDateTime backendTime;   // 匹配到的后台告警时间
    QString backendObject;   // 后台告警对象
    QString backendAction;   // 后台告警动作
    QString status;          // PASS（后台有记录）/ NOT_FOUND
    QString note;            // 备注（动作不一致/未找到等）
};

/// 后台侧比对器：将对点结果与监控后台告警记录做名称+时间窗匹配（纯逻辑，可测试）
class BackendVerifier
{
public:
    /// 对每个已测映射，在告警记录中找"名称相似度≥阈值 且 时间差≤窗"的最佳匹配
    static QVector<BackendVerifyResult> verify(
        const QVector<HistoryEvent> &events,
        const QVector<PointMappingRecord> &mappings,
        double nameThreshold = 0.5,
        int timeWindowSec = 60);
};
