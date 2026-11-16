#pragma once
#include <QJsonObject>
#include <QStringList>

struct ManagedNetworkRecoverySnapshot {
    bool known = true;
    QString error;
    QStringList resources;
    bool needsRecovery() const { return !known || !resources.isEmpty(); }
    QString preview() const;
};

// Read-only UI summary; the privileged transaction journal remains authoritative.
namespace ManagedNetworkRecovery {
ManagedNetworkRecoverySnapshot fromState(const QJsonObject &state);
ManagedNetworkRecoverySnapshot fromRebuildState(const QJsonObject &state);
ManagedNetworkRecoverySnapshot read();
// 仅持有网络事务锁的权限助手使用；直接读取私有日志，不依赖公开摘要。
ManagedNetworkRecoverySnapshot readAuthoritative();
ManagedNetworkRecoverySnapshot readManagedAuthoritative();
ManagedNetworkRecoverySnapshot readRebuildAuthoritative();
QString publish(const QJsonObject &state);
QString publishRebuild(const QJsonObject &state);
QString validate104CardState(const QJsonObject &state, const QString &card);
QString validate104Card(const QString &card);
}
