#pragma once

#include <QDialog>
#include <QStringList>
#include <memory>

namespace Ui { class ProjectModeDialog; }

/// 对点模式选择对话框
///
/// 新建工程时最先显示；选择结果决定后续工程资料导入流程并随工程保存。
/// 使用 ModeSlideShow 轮播选择器展示模式卡片。
class ProjectModeDialog : public QDialog
{
    Q_OBJECT
public:
    explicit ProjectModeDialog(QWidget *parent = nullptr);
    ~ProjectModeDialog() override;

    /// 当前选择的模式标识（ProjectMode::kStationRemoteCheck / kMasterStationSimulation / kMasterStationPointMatch）
    QString mode() const;

private:
    /// 三种模式的标识键（与轮播卡片顺序一致）
    QStringList m_modeKeys;

    std::unique_ptr<Ui::ProjectModeDialog> ui;
};
