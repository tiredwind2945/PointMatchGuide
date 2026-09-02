#include "mainwindow.h"
#include "ui/thememanager.h"
#include "projectmanagerdialog.h"
#include "logindialog.h"
#include "dbmanager.h"
#include "linuxreceivernetworkhelper.h"
#include "windowsnetworkbroker.h"
#include "iec61850timesynchelper.h"
#include "continuoussntphelper.h"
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
#include <QElapsedTimer>
#include <QScopeGuard>
#include <cstdio>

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

int main(int argc, char *argv[])
{
    // Windows 使用 Qt 的 Unicode 命令行读取中文临时目录；助手不初始化任何页面。
    if (argc >= 2 && (qstrcmp(argv[1], "--elevate-receiver-network") == 0
        || qstrcmp(argv[1], "--apply-windows-receiver-network") == 0)) {
        QCoreApplication app(argc, argv);
        const int result = WindowsNetworkBroker::dispatch(app.arguments());
        return result < 0 ? 1 : result;
    }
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
        if (arg1 == "--apply-receiver-network") {
            QCoreApplication a(argc, argv);
            QFile request(QString::fromLocal8Bit(argv[2]));
            if (!request.open(QIODevice::ReadOnly) || request.size() > 1024 * 1024)
                return 1;
            const auto object = QJsonDocument::fromJson(request.readAll()).object();
            ReceiverNetworkPlan plan;
            Iec61850TimeSyncConfig timeSync;
            const bool restore = object.value("restore").toBool();
            if (!object.value("restore").isBool()
                || (object.contains("timeSync")
                    && (!object.value("timeSync").isObject()
                        || !Iec61850TimeSyncConfigPolicy::decode(
                            object.value("timeSync").toObject(), &timeSync)))
                || (!restore
                    && (!ReceiverNetworkPlanPolicy::decode(
                            object.value("plan").toObject(), &plan)
                        || !Iec61850TimeSyncConfigPolicy::validatePlanMembership(
                            timeSync, plan).isEmpty()))) {
                qWarning() << "接收方网络请求不合法";
                return 1;
            }
            ManagedNetworkFeedback feedback;
            QString error = LinuxReceiverNetworkHelper::apply(plan, restore, &feedback);
            if (error.isEmpty() && !restore) {
                const QString syncError = Iec61850TimeSyncHelper::synchronizeSystemClock(
                    timeSync, plan, &feedback);
                if (!syncError.isEmpty()) {
                    error = QStringLiteral("网络已应用，但%1；未启动 61850 服务。")
                                .arg(syncError);
                }
            }
            if (error.isEmpty() && !restore && !object.value("socket").toString().isEmpty()) {
                const int port = object.value("port").toInt();
                if (port < 1 || port >= 1024)
                    error = QStringLiteral("网络已应用，但特权端口参数不合法。");
                else if (!PrivilegedSocketTransfer::bindAndSend("0.0.0.0", quint16(port), object.value("socket").toString(), &error))
                    error.prepend(QStringLiteral("网络已应用，但端口预绑定失败："));
            }
            if (!error.isEmpty())
                qWarning().noquote() << error;
            if (!error.isEmpty() || restore || !timeSync.enabled) {
                const auto feedbackJson = QJsonDocument(feedback.toJson()).toJson(QJsonDocument::Compact);
                std::fwrite(feedbackJson.constData(), 1, size_t(feedbackJson.size()), stdout);
                return error.isEmpty() ? 0 : 1;
            }
            // 首次对时和端口交接都已完成，可以让 UI 启动服务；随后保持本次
            // pkexec 权限，在独立事件循环中周期校时，不能再让网络进度框等进程退出。
            const QByteArray ready = ContinuousSntpHelper::encodeEvent(
                QStringLiteral("ready"), feedback);
            std::fwrite(ready.constData(), 1, size_t(ready.size()), stdout);
            std::fflush(stdout);
            return ContinuousSntpHelper::run(timeSync, plan);
        }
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
            qWarning() << "旧双直连入口已停用，请通过接收方网络页面应用受控方案。";
            return 1;
        }
    }

    // 防止在有些系统上高分屏下界面太小
#if QT_VERSION >= QT_VERSION_CHECK(5, 6, 0)
    QApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
#endif
    // 此守卫在 QApplication 之后析构；用标准输出设施标记 Qt 清理完成，
    // 避免 QApplication 销毁后再次使用 Qt 日志插件。
    const auto applicationCleanupNotice = qScopeGuard([] {
        std::fprintf(stderr, "Exit: QApplication destroyed\n");
        std::fflush(stderr);
    });
    QApplication a(argc, argv);
    QElapsedTimer exitTimer;

    // 声明在窗口之前：窗口/控制器先析构，数据库随后关闭，最后才销毁
    // QApplication 和 SQL 插件。作用域守卫同时覆盖启动取消与初始化失败。
    const auto databaseCleanup = qScopeGuard([&exitTimer] {
        QElapsedTimer timer;
        timer.start();
        qInfo("Exit: windows destroyed (%lld ms since exit requested); closing databases",
              static_cast<long long>(exitTimer.isValid() ? exitTimer.elapsed() : 0));
        DBManager::instance().closeProject();
        DBManager::instance().closeConfig();
        qInfo("Exit: databases closed (%lld ms); QApplication cleanup next",
              static_cast<long long>(timer.elapsed()));
    });

    // 全局应用图标：所有窗口（含启动阶段的项目管理对话框）默认使用。
    // 注意：SVG 必须先经 QPixmap 加载再包成 QIcon（直接 QIcon(svg) 在该构建上会闪退，见 mainwindow 注释）
    a.setWindowIcon(QIcon(QPixmap(":/resources/appicon.svg")));

    // 应用信息
    QString app_name = QString::fromLocal8Bit("PointMatchGuide");
    QString version_str = "1.1.0";
    QCoreApplication::setApplicationName(app_name);
    QCoreApplication::setOrganizationName("Wiscom System");
    QCoreApplication::setApplicationVersion(version_str);

    // 首个窗口创建前恢复主题，项目管理页和后续窗口使用同一份样式。
    QSettings appearanceSettings;
    ThemeManager themes(a, appearanceSettings);
    if (!themes.restore())
        themes.setTheme(AppTheme::Standard);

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
        exitTimer.start();
        qInfo("Exit: startup cancelled; destroying windows");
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

    
    // 主站模拟使用独立 IEC 104 工作台；该模式下不要再次显示五步向导。
    if (!w.isMasterSimWorkspaceActive())
        w.show();

    const int exitCode = a.exec();
    exitTimer.start();
    qInfo("Exit: main event loop stopped; destroying windows");
    return exitCode;
}
