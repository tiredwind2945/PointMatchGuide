#pragma once

#include <QString>
#include <QVector>

// 接收方接线方案独立于 IEC 61850 A/B 网，保存方案不表示系统网络已应用。
struct Iec61850ReceiverEntry {
    QString name;
    QString role = QStringLiteral("remote");
    QString ip;
    QString directInterface;
    bool enabled = true;
};

struct Iec61850ReceiverConfig {
    bool directLink = false;
    QString switchInterface; ///< 左侧 IED 承载网卡的派生快照，不是独立的网卡选择。
    QVector<Iec61850ReceiverEntry> receivers;
};

namespace Iec61850ReceiverConfigPolicy {
Iec61850ReceiverConfig defaults();
QString validate(const Iec61850ReceiverConfig &config);
QString encode(const Iec61850ReceiverConfig &config);
bool decode(const QString &json, Iec61850ReceiverConfig *config);
}
