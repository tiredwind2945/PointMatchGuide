#pragma once

#include "core/receivernetworkplan.h"
#include <QObject>
#include <functional>
#include <memory>

class QWidget;
class QProcess;
class QTemporaryFile;
class QProgressDialog;

// 每次应用都走独立提权进程；UI 不等待系统命令，不允许重复应用。
class ReceiverNetworkApplyController : public QObject {
    Q_OBJECT
public:
    using Completion = std::function<void(bool, qintptr, const QString &)>;
    explicit ReceiverNetworkApplyController(QWidget *window);
    ~ReceiverNetworkApplyController() override;
    bool isBusy() const { return m_busy; }
    void apply(const ReceiverNetworkPlan &plan, quint16 port, bool reservePort,
               bool restoreOnly, Completion completion, const QString &context = {});
signals:
    void stateChanged(const QString &state);
private:
    void applyRequest(const ReceiverNetworkPlan &plan, quint16 port, bool reservePort,
                      bool restoreOnly, Completion completion, const QString &context, bool allowPreview);
    void finish(bool success, const QString &detail, const QStringList &warnings = {});
    QWidget *m_window;
    bool m_busy = false;
    ReceiverNetworkConfirmation m_confirmation;
    Completion m_completion;
    std::unique_ptr<QProcess> m_process;
    std::unique_ptr<QTemporaryFile> m_requestFile;
    std::unique_ptr<QProgressDialog> m_progress;
    QString m_socketPath;
    qintptr m_receiver = -1;
};
