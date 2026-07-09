#include "mainwindow.h"
#include "projectmanagerdialog.h"
#include "logindialog.h"
#include "dbmanager.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QMessageBox>
#include <QSettings>
#include <QStandardPaths>
#include <QDateTime>
#include <QDebug>

int main(int argc, char *argv[])
{
    // 防止在有些系统上高分屏下界面太小
#if QT_VERSION >= QT_VERSION_CHECK(5, 6, 0)
    QApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
#endif
    QApplication a(argc, argv);

    // 应用信息
    QString app_name = QString::fromLocal8Bit("PointMatchGuide");
    QString version_str = "1.1.0";
    QCoreApplication::setApplicationName(app_name);
    QCoreApplication::setOrganizationName("Wiscom System");
    QCoreApplication::setApplicationVersion(version_str);

    // ---- 配置库（config db） ----
    QString configDir = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    QDir().mkpath(configDir);
    QString configDb = configDir + "/config.db";

    if (!DBManager::instance().initConfig(configDb)) {
        QMessageBox::critical(nullptr, "数据库错误", "无法初始化配置数据库，程序将退出。");
        return 1;
    }
    DBManager::instance().setCurrentUser(1);

    // ---- 启动项目管理器 ----
    MainWindow w;

    {
        ProjectManagerDialog pmDlg(&w);
        if (pmDlg.exec() == QDialog::Accepted) {
            QString projectPath = pmDlg.selectedProjectPath();
            if (!projectPath.isEmpty()) {
                if (!QFile::exists(projectPath + "/project.db")) {
                    QMessageBox::warning(&w, "错误", "工程数据库文件不存在:\n" + projectPath + "/project.db");
                } else if (DBManager::instance().openProject(projectPath)) {
                    w.loadProjectContext(projectPath);
                } else {
                    QMessageBox::warning(&w, "错误", "无法打开工程数据库:\n" + projectPath);
                }
            }
        }
        // 用户点"进入主页"或取消 → 显示空主界面，后续可通过项目管理打开工程
    }

    // 加载 QSS 样式
    {
        QFile qssFile(":/resources/qss/qss.qss");
        if (qssFile.open(QFile::ReadOnly)) {
            QString styleSheet = QLatin1String(qssFile.readAll());
            a.setStyleSheet(styleSheet);
        }
    }

    w.show();

    return a.exec();
}
