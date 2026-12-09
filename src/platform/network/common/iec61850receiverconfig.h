#pragma once

#include <QString>
#include <QVector>

// 接收方接线方案保存 MMS Client 的 A/B 源地址；保存方案不表示系统网络已应用。
struct Iec61850ReceiverEntry {
    QString name;
    QString role = QStringLiteral("remote");
    QString ip; ///< A 网 Client 源 IP；保留字段名以兼容单网配置调用方。
    QString ipB;
    QString directInterface;
    bool enabled = true;
    QString localIp;
    QString localMask;
    QString localGateway;
};

struct Iec61850ReceiverConfig {
    bool directLink = false;
    bool directLinkVisited = false; ///< 已处理首次切换直连时的默认设备卡片。
    QString switchInterface; ///< A 网承载网卡派生快照，不是独立的网卡选择。
    QString switchInterfaceB; ///< B 网承载网卡派生快照。
    QVector<Iec61850ReceiverEntry> receivers;
    bool routeViaGatewayA = false;
    bool routeViaGatewayB = false;
};

namespace Iec61850ReceiverConfigPolicy {
/// 仅决定初始接收方，不过滤已保存配置或限制后续编辑。
Iec61850ReceiverConfig defaults(bool includeMonitoringBackend = true);
/// 双网仅允许交换机接入；单网仍保留原有直连能力。
struct InvalidField { int receiver = -1; QString field; };
QString validate(const Iec61850ReceiverConfig &config, bool useB = false,
                 bool dualNetwork = false, InvalidField *invalidField = nullptr);
/// 同一工程中 104 网卡不能与实际启用的 61850 网卡重复。
QString validate104InterfaceSeparation(const QString &clientCard,
    const Iec61850ReceiverConfig &config, bool useB = false, bool dualNetwork = false);
QString encode(const Iec61850ReceiverConfig &config);
bool decode(const QString &json, Iec61850ReceiverConfig *config);
}
