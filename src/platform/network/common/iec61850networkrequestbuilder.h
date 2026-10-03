#pragma once

#include "platform/network/common/iec61850networktypes.h"

#include <QString>
#include <QStringList>
#include <QVector>

/// 单张网卡需要应用的 IEC 61850 主地址与 IED 辅助地址。
struct Iec61850NetworkApplyLeg
{
    QString name;
    Iec61850NetworkSettings network;
    QStringList iedIps;
};

/// IEC 61850 网络设置请求；双网时 legs 按 A、B 顺序排列。
struct Iec61850NetworkApplyRequest
{
    QVector<Iec61850NetworkApplyLeg> legs;
    quint16 listenPort = 102;
};
