#pragma once

#include "platform/network/common/iec61850timesyncconfig.h"
#include "platform/network/common/managednetworktransaction.h"
#include "platform/network/common/receivernetworkplan.h"

#include <QByteArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>

namespace ContinuousSntpRunner {

/// 提权助手的逐行事件协议。单次网络应用仍使用原有退出结果，只有持续对时使用事件。
inline QByteArray encodeEvent(const QString &event,
                              const ManagedNetworkFeedback &feedback)
{
    return QJsonDocument(QJsonObject{
        {QStringLiteral("event"), event},
        {QStringLiteral("feedback"), feedback.toJson()}})
        .toJson(QJsonDocument::Compact) + '\n';
}

inline bool decodeEvent(const QByteArray &line, QString *event,
                        ManagedNetworkFeedback *feedback)
{
    if (!event || !feedback || line.size() > 1024 * 1024)
        return false;
    const QJsonDocument document = QJsonDocument::fromJson(line.trimmed());
    if (!document.isObject())
        return false;
    const QJsonObject object = document.object();
    if (!object.value(QStringLiteral("event")).isString()
        || !object.value(QStringLiteral("feedback")).isObject()) {
        return false;
    }
    const QString decodedEvent = object.value(QStringLiteral("event")).toString();
    if (decodedEvent != QStringLiteral("ready")
        && decodedEvent != QStringLiteral("timesync")) {
        return false;
    }
    const QJsonObject decodedFeedback =
        object.value(QStringLiteral("feedback")).toObject();
    const QJsonObject timeSync =
        decodedFeedback.value(QStringLiteral("timeSync")).toObject();
    if (!timeSync.value(QStringLiteral("success")).isBool()
        || (decodedEvent == QStringLiteral("ready")
            && !timeSync.value(QStringLiteral("success")).toBool())) {
        return false;
    }
    *event = decodedEvent;
    *feedback = ManagedNetworkFeedback::fromJson(decodedFeedback);
    return true;
}

/// 首次网络和校时成功后进入事件循环。stdin 关闭或收到 stop 时立即退出。
int run(const Iec61850TimeSyncConfig &config,
        const ReceiverNetworkPlan &plan);

} // namespace ContinuousSntpRunner

// 迁移期兼容旧调用名；新代码统一使用 ContinuousSntpRunner。
namespace ContinuousSntpHelper = ContinuousSntpRunner;
