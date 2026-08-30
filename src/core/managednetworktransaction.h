#pragma once

#include <QJsonObject>
#include <QJsonArray>
#include <functional>

// 与平台命令分离的资源事务。资源键由受信任后端解释，不接受任意命令。
struct ManagedNetworkResource {
    QString kind;
    QString key;
    QJsonValue value;
};
class ManagedNetworkTransaction {
public:
    struct Backend {
        std::function<QString(const QString &, const QString &, QJsonValue *)> read;
        std::function<QString(const QString &, const QString &, const QJsonValue &)> write;
        std::function<QString(const QJsonObject &)> persist;
        std::function<QString()> verify;
    };
    // state 为 root 管理的当前机器状态。空 desired 表示恢复本工具的全部改动。
    static QString apply(const QVector<ManagedNetworkResource> &desired,
                         const QJsonObject &state, const Backend &backend);
};
