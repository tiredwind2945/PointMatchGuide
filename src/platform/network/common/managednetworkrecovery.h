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
ManagedNetworkRecoverySnapshot read();
QString publish(const QJsonObject &state);
}
