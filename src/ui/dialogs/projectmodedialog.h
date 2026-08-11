#pragma once

#include <QDialog>
#include <memory>

namespace Ui { class ProjectModeDialog; }

/// 对点模式选择对话框
///
/// 打开尚未设置对点模式的工程时提示一次：选择模式后随工程保存；
/// 用户取消则本次按默认模式打开（下次打开仍会提示）。
class ProjectModeDialog : public QDialog
{
    Q_OBJECT
public:
    explicit ProjectModeDialog(QWidget *parent = nullptr);
    ~ProjectModeDialog() override;

    /// 当前选择的模式标识（ProjectMode::kStation / kMasterSim / kFormal）
    QString mode() const;

private:
    void updateDescription(int index);

    std::unique_ptr<Ui::ProjectModeDialog> ui;
};
