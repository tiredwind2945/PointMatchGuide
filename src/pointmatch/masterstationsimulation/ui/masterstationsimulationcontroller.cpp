#include "masterstationsimulationcontroller.h"

#include "tools/iec104client/iec104clientdialog.h"

#include <QApplication>
#include <QIcon>
#include <QTimer>
#include <QWidget>

MasterStationSimulationController::MasterStationSimulationController(
    QWidget *host, QObject *parent)
    : QObject(parent), m_host(host)
{
}

MasterStationSimulationController::~MasterStationSimulationController() = default;

void MasterStationSimulationController::showWorkspace()
{
    if (m_dialog) {
        m_dialog->showNormal();
        m_dialog->raise();
        m_dialog->activateWindow();
        QTimer::singleShot(0, this, [this]() {
            if (m_host)
                m_host->hide();
        });
        return;
    }

    // 主站模拟使用独立顶层窗口，避免隐藏主窗口时连带隐藏工作台。
    m_dialog = std::make_unique<Iec104ClientDialog>(nullptr);
    Iec104ClientDialog *dialog = m_dialog.get();
    dialog->setWindowFlags(((dialog->windowFlags() & ~Qt::WindowType_Mask) | Qt::Window)
                           | Qt::WindowMinimizeButtonHint
                           | Qt::WindowMaximizeButtonHint
                           | Qt::WindowCloseButtonHint);
    dialog->setWindowIcon(QApplication::windowIcon());
    dialog->setWindowModality(Qt::NonModal);
    dialog->setWindowTitle(QStringLiteral("主站模拟 - IEC 60870-5-104 客户端"));

    connect(dialog, &QDialog::finished, this, [this, dialog]() {
        QTimer::singleShot(0, this, [this, dialog]() {
            if (m_dialog.get() != dialog)
                return;
            m_dialog.reset();
            // 关闭独立工作台即结束本次主站模拟会话。
            if (m_host)
                m_host->close();
        });
    });

    dialog->show();
    dialog->raise();
    dialog->activateWindow();
    QTimer::singleShot(0, this, [this]() {
        if (m_host && m_dialog)
            m_host->hide();
    });
}

void MasterStationSimulationController::closeWorkspace()
{
    if (m_dialog)
        m_dialog->close();
}

bool MasterStationSimulationController::isWorkspaceActive() const
{
    return bool(m_dialog);
}
