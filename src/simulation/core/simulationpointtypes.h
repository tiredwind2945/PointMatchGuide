#pragma once

#include <QDateTime>
#include <QString>
#include <QVariant>

/// IEC 104 主站模拟点表中的稳定行快照。
struct Simu104Point
{
    int mappingId = 0;
    int rcdPointId = 0;
    int rcdPointNo = 0;
    QString rcdName;
    QString rcdReference;
    int ioa = 0;
    QString iedName;
    int pointType = 0;
    QString currentValue;
    QString quality;
    QDateTime updateTime;
    QDateTime actionTime;
    QDateTime resetTime;
    QString manualResult;
};

/// IEC 61850 装置模拟点表中的稳定行快照。
struct Simu61850Point
{
    QString iedName;
    QString lnClass;
    QString lnInst;
    QString fc;
    QString doName;
    QString daName;
    QString reference;
    QString desc;
    QString cdc;
    int pointType = 0;
    QVariant currentValue;
    QVariant simValue;
    quint8 quality = 0;
    QDateTime updateTime;
    bool running = true;
};

/// 点操作能力：界面交互按业务语义分派，不直接依赖点类型列的展示文本。
enum class PointAction
{
    Toggle,
    Trigger,
    SetValue
};
