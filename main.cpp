#include "mainwindow.h"
#include "dbmanager.h"
#include "logindialog.h"

#include <QApplication>
#include <QFile>
#include <QDebug>
#include <QTextCodec>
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
    QTextCodec::setCodecForLocale(QTextCodec::codecForName("UTF-8"));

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
    QString dbPath = QCoreApplication::applicationDirPath() + "/users.db";
    if (!DBManager::instance().init(dbPath)) {
        QMessageBox::critical(nullptr, "数据库错误", "无法初始化用户数据库，程序将退出。");
        return 1;
    }

    // 登录验证
    // LoginDialog loginDlg;
    // if (loginDlg.exec() != QDialog::Accepted) {
    //     qDebug() << "User cancelled login";
    //     return 0;
    // }
    // qDebug() << "User logged in:" << loginDlg.loggedInUser().username;

    MainWindow w;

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
