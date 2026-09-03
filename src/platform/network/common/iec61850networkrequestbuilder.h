#pragma once

#include "platform/network/common/iec61850networktypes.h"
#include "platform/network/common/iec61850networkvalidation.h"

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

/// 按主页面与独立工具共用的规则构建 61850 网络设置请求：
/// 每一腿的主 IP 取对应网络设置界面填写的本机字段，所选中 IED 的当前侧
/// 服务 IP 作为该网卡的副 IP；副 IP 去重且跳过空值。
///
/// - 双网冗余：生成 A 网、B 网两条腿，分别携带所选 IED 的 A、B 侧 IP。
/// - 单网：只生成激活侧（A 或 B）一条腿。
Iec61850NetworkApplyRequest buildIec61850NetworkApplyRequest(
    const Iec61850NetworkSettings &networkA,
    const Iec61850NetworkSettings &networkB,
    bool useBNetwork,
    bool dualNetworkEnabled,
    const QVector<Iec61850IedAddressRow> &iedRows,
    quint16 listenPort = 102);