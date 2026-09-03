#pragma once

#include "store/configuration/configurationtypes.h"

#include <QString>
#include <QVector>

/// 与协议门面解耦的 IED 服务地址，用于双网配置校验和单元测试。
struct Iec61850ServiceEndpoint
{
    QString iedName;
    QString serviceIp;
    QString networkLeg; // "A" / "B"
};

namespace Iec61850DualNetworkPolicy {

/// 校验工程级 A/B 网络配置；返回空字符串表示通过。
QString validateConfig(const Protocol61850Config &config);

/// 校验待交给 MMS Server 的本地服务地址映射；禁止 IP 归属冲突和双网重叠地址。
QString validateBindings(const QVector<Iec61850ServiceEndpoint> &endpoints,
                         bool dualNetworkEnabled);

/// “全不选”的持久化哨兵，避免空列表与“未配置，默认全选”混淆。
QString noIedSelectedSentinel();

/// 按保存配置解析本次真正启用的 IED；结果去重并保持 allIeds 的稳定顺序。
QStringList resolveSelectedIeds(const QStringList &allIeds,
                                const QStringList &configuredSelection);

/// 从枚举顺序中选择第一张未被另一网侧占用的物理网卡。
QString firstUnusedNetworkCard(const QStringList &cards, const QString &usedCard);

} // namespace Iec61850DualNetworkPolicy
