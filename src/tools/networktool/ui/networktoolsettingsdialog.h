#pragma once

#include "tools/networktool/core/networktooltypes.h"

#include <QDialog>
#include <memory>

namespace Ui { class NetworkToolSettingsDialog; }

/// 网络排障工具设置对话框；仅负责设置值的采集与回填。
class NetworkToolSettingsDialog : public QDialog
{
    Q_OBJECT
public:
    explicit NetworkToolSettingsDialog(QWidget *parent = nullptr);
    ~NetworkToolSettingsDialog() override;

    void setSettings(const NetworkTool::NetworkToolSettings &settings);
    NetworkTool::NetworkToolSettings settings() const;

private:
    std::unique_ptr<Ui::NetworkToolSettingsDialog> ui;
};
