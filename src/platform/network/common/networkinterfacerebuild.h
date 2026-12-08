#pragma once

#include <QJsonObject>
#include <QStringList>
#include <QVector>
#include <functional>
#include "networkstaticconfiguration.h"
struct ReceiverNetworkPlan;

// 整卡重建事务。快照、配置和接口身份由受信任的平台后端解释；调用方须持有跨进程锁。
class NetworkInterfaceRebuild {
public:
    struct Target {
        QString interfaceName;
        QJsonObject configuration;
    };
    using Persist = std::function<QString(const QJsonObject &)>;
    struct Backend {
        // snapshot 必须包含可恢复的完整配置和稳定接口身份；出错时不得修改系统。
        std::function<QString(const Target &, QJsonObject *)> snapshot;
        // apply 必须重新检查接口身份与快照，发现外部变更时不得覆盖。
        std::function<QString(const Target &, const QJsonObject &)> apply;
        // restore 必须检查接口身份和状态，拒绝覆盖无法归因的外部变更；恢复后回读确认，
        // 并支持重复执行和 apply 只完成一部分的情况。
        std::function<QString(const Target &, const QJsonObject &)> restore;
        std::function<QString(const Target &, const QJsonObject &)> verify;
        // 原子、持久化并仅允许管理员写入；空对象表示清除日志。
        Persist persist;
        // 所有网卡回读后、提交前执行后续准备；失败仍恢复全部网卡。
        std::function<QString()> finalize;
        // 可选的两阶段后端：先清空所有网卡，再逐一应用。恢复前先清除已写入的目标。
        std::function<QString(const Target &, const QJsonObject &)> prepare;
        std::function<QString(const Target &, const QJsonObject &)> clearForRestore;
        std::function<void()> beginRollback;
        // 在全部 prepare 完成后、首个 apply 之前回读清理结果，不修改系统。
        std::function<QString(const Target &, const QJsonObject &)> verifyCleared;
    };
    // existingJournal 必须从受保护存储读取；有未完成记录时先恢复，禁止覆盖。
    static QString apply(const QVector<Target> &targets, const QJsonObject &existingJournal,
                         const Backend &backend);
    static QString recover(const QJsonObject &journal, const Backend &backend);
    // 旧版 104 和 IED 直连日志只删除记录，不恢复或改动任何网卡。
    static QString forgetReplacementJournal(const QJsonObject &journal, const Persist &persist, bool *forgotten);
    static QString targetsForPlan(const ReceiverNetworkPlan &plan, QVector<Target> *targets);
    static QString targetsForStatic104(const QVector<NetworkStaticConfiguration::Settings> &settings,
                                       QVector<Target> *targets);
};
