#pragma once

#include "iec61850receiverconfig.h"
#include "iec61850networktypes.h"
#include "iec61850networkvalidation.h"
#include <QJsonObject>
#include <QJsonArray>
#include <QStringList>

// 网络接线与 A/B 网无关；一份 IED 地址绑定在承载网卡，通过逐接收方回程路由共享。
struct ReceiverNetworkPeer { QString ip; QString interfaceName; };
struct ReceiverNetworkPlan {
    bool directLink = false;
    QString carrier;
    QString mask;
    QStringList addresses; // 首项为本机地址，其余为选中的 IED 地址。
    QVector<ReceiverNetworkPeer> peers;
    QJsonArray approvedMoves; // 单次请求的用户确认，不保存到工程配置；助手仍逐项匹配实际快照。
};

namespace ReceiverNetworkPlanPolicy {
QString build(const Iec61850ReceiverConfig &receivers,
              const Iec61850NetworkSettings &network, bool useB, bool dualNetwork,
              const QVector<Iec61850IedAddressRow> &ieds, ReceiverNetworkPlan *plan);
QString validate(const ReceiverNetworkPlan &plan);
QJsonObject encode(const ReceiverNetworkPlan &plan);
bool decode(const QJsonObject &json, ReceiverNetworkPlan *plan);
QString preview(const ReceiverNetworkPlan &plan);
}

/// 仅复用本次会话中已成功应用方案的用户确认，绝不作为系统网络已就绪的凭据。
class ReceiverNetworkConfirmation {
public:
    bool required(const ReceiverNetworkPlan &plan, quint16 port,
                  const QString &context, bool restoreOnly) const;
    void applied(const ReceiverNetworkPlan &plan, quint16 port, const QString &context);
    void clear();
private:
    QJsonObject m_lastApplied;
};
