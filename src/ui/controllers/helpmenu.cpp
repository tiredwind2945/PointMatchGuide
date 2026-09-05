#include "helpmenu.h"
#include "ui/dialogs/logexportdialog.h"
#include <QCoreApplication>
#include <QMessageBox>

HelpMenu::HelpMenu(std::function<QString()> projectDirectory, QWidget *parent)
    : QMenu(parent)
{
    setObjectName(QStringLiteral("menu_help"));
    auto *update = addAction(QStringLiteral("软件更新（暂不可用）"));
    update->setObjectName(QStringLiteral("action_software_update"));
    connect(update, &QAction::triggered, this, [this] {
        QMessageBox::information(parentWidget(), QStringLiteral("软件更新"),
            QStringLiteral("当前版本：%1\n\n当前版本尚不支持软件内更新。请使用正式发布的安装包更新软件。")
                .arg(QCoreApplication::applicationVersion()));
    });
    auto *logs = addAction(QStringLiteral("导出日志…"));
    logs->setObjectName(QStringLiteral("action_export_logs"));
    connect(logs, &QAction::triggered, this, [this, projectDirectory] {
        LogExportDialog dialog(projectDirectory ? projectDirectory() : QString(), parentWidget());
        dialog.exec();
    });
    addSeparator();
    auto *about = addAction(QStringLiteral("关于 PointMatchGuide"));
    about->setObjectName(QStringLiteral("action_about"));
    connect(about, &QAction::triggered, this, [this] {
        QMessageBox::about(parentWidget(), QStringLiteral("关于 PointMatchGuide"),
            QStringLiteral("PointMatchGuide 自动对点向导\n版本：%1")
                .arg(QCoreApplication::applicationVersion()));
    });
}
