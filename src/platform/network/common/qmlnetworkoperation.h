#pragma once
#include "receivernetworkplan.h"
#include "networkstaticconfiguration.h"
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
    void startStatic104(const NetworkStaticConfiguration::Settings &settings);
    void startStatic104Batch(const QVector<NetworkStaticConfiguration::Settings> &settings);
    // Each combinedStageCompleted must be answered with continueCombined; EOF cancels the helper.
    void startCombined(const QVector<NetworkStaticConfiguration::Settings> &settings,
                       const ReceiverNetworkPlan &plan, const Iec61850TimeSyncConfig &timeSync,
                       const Iec61850TimeSyncConfig &independentTimeSync, quint16 port);
    void startCombined104(const QVector<NetworkStaticConfiguration::Settings> &settings,
                          const Iec61850TimeSyncConfig &timeSync);
    void continueCombined(bool proceed);
    // 独立对时须使用单独的操作对象，并在网卡静态配置完成后启动。
    void startTimeSync(const Iec61850TimeSyncConfig &timeSync);
    void stopTimeSync();
    bool busy() const { return m_busy; }
signals:
    void finished(bool ok, qintptr socket, const QString &message);
    void timeSyncStatus(const QString &message);
    void timeSyncStopped();
    void combinedStageCompleted(const QString &stage);
private:
    void launchRequest(const QJsonObject &request, bool restore, bool static104);
    void complete(bool ok, const QString &message, const ManagedNetworkFeedback &feedback = {});
    void updateTimeSync(const ManagedNetworkFeedback &feedback);
    Launcher m_launcher;
    std::unique_ptr<QProcess> m_process;
    std::unique_ptr<QTemporaryFile> m_request;
    QByteArray m_output, m_error;
    qintptr m_receiver = -1;
    QString m_socketPath;
    bool m_busy = false, m_continuous = false, m_stopping = false;
    bool m_combinedProtocol = false, m_pending104 = false, m_pendingSync = false, m_protocolError = false;
};
