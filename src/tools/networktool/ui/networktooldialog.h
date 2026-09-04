#pragma once

#include "tools/networktool/core/networktooltypes.h"

#include <QDialog>
#include <memory>

namespace Ui { class NetworkToolDialog; }
namespace NetworkTool { class NetworkToolController; }
class QTimer;

/// 网络排障工具独立窗口。仅采集输入和展示状态，任务编排由 Controller 负责。
class NetworkToolDialog : public QDialog
{
    Q_OBJECT
public:
    explicit NetworkToolDialog(QWidget *parent = nullptr);
    ~NetworkToolDialog() override;

private:
    void setupConnections();
    void applyCommonTarget();
    void applyScenarioDefaults(int index);
    void updateInterfaceProbeControls(int index);
    void updateStatusBar();
    void showInterfaceDetails();
    void showRouteAnalysis();
    void appendLog(const NetworkTool::LogEntry &entry);
    void applySettings(const NetworkTool::NetworkToolSettings &settings);
    NetworkTool::PingRequest pingRequest() const;
    NetworkTool::TcpProbeRequest tcpProbeRequest() const;

    std::unique_ptr<Ui::NetworkToolDialog> ui;
    std::unique_ptr<NetworkTool::NetworkToolController> m_controller;
    std::unique_ptr<QTimer> m_statusTimer;
    NetworkTool::ToolState m_toolState = NetworkTool::ToolState::Ready;
    quint64 m_capturePacketCount = 0;
    bool m_captureRunning = false;
};
