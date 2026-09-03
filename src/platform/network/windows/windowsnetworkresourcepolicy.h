#pragma once

#include "platform/network/common/managednetworktransaction.h"
#include "platform/network/common/receivernetworkplan.h"
#include <QMap>

// 仅生成 Windows 资源计划，不调用系统 API；适配器别名由特权后端解析为稳定 GUID。
namespace WindowsNetworkResourcePolicy {
QString build(const ReceiverNetworkPlan &plan, const QMap<QString, QString> &interfaceIds,
              QVector<ManagedNetworkResource> *resources);
bool validId(const QString &id);
QJsonObject address(const QString &ip, const QString &id);
QJsonObject route(const QString &ip, const QString &id);
}
