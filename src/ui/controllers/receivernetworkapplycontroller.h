#pragma once

#include "platform/network/common/receivernetworkplan.h"
#include "platform/network/common/iec61850timesyncconfig.h"
#include "platform/network/common/managednetworktransaction.h"
#include <QByteArray>
#include <QObject>
#include <functional>
#include <memory>

class QWidget;
class QProcess;
class QTemporaryFile;
class QProgressDialog;

// 每次应用走独立提权进程；Linux 启用 SNTP 时该进程持续到重新应用或程序退出。
// UI 只消费异步结果，不阻塞系统命令，也不允许重复应用。
class ReceiverNetworkApplyController : public QObject {
    Q_OBJECT
public:
    using Completion = std::function<void(bool, qintptr, const QString &)>;
    explicit ReceiverNetworkApplyController(QWidget *window);
    ~ReceiverNetworkApplyController() override;
    bool isBusy() const { return m_busy; }
    void apply(const ReceiverNetworkPlan &plan,
               const Iec61850TimeSyncConfig &timeSync, quint16 port, bool reservePort,
               bool restoreOnly, Completion completion, const QString &context = {},
               bool rollbackOnPostApplyFailure = false, const QString &dhcpInterface = {});
signals:
    void stateChanged(const QString &state);
    void timeSyncStatusChanged(const QString &status, bool error);
private:
    void applyRequest(const ReceiverNetworkPlan &plan,
                      const Iec61850TimeSyncConfig &timeSync,
                      quint16 port, bool reservePort,
                      bool restoreOnly, Completion completion, const QString &context,
                      bool allowPreview, bool rollbackOnPostApplyFailure, const QString &dhcpInterface = {});
    void updateTimeSyncFeedback(const ManagedNetworkFeedback &feedback,
                                bool continuous);
    void stopContinuousHelper();
    void finish(bool success, const QString &detail, const QStringList &warnings = {});
    QWidget *m_window;
    bool m_busy = false;
    ReceiverNetworkConfirmation m_confirmation;
    Completion m_completion;
    std::unique_ptr<QProcess> m_process;
    QByteArray m_processOutput;
    QByteArray m_processError;
    bool m_continuousHelperReady = false;
    bool m_stoppingContinuousHelper = false;
    std::unique_ptr<QTemporaryFile> m_requestFile;
    std::unique_ptr<QProgressDialog> m_progress;
    QString m_socketPath;
    qintptr m_receiver = -1;
};
