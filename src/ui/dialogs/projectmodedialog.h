#pragma once

#include <QDialog>
#include <QPixmap>
#include <memory>
#include <QVector>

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

protected:
    /// 窗口尺寸变化时按比例缩放架构图，避免图像拉伸变形
    void resizeEvent(QResizeEvent *event) override;
    /// 首次显示后布局完成时渲染架构图（构造函数中标签尚未布局，尺寸为 0）
    void showEvent(QShowEvent *event) override;

private:
    void updateDescription(int index);
    /// 将当前模式的架构图按保持比例缩放到 lbl_arch 区域并显示
    void updateArchImage();

    /// 三种模式对应的架构图（顺序与下拉项一致：站内远动校核/模拟主站对点/主厂站自动对点）
    QVector<QPixmap> m_archPixmaps;

    std::unique_ptr<Ui::ProjectModeDialog> ui;
};
