#pragma once

#include "iec61850receiverconfig.h"
#include "iec61850networktypes.h"
#include "iec61850networkvalidation.h"
#include <QJsonObject>
#include <QJsonArray>
#include <QStringList>

struct ReceiverNetworkPeer { QString ip; QString interfaceName; QString localIp; QString localMask; QString localGateway; };
/// 一条独立的 IEC 61850 网络腿；双网方案固定包含 A、B 两条腿。
struct ReceiverNetworkLeg {
    QString name;
    QString carrier;
    QString mask;
    QStringList addresses; // 交换机首项为本机地址；IED 直连仅包含选中的 IED 地址。
    QVector<ReceiverNetworkPeer> peers;
    QString gateway; // 仅整卡重建的交换机网络支持默认网关。
    bool routeViaGateway = false;
    QJsonObject iedNamesByAddress; // IED 直连激活失败时用于标识冲突点，不参与选路。
};
struct ReceiverNetworkPlan {
    bool directLink = false; // 仅单网允许直连；双网固定为交换机接入。
    // 独立装置模拟器只管理本机/IED 服务地址，不生成接收方回程路由。
    bool serviceOnly = false;
    bool rebuildInterfaces = false; // 显式请求整卡重建。
    QString reserved104Interface;
    QVector<ReceiverNetworkLeg> legs;
    QJsonArray approvedMoves; // 单次请求的用户确认，不保存到工程配置；助手仍逐项匹配实际快照。
    QStringList reserved104Interfaces; // 多个 104 通道的保留网卡。
    bool directIedOnly = false; // 承载卡配置 IED /32，其余直连卡只有接收方回程路由。
};
struct Iec61850NetworkApplyRequest;

namespace ReceiverNetworkPlanPolicy {
QString buildDirectIedOnly(const Iec61850ReceiverConfig &receivers, bool useB,
                           const QVector<Iec61850IedAddressRow> &ieds, ReceiverNetworkPlan *plan);
QString build(const Iec61850ReceiverConfig &receivers,
              const Iec61850NetworkSettings &networkA,
              const Iec61850NetworkSettings &networkB, bool useB, bool dualNetwork,
              const QVector<Iec61850IedAddressRow> &ieds, ReceiverNetworkPlan *plan,
              bool rebuildInterfaces = false);
/// 把独立模拟器的 A/B 服务地址请求转换为受控事务方案。
QString buildServiceOnly(const Iec61850NetworkApplyRequest &request,
                         ReceiverNetworkPlan *plan);
/// 单网兼容入口；双网调用必须显式提供 A/B 两套网络字段。
QString build(const Iec61850ReceiverConfig &receivers,
              const Iec61850NetworkSettings &network, bool useB, bool dualNetwork,
              const QVector<Iec61850IedAddressRow> &ieds, ReceiverNetworkPlan *plan);
QString validate(const ReceiverNetworkPlan &plan);
const ReceiverNetworkLeg *leg(const ReceiverNetworkPlan &plan, const QString &name);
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
