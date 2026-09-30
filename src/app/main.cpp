#include "platform/network/common/receivernetworkhelper.h"
#include "mainwindow.h"
#include "ui/theme/thememanager.h"
#include "store/facade/dbmanager.h"
#include "ui/dialogs/logindialog.h"
#include "platform/network/linux/linuxreceivernetworkexecutor.h"
#include "platform/network/windows/windowsnetworkbroker.h"
#include "platform/timesync/iec61850timesyncservice.h"
#include "platform/timesync/continuoussntprunner.h"
#include <powercomm/platform/privilegedhelper.h>
#include <powercomm/equipmenticons/EquipmentIcons.h>
#include <powercomm/logging/LogManager.h>
#include "logging/logcategories.h"
#include "logging/logconfiguration.h"
#include "platform/network/common/networkconfigurationexecutor.h"
#include "platform/privilege/privilegedsockettransfer.h"

#include "platform/network/common/networkdhcpconfiguration.h"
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
#include <QProcess>
#include <QElapsedTimer>
#include <QScopeGuard>
#include <cstdio>

// 通过管理员助手读取结构化请求，再交由当前平台执行器修改网卡。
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

    const QJsonObject object = doc.object();
    const NetworkConfigurationRequest request{
        object.value(QStringLiteral("netcard")).toString(),
        object.value(QStringLiteral("ip")).toString(),
        object.value(QStringLiteral("mask")).toString(),
        object.value(QStringLiteral("gateway")).toString()};
    const NetworkConfigurationResult result =
        NetworkConfigurationExecutor::applyStatic(request);
    if (!result.success)
        qWarning().noquote() << result.error;
    return result.success;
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
            return runReceiverNetworkHelper(QString::fromLocal8Bit(argv[2]));
        }
        if (arg1 == "--apply-net-104" || arg1 == "--apply-net-backend") {
            QCoreApplication a(argc, argv);
            bool ok = applyNetConfigFromJson(QString::fromLocal8Bit(argv[2]));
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
    // 应用信息
    const QString app_name = QString::fromLocal8Bit("PointMatchGuide");
    const QString version_str = QString::fromLatin1(PMG_PRODUCT_VERSION);
    QCoreApplication::setApplicationName(app_name);
    QCoreApplication::setOrganizationName("Wiscom System");
    QCoreApplication::setApplicationVersion(version_str);

    powercomm::equipmenticons::initialize();
    PowerComm::Logging::LogManager logManager(pointMatchLogConfiguration(), &a);
    QString loggingError;
    if (!logManager.install(&loggingError)) {
        std::fprintf(stderr, "Logging initialization failed: %s\n",
                     qUtf8Printable(loggingError));
        return 1;
    }
    const QString logIni = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation)
                           + QStringLiteral("/logging.ini");
    if (QFile::exists(logIni))
        logManager.loadRules(logIni);
    qCInfo(PointMatchGuide::Logging::appCategory, "PointMatchGuide 启动 版本=%s",
           qUtf8Printable(QCoreApplication::applicationVersion()));
    QElapsedTimer exitTimer;

    // 声明在窗口之前：窗口/控制器先析构，数据库随后关闭，日志最后排空，
    // 再销毁 QApplication 和 SQL 插件。作用域守卫覆盖启动取消与初始化失败。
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

#if POINTMATCH_ENABLE_TEST_SECURITY
    LoginDialog login;
    if (login.exec() != QDialog::Accepted) {
        exitTimer.start();
        qInfo("Exit: login cancelled; destroying windows");
        return 0;
    }
#endif

    // 工程管理是统一入口；取消或关闭时不显示无工程的主页。
    MainWindow w(&logManager);
    if (!w.selectProject()) {
        exitTimer.start();
        qInfo("Exit: project selection cancelled; destroying windows");
        return 0;
    }

    const int exitCode = a.exec();
    exitTimer.start();
    qInfo("Exit: main event loop stopped; destroying windows");
    return exitCode;
}
