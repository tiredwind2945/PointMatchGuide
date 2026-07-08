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
    // 模板库路径（源码目录，仅用于首次复制）
    QString templateDb = QCoreApplication::applicationDirPath()
                         + "/../../src/pointmatchguide/database/pointmatchguide.db";
    // 运行时数据库路径（可执行程序所在目录）
    QString dbPath = QCoreApplication::applicationDirPath() + "/pointmatchguide.db";

    if (!QFile::exists(dbPath)) {
        // 先尝试从源码模板库复制
        if (QFile::exists(templateDb)) {
            if (!QFile::copy(templateDb, dbPath)) {
                QMessageBox::critical(nullptr, "数据库错误", "无法创建用户数据库文件。");
                return 1;
            }
        } else {
            // 模板库不存在，由 createTables() 通过 init_database.sql 建表
            // 此时 dbPath 尚不存在，init() 中 SQLite 会自动创建空文件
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
            // 注：loadProjectContext 已内部判断是否自动触发 SCD 导入
            // 这里不再重复调用 startScdImport，避免并发线程竞态条件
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
