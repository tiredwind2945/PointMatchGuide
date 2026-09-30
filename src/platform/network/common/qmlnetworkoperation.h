#pragma once
#include "receivernetworkplan.h"
#include "iec61850timesyncconfig.h"
#include "managednetworktransaction.h"
#include <QObject>
#include <QProcess>
#include <QTemporaryFile>
#include <memory>
#include <functional>

// Event-driven helper transport; never applies system changes in the GUI process.
class QmlNetworkOperation final : public QObject
{
    Q_OBJECT
public:
    using Launcher = std::function<void(QProcess *, const QString &)>;
    explicit QmlNetworkOperation(QObject *parent = nullptr, Launcher launcher = {});
    ~QmlNetworkOperation() override;
    void start(const ReceiverNetworkPlan &plan, const Iec61850TimeSyncConfig &timeSync,
               quint16 port, bool restore = false);
    void stopTimeSync();
    bool busy() const { return m_busy; }
signals:
    void finished(bool ok, qintptr socket, const QString &message);
    void timeSyncStatus(const QString &message);
private:
    void complete(bool ok, const QString &message, const ManagedNetworkFeedback &feedback = {});
    void updateTimeSync(const ManagedNetworkFeedback &feedback);
    Launcher m_launcher;
    std::unique_ptr<QProcess> m_process;
    std::unique_ptr<QTemporaryFile> m_request;
    QByteArray m_output, m_error;
    qintptr m_receiver = -1;
    QString m_socketPath;
    bool m_busy = false, m_continuous = false, m_stopping = false;
};
