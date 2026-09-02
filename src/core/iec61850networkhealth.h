#pragma once

#include <QString>
#include <QStringList>
#include <QVector>

/// 服务运行期需要持续观察的一条 IEC 61850 网络腿。
struct Iec61850NetworkMonitorTarget
{
    QString leg;
    QString netcard;
    QString localIp;
};

/// 一次平台网卡枚举的稳定值快照，便于纯策略测试且不把系统调用放入 Core。
struct Iec61850NetworkInterfaceSnapshot
{
    QStringList names;
    bool administrativelyUp = false;
    bool carrierRunning = false;
    QStringList ipv4Addresses;
};

enum class Iec61850NetworkHealthState
{
    Unknown,
    Healthy,
    Degraded,
    Disconnected
};

struct Iec61850NetworkHealth
{
    Iec61850NetworkHealthState state = Iec61850NetworkHealthState::Unknown;
    QStringList unavailableLegs;
    QString summary;

    bool operator==(const Iec61850NetworkHealth &other) const;
    bool operator!=(const Iec61850NetworkHealth &other) const
    {
        return !(*this == other);
    }
};

/// 无 UI、无定时器的 A/B 网运行期健康判定。
class Iec61850NetworkHealthPolicy
{
public:
    static Iec61850NetworkHealth evaluate(
        const QVector<Iec61850NetworkMonitorTarget> &targets,
        const QVector<Iec61850NetworkInterfaceSnapshot> &interfaces);
};
