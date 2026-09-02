#pragma once

#include <QString>

/// 自动对点任务的结束原因，供业务层和界面统一解释任务状态。
enum class PtmFinishReason
{
    Completed,
    UserStopped,
    ChannelDisconnected
};

/// 对点测试任务（上行：61850 装置发送 → 远动转发 → 104 主站接收）
struct PtmTask
{
    int mappingId = 0;
    int pointType = 0;        // 1=遥信 2=遥测
    QString name;             // 显示名（RCD 点名称）
    QString iedName;
    QString scdRef;           // 61850 发送用 reference
    int rcdIoa = 0;           // 由 RCD 点号换算的 104 通信 IOA
    double ratio = 1.0;       // 主站遥测变比（二次↔一次换算）
};

/// 单点对点结果
struct PtmResult
{
    int mappingId = 0;
    QString name;             // 显示名（RCD 点名称）
    int ioa = 0;              // 由 RCD 点号换算的通信 IOA（定位用）
    QString ref;              // SCD Reference（定位用）
    QString status;           // PASS / FAIL / TIMEOUT / SKIP
    QString sent;             // 发送值
    QString recv;             // 接收值
    double error = 0.0;       // 遥测误差（%）
    QString reason;           // 失败/跳过原因
};
