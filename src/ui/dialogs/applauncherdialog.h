#pragma once

#include <QDialog>
#include <QString>
#include <QList>
#include <memory>

namespace Ui { class AppLauncherDialog; }

/// 全部应用入口（类安卓应用列表）
///
/// 按分类（通信模拟 / 实用工具等）以图标网格展示已集成应用，
/// 点击图标启动对应功能；尚未实现的应用以“开发中”占位，点击给出提示。
class AppLauncherDialog : public QDialog
{
    Q_OBJECT
public:
    explicit AppLauncherDialog(QWidget *parent = nullptr);
    ~AppLauncherDialog() override;

private:
    /// 单个应用条目（图标网格的一项）
    struct AppEntry {
        QString key;         ///< 应用标识（launchApp 分发用）
        QString category;    ///< 所属分类名（如“通信模拟”“实用工具”）
        QString name;        ///< 应用名
        QString iconPath;    ///< 图标资源路径
        QString desc;        ///< 应用描述（tooltip）
        bool enabled = true; ///< 是否已实现（false=开发中占位）
    };

    void buildAppGrid();
    void launchApp(const AppEntry &entry);

    std::unique_ptr<Ui::AppLauncherDialog> ui;
};
