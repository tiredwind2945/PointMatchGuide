#include "mainwindow.h"
#include "projectmanagerdialog.h"
#include "logindialog.h"
#include "dbmanager.h"
#include "core/linuxdirectlinkroutepolicy.h"
#include <powercomm/platform/privilegedhelper.h>
#include "include/networkhelper.h"
#include "privilegedsockettransfer.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QIcon>
#include <QMessageBox>
#include <QSettings>
#include <QStandardPaths>
#include <QDateTime>
#include <QDebug>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QProcess>

// 通过 pkexec 提权执行网络设置后，由该函数读取临时文件并实际调用系统接口
static bool applyNetConfigFromJson(const QString &jsonPath)
{
    QFile f(jsonPath);
    if (!f.open(QIODevice::ReadOnly))
        return false;
    QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    f.close();
    QFile::remove(jsonPath);
    if (!doc.isObject())
        return false;

    QJsonObject obj = doc.object();
    QString netcard = obj.value("netcard").toString();
    QString ip      = obj.value("ip").toString();
    QString mask    = obj.value("mask").toString();
    QString gateway = obj.value("gateway").toString();
    QString osId    = obj.value("osId").toString();

    if (osId == "windows") {
        // Windows：netsh 设置静态 IP（本模式由 UAC 提权启动，具备管理员权限）
        return WISCOM::NETWORK::setNetConfig_Windows(netcard, ip, mask, gateway);
    } else if (osId == "kylin" || osId == "kylin-v10") {
        QString errMsg;
        const bool ok = WISCOM::NETWORK::setNetConfig_Kylin(netcard, {ip}, mask, gateway, &errMsg);
        if (!ok)
            // 失败原因写到 stderr：UI 侧通过 pkexec 子进程捕获后展示给用户
            qWarning() << "setNetConfig_Kylin failed:" << errMsg;
        return ok;
    } else if (osId == "ubuntu") {
        return WISCOM::NETWORK::setNetConfig_Ubuntu(netcard, ip, mask, gateway);
    } else if (osId == "linx") {
        return WISCOM::NETWORK::setNetConfig_Linx(netcard, {ip}, mask, gateway);
    }
    qWarning() << "applyNetConfigFromJson: unknown osId:" << osId;
    return false;
}

// pkexec 提权：为 61850 网卡设置静态 IP + 绑定 IED IP
static bool applyIedIPsFromJson(const QString &jsonPath)
{
    QFile f(jsonPath);
    if (!f.open(QIODevice::ReadOnly))
        return false;
    QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    f.close();
    QFile::remove(jsonPath);
    if (!doc.isObject())
        return false;

    QJsonObject obj = doc.object();
    QString netcard = obj.value("netcard").toString();
    QString osId    = obj.value("osId").toString();
    QString ip      = obj.value("ip").toString();
    QString mask    = obj.value("mask").toString();
    QString gateway = obj.value("gateway").toString();
    QString socketPath = obj.value("listenSocketPath").toString();
    const int listenPort = obj.value("listenPort").toInt(102);
    QJsonArray ipArr = obj.value("iedIPs").toArray();
    QStringList iedIPs;
    for (const auto &v : ipArr)
        iedIPs << v.toString();

    // 1. 设置本机静态 IP（若提供了 ip/mask）
    if (!ip.isEmpty() && !mask.isEmpty()) {
        if (osId == "windows") {
            if (!WISCOM::NETWORK::setNetConfig_Windows(netcard, ip, mask, gateway)) {
                qWarning() << "setNetConfig_Windows failed for" << netcard;
                return false;
            }
        } else if (osId == "kylin" || osId == "kylin-v10") {
            QString errMsg;
            if (!WISCOM::NETWORK::setNetConfig_Kylin(netcard, {ip}, mask, gateway, &errMsg)) {
                qWarning() << "setNetConfig_Kylin failed:" << errMsg;
                return false;
            }
        } else if (osId == "ubuntu") {
            if (!WISCOM::NETWORK::setNetConfig_Ubuntu(netcard, ip, mask, gateway)) {
                qWarning() << "setNetConfig_Ubuntu failed for" << netcard;
                return false;
            }
        } else if (osId == "linx") {
            if (!WISCOM::NETWORK::setNetConfig_Linx(netcard, {ip}, mask, gateway)) {
                qWarning() << "setNetConfig_Linx failed for" << netcard;
                return false;
            }
        }
    }

    // 2. 添加 IED IP
    QString errMsg;
    bool ok = WISCOM::NETWORK::addIedIPs(netcard, iedIPs, &errMsg, mask);
    if (!ok) {
        qWarning() << "addIedIPs failed:" << errMsg;
        return false;
    }

#ifndef Q_OS_WIN
    // 同一次 root 授权内预绑定 MMS 特权端口，并把监听句柄交回普通用户进程。
    if (!socketPath.isEmpty() && listenPort > 0 && listenPort < 1024) {
        if (!PrivilegedSocketTransfer::bindAndSend(
                QStringLiteral("0.0.0.0"), quint16(listenPort), socketPath, &errMsg)) {
            qWarning() << "reserve IEC61850 listen port failed:" << errMsg;
            return false;
        }
    }
#endif
    return true;
}

/// pkexec 提权：为同网段双直连链路写入精确 /32 路由，并收敛 ARP 应答策略。
static bool applyDirectLinkRoutesFromJson(const QString &jsonPath)
{
#ifdef Q_OS_WIN
    Q_UNUSED(jsonPath);
    return false;
#else
    QFile file(jsonPath);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll());
    file.close();
    QFile::remove(jsonPath);
    if (!document.isObject())
        return false;
    const QJsonObject object = document.object();
    const QString remoteIp = object.value(QStringLiteral("remoteDeviceIp")).toString();
    const QString remoteInterface = object.value(QStringLiteral("remoteDeviceInterface")).toString();
    const QString backendIp = object.value(QStringLiteral("monitoringBackendIp")).toString();
    const QString backendInterface = object.value(QStringLiteral("monitoringBackendInterface")).toString();
    const LinuxDirectLinkRouteConfig config{remoteIp, remoteInterface, backendIp, backendInterface};
    const QString validationError = LinuxDirectLinkRoutePolicy::validate(config);
    if (!validationError.isEmpty()) {
        qWarning() << "direct-link route configuration rejected:" << validationError;
        return false;
    }
    const auto run = [](const QStringList &arguments) {
        QProcess process;
        process.start(QStringLiteral("ip"), arguments);
        if (!process.waitForFinished(10000)
            || process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
            qWarning() << "route configuration failed:" << process.readAllStandardError();
            return false;
        }
        return true;
    };
    if (!run({QStringLiteral("route"), QStringLiteral("replace"),
              remoteIp + QStringLiteral("/32"), QStringLiteral("dev"), remoteInterface})
        || !run({QStringLiteral("route"), QStringLiteral("replace"),
                 backendIp + QStringLiteral("/32"), QStringLiteral("dev"), backendInterface})) {
        return false;
    }
    for (const QString &setting : {QStringLiteral("net.ipv4.conf.all.arp_ignore=1"),
                                   QStringLiteral("net.ipv4.conf.all.arp_announce=2")}) {
        QProcess process;
        process.start(QStringLiteral("sysctl"), {QStringLiteral("-w"), setting});
        if (!process.waitForFinished(10000)
            || process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
            qWarning() << "ARP policy configuration failed:" << process.readAllStandardError();
            return false;
        }
    }
    return true;
#endif
}

int main(int argc, char *argv[])
{
    QStringList processArguments;
    processArguments.reserve(argc);
    for (int i = 0; i < argc; ++i)
        processArguments.append(QString::fromLocal8Bit(argv[i]));

    int helperExitCode = 0;
    if (PowerComm::Platform::handlePrivilegedHelperProcess(processArguments,
                                                           &helperExitCode)) {
        return helperExitCode;
    }

    // ---- pkexec 提权处理：网络设置（无窗口，静默执行后退出）----
    if (argc >= 3) {
        QString arg1 = QString::fromLocal8Bit(argv[1]);
        if (arg1 == "--apply-net-104" || arg1 == "--apply-net-backend") {
            QCoreApplication a(argc, argv);
            bool ok = applyNetConfigFromJson(QString::fromLocal8Bit(argv[2]));
            return ok ? 0 : 1;
        }
        if (arg1 == "--apply-net-61850") {
            QCoreApplication a(argc, argv);
            bool ok = applyIedIPsFromJson(QString::fromLocal8Bit(argv[2]));
            return ok ? 0 : 1;
        }
        if (arg1 == "--apply-direct-link-routes") {
            QCoreApplication a(argc, argv);
            return applyDirectLinkRoutesFromJson(QString::fromLocal8Bit(argv[2])) ? 0 : 1;
        }
    }

    // 防止在有些系统上高分屏下界面太小
#if QT_VERSION >= QT_VERSION_CHECK(5, 6, 0)
    QApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
#endif
    QApplication a(argc, argv);

    // 全局应用图标：所有窗口（含启动阶段的项目管理对话框）默认使用。
    // 注意：SVG 必须先经 QPixmap 加载再包成 QIcon（直接 QIcon(svg) 在该构建上会闪退，见 mainwindow 注释）
    a.setWindowIcon(QIcon(QPixmap(":/resources/appicon.svg")));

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
    // 项目管理对话框不带父窗口（主窗口此时尚未 show），
    // 作为独立顶层窗口（Qt::Window 类型）保证任务栏显示按钮与图标
    MainWindow w;
    ProjectManagerDialog pmDlg;
    const int projectManagerResult = pmDlg.exec();
    if (projectManagerResult == ProjectManagerDialog::ExitApplication) {
        // 启动阶段尚未进入主事件循环，直接返回才能确保主界面不再被打开。
        return 0;
    }
    if (projectManagerResult == QDialog::Accepted) {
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

    // 加载 QSS 样式
    QFile qssFile(":/resources/qss/qss.qss");
    if (qssFile.open(QFile::ReadOnly)) {
        QString styleSheet = QLatin1String(qssFile.readAll());
        a.setStyleSheet(styleSheet);
    }
    
    // 主站模拟使用独立 IEC 104 工作台；该模式下不要再次显示五步向导。
    if (!w.isMasterSimWorkspaceActive())
        w.show();

    return a.exec();
}
