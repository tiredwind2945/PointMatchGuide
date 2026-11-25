#include "ui/qml/states/workflowstate.h"
#include "ui/qml/states/importpagestate.h"
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QSettings>
#include <QFile>
#include <QDebug>
#include <QStandardPaths>
#include <cstdio>
#include "logging/logconfiguration.h"
#include "logging/performancemonitor.h"
#include "logging/logcategories.h"
#include "platform/network/common/receivernetworkhelper.h"

int main(int argc, char *argv[])
{
    if (argc >= 3 && qstrcmp(argv[1], "--apply-receiver-network") == 0) {
#ifdef PMG_WINDOWS_DEMO
        std::fprintf(stderr, "Network helper is unavailable in the Windows demo build.\n");
        return 1;
#else
        QCoreApplication helper(argc, argv);
        return runReceiverNetworkHelper(helper.arguments().at(2));
#endif
    }
    QGuiApplication app(argc, argv);
    app.setWindowIcon(QIcon(QStringLiteral(":/qml/assets/appicon.svg")));
    QCoreApplication::setOrganizationName(QStringLiteral("Wiscom"));
    QCoreApplication::setApplicationName(QStringLiteral("PointMatchGuideQml"));
    QCoreApplication::setApplicationVersion(QString::fromLatin1(PMG_PRODUCT_VERSION));
    QQuickStyle::setStyle(QStringLiteral("Basic"));
    // Outlives QML, engineering tasks and protocol producers; drains last on exit.
    PowerComm::Logging::LogManager logger(pointMatchLogConfiguration());
    QString loggingError;
    if (!logger.install(&loggingError)) {
        std::fprintf(stderr, "Logging initialization failed: %s\n", qUtf8Printable(loggingError));
        return 1;
    }
    const QString rules = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation) + QStringLiteral("/logging.ini");
    if (QFile::exists(rules)) logger.loadRules(rules);
    // Sample the GUI event loop from startup through state/protocol teardown.
    // Declared after the logger so the final summary is drained before logging exits.
    PerformanceMonitor performanceMonitor;
    performanceMonitor.start();
    QSettings settings;
    WorkflowState workflow;
    workflow.logs()->attach(&logger);
    ImportPageState imports;
    QObject::connect(&imports, &ImportPageState::projectChanged, &logger, [&] {
        logger.setContextDirectory(imports.projectDirectory());
    });
    qCInfo(PointMatchGuide::Logging::appCategory) << "PointMatchGuide Qt 6 启动" << QCoreApplication::applicationVersion();
    workflow.setTheme(settings.value(QStringLiteral("ui/theme"), workflow.theme()).toInt());
    QObject::connect(&workflow, &WorkflowState::themeChanged, &app, [&] {
        settings.setValue(QStringLiteral("ui/theme"), workflow.theme());
    });
    // The engine and all QML objects are destroyed before the injected state.
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("workflow"), QVariant::fromValue(&workflow)},
                                 {QStringLiteral("imports"), QVariant::fromValue(&imports)}});
    engine.load(QUrl(QStringLiteral("qrc:/qml/workflowshell.qml")));
    if (engine.rootObjects().isEmpty())
        return 1;
    return app.exec();
}
