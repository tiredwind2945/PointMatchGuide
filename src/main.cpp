#include "mainwindow.h"
#include "dbmanager.h"
#include "logindialog.h"
#include "projectmanagerdialog.h"

#include <QApplication>
#include <QFile>
#include <QDebug>

#include <QDateTime>
#include <QDir>
#include <QMessageBox>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

int main(int argc, char *argv[])
{
    qputenv("QT_STYLE_OVERRIDE", 0);
    QApplication a(argc, argv);
    // UTF-8 默认编码，无需显式设置（QTextCodec 在 Qt 5.15 已弃用）

#ifdef Q_OS_WIN
    AllocConsole();
    freopen("CONOUT$", "w", stdout);
    freopen("CONOUT$", "w", stderr);
#endif

    auto app_name = QCoreApplication::applicationName();
    QString datetime_str = QString(__DATE__) + QString(__TIME__);
    datetime_str.replace("  ", " 0");
    QDateTime datetime = QLocale(QLocale::English).toDateTime(datetime_str, "MMM dd yyyyhh:mm:ss");
    QString version_str = QString("- v1.0.0 - %1 构建").arg(datetime.toString("yyyy-MM-dd"));
    QCoreApplication::setApplicationName(app_name);
    QCoreApplication::setOrganizationName("Wiscom System");
    QCoreApplication::setApplicationVersion(version_str);

    // 初始化数据库
    QString dbPath = QCoreApplication::applicationDirPath() + "/pointmatchguide.db";
    if (!QFile::exists(dbPath)) {
        // 从资源文件复制模板数据库
        if (!QFile::copy(":/database/pointmatchguide.db", dbPath)) {
            QMessageBox::critical(nullptr, "数据库错误", "无法创建用户数据库文件。");
            return 1;
        }
        // 设置读写权限
        QFile::setPermissions(dbPath,
            QFile::ReadOwner | QFile::WriteOwner |
            QFile::ReadGroup | QFile::WriteGroup |
            QFile::ReadOther);
    }
    if (!DBManager::instance().init(dbPath)) {
        QMessageBox::critical(nullptr, "数据库错误", "无法初始化用户数据库，程序将退出。");
        return 1;
    }
    // 登录禁用期间默认当前用户为 admin
    DBManager::instance().setCurrentUser(1);

    // 登录验证
    // LoginDialog loginDlg;
    // if (loginDlg.exec() != QDialog::Accepted) {
    //     qDebug() << "User cancelled login";
    //     return 0;
    // }
    // DBManager::instance().setCurrentUser(loginDlg.loggedInUser().id);
    // qDebug() << "User logged in:" << loginDlg.loggedInUser().username;

    MainWindow w;

    // 启动时弹出项目管理器
    ProjectManagerDialog pmDlg(&w);
    if (pmDlg.exec() == QDialog::Accepted) {
        int id = pmDlg.selectedProjectId();
        if (id > 0) {
            ProjectInfo proj = pmDlg.selectedProject();
            w.loadProjectContext(proj);
            // 如果新建工程时选了SCD文件，且尚未导入IED数据，则触发导入
            if (!proj.scdPath.isEmpty() && !DBManager::instance().hasProjectIEDs(id)) {
                w.startScdImport(proj.scdPath);
            }
        }
    }

    // set qss style
    QFile file(":/resources/qss/qss.qss");
    if(file.open(QFile::ReadOnly)) {
        QString styleSheet = QLatin1String(file.readAll());
        a.setStyleSheet(styleSheet);
    }

    w.show();
    //w.showMaximized();
    return a.exec();
}
