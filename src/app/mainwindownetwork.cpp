#include "mainwindow.h"
#include "ui_mainwindow.h"
#include "store/facade/dbmanager.h"
#include "ui/controllers/channelconfigcontroller.h"
#include "ui/controllers/networkconfigcontroller.h"
#include "simulation/ui/simu61850controller.h"
#include "pointmatch/sequenceforwarding/core/sequenceforwardingengine.h"
#include "pointmatch/sequenceforwarding/ui/sequenceforwardingcontroller.h"
#include <QTimer>
#include <QCloseEvent>
#include <QMessageBox>

void MainWindow::saveAndStart61850()
{
    if (!DBManager::instance().isProjectOpen()) {
        QMessageBox::warning(this, "61850 网络", "请先打开工程。");
        return;
    }
    if (m_netConfigCtrl->isReceiverNetworkBusy() || m_simu61850Ctrl->isServerActive()) {
        QMessageBox::warning(this, "61850 网络", "请等待网络操作完成，并先停止 61850 服务。");
        return;
    }
    ui->lbl_networkoperation_61850->setText(QStringLiteral("启动检查：正在校验配置"));
    const int projectId = DBManager::instance().currentProjectId();
    // 左侧 IED 与右侧接收方一起校验和保存；失败时不得操作系统网络或启动服务。
    const QString error = m_channelCtrl->saveReceiverNetworkConfig(projectId);
    if (!error.isEmpty()) {
        ui->lbl_networkoperation_61850->setText(QStringLiteral("配置未应用：") + error);
        QMessageBox::warning(this, "61850 网络", error);
        return;
    }
    m_simu61850Ctrl->reloadClientReadinessConfig();
    m_netConfigCtrl->applyReceiverNetwork(true, false,
        [this](bool success, qintptr socket, const QString &detail) {
            if (!success) {
                ui->lbl_networkoperation_61850->setText(QStringLiteral("最近网络操作失败：") + detail);
                QMessageBox::warning(this, "61850 网络", detail);
                return;
            }
            update61850ClientReceiverStatus();
            m_simu61850Ctrl->setExternalListenSocket(socket);
            m_simu61850Ctrl->startServerAfterNetworkApply();
            // 启动流程会等待协议服务进入 Running/Stopped；只在本次“保存并启动”
            // 确认真正运行后提示，不能把网络应用成功误报为服务启动成功。
            if (m_simu61850Ctrl->isServerRunning()) {
                QMessageBox::information(this, QStringLiteral("61850服务"),
                    QStringLiteral("网络配置已应用，61850服务启动成功。"));
            }
        });
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    // 不在提权子进程仍修改系统网络时销毁 UI；异常强杀由写前恢复记录处理。
    if (m_netConfigCtrl && m_netConfigCtrl->isReceiverNetworkBusy()) {
        event->ignore();
        return;
    }
    if (deferUntilSequenceStopped([this]() { close(); })) {
        event->ignore();
        return;
    }
    if (m_sequenceForwardingController)
        m_sequenceForwardingController->interruptManualSession();
    QWidget::closeEvent(event);
}

bool MainWindow::deferUntilSequenceStopped(const std::function<void()> &continuation)
{
    if (!m_sequenceForwardingEngine || !m_sequenceForwardingEngine->isRunning())
        return false;
    auto connection = std::make_shared<QMetaObject::Connection>();
    *connection = connect(m_sequenceForwardingEngine.get(), &SequenceForwardingEngine::finished,
                          this, [this, continuation, connection]() {
        disconnect(*connection);
        QTimer::singleShot(0, this, continuation);
    });
    m_sequenceForwardingEngine->stop();
    return true;
}
