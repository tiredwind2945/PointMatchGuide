#pragma once

#include <QDialog>
#include <QPixmap>
#include <memory>
#include <QVector>

namespace Ui { class ProjectModeDialog; }

/// 对点模式选择对话框
///
/// 新建工程时最先显示；选择结果决定后续工程资料导入流程并随工程保存。
class ProjectModeDialog : public QDialog
{
    Q_OBJECT
public:
    explicit ProjectModeDialog(QWidget *parent = nullptr);
    ~ProjectModeDialog() override;

    /// 当前选择的模式标识（ProjectMode::kStationRemoteCheck / kMasterStationSimulation / kMasterStationPointMatch）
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

    /// 三种模式对应的架构图（顺序与下拉项一致：站内远动校核/主站模拟预验收/主厂站自动对点）
    QVector<QPixmap> m_archPixmaps;

    std::unique_ptr<Ui::ProjectModeDialog> ui;
};
