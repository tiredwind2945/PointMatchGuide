#pragma once
#include <QJsonArray>
#include <QJsonValue>
#include <QString>

namespace LinuxNetworkResourceCodec {
// 该标记不是归属证据；删除还必须匹配 root 恢复记录与当前资源。
constexpr int routeProtocol = 242;
QJsonValue routeSnapshot(const QJsonArray &rows, const QString &ip);
}
