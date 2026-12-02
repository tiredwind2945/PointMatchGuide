#pragma once

#include <QJsonObject>
#include <QJsonArray>
#include <functional>
#include <QStringList>

// 与平台命令分离的资源事务。资源键由受信任后端解释，不接受任意命令。
struct ManagedNetworkResource {
    QString kind;
    QString key;
    QJsonValue value;
};
// 跨助手进程的非致命警告与待确认操作；不把 UI 类型带入事务层。
struct ManagedNetworkFeedback {
    QStringList warnings;
    QJsonArray confirmations;
    /// 提权辅助进程返回的 SNTP 尝试结果；为空表示未请求对时。
    QJsonObject timeSync;
    QJsonObject toJson() const;
    static ManagedNetworkFeedback fromJson(const QJsonObject &object);
};
class ManagedNetworkTransaction {
public:
    struct Backend {
        std::function<QString(const QString &, const QString &, QJsonValue *)> read;
        std::function<QString(const QString &, const QString &, const QJsonValue &)> write;
        std::function<QString(const QJsonObject &)> persist;
        std::function<QString()> verify;
        QJsonArray approvedMoves; // 用户确认过的精确 before/after；执行前必须重新匹配。
        // 临时配置写前检查跨卡迁移的内核副作用，第二个参数为当前已提交的资源归属。
        std::function<QString(const QJsonArray &, const QJsonArray &)> validateAddressMoves;
    };
    // state 为 root 管理的当前机器状态。空 desired 表示恢复本工具的全部改动。
    // 当前目标独立应用；旧资源清理失败只警告。显式恢复与本次目标冲突仍严格处理。
    static QString apply(const QVector<ManagedNetworkResource> &desired,
                         const QJsonObject &state, const Backend &backend,
                         ManagedNetworkFeedback *feedback = nullptr);
};
