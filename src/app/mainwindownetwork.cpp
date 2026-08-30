#include "mainwindow.h"
#include "ui_mainwindow.h"
#include "core/dbmanager.h"
#include "ui/controllers/channelconfigcontroller.h"
#include "ui/controllers/networkconfigcontroller.h"
#include "ui/controllers/simu61850controller.h"
#include <QCloseEvent>
#include <QMessageBox>

void MainWindow::apply61850Configuration(bool startServer, bool restoreOnly)
{
    if (!DBManager::instance().isProjectOpen()) {
        QMessageBox::warning(this, "61850 网络", "请先打开工程。");
        return;
    }
    if (m_netConfigCtrl->isReceiverNetworkBusy() || m_simu61850Ctrl->isServerActive()) {
        QMessageBox::warning(this, "61850 网络", "请等待网络操作完成，并先停止 61850 服务。");
        return;
    }
    const int projectId = DBManager::instance().currentProjectId();
    const QString error = restoreOnly ? QString() : m_channelCtrl->saveReceiverNetworkConfig(projectId);
    if (!error.isEmpty()) {
        ui->w_61850_receiver_config->setApplyStatus("未应用：" + error);
        QMessageBox::warning(this, "61850 网络", error);
        return;
    }
    m_simu61850Ctrl->reloadClientReadinessConfig();
    ui->w_61850_receiver_config->setApplyStatus("已保存，尚未应用");
    m_netConfigCtrl->applyReceiverNetwork(startServer, restoreOnly,
        [this, startServer, restoreOnly](bool success, qintptr socket, const QString &detail) {
            if (!success) {
                ui->w_61850_receiver_config->setApplyStatus("未就绪：" + detail);
                QMessageBox::warning(this, "61850 网络", detail);
                return;
            }
            update61850ClientReceiverStatus();
            if (startServer && !restoreOnly) {
                m_simu61850Ctrl->setExternalListenSocket(socket);
                m_simu61850Ctrl->startServerAfterNetworkApply();
            } else {
                QMessageBox::information(this, "61850 网络", detail);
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
    QWidget::closeEvent(event);
}
