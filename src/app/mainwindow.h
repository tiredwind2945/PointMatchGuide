#pragma once

#include "ui/context/projectuicontext.h"
#include <functional>

#include <QWidget>
#include <QMenu>
#include <memory>

QT_BEGIN_NAMESPACE
namespace Ui { class MainWindow; }
QT_END_NAMESPACE

class ImportController;
class ValidationController;
class NetworkConfigController;
class ChannelConfigController;
class StationRemoteCheckEngine;
class SequenceForwardingEngine;
class PointMatchTransportAdapter;
class StationRemoteCheckController;
class MasterStationPointMatchEngine;
class MasterStationPointMatchController;
class SequenceForwardingController;
class BackendVerifyController;
class ReportPageController;
namespace PowerComm::Logging { class LogManager; }
class LogWindow;
class PerformanceMonitor;
class Simu104Controller;
class Simu61850Controller;
class MasterStationSimulationController;
class WindowChrome;
class OperationAuthorizationFilter;

/// 主窗口
///
/// 职责收敛为：页面编排（5 步向导）、工程上下文（启动选择/加载/最近工程）、
/// 以及各页面控制器的组装。页面内具体逻辑已拆分为：
///   ImportController（数据导入页 数据导入）、ValidationController（数据校验页 校验）、
///   ChannelConfigController + NetworkConfigController（网络设置页）、
///   Simu104Controller / Simu61850Controller（对点工作页 模拟）。
class MainWindow : public QWidget, public ProjectUiContext
{
    Q_OBJECT

public:
    explicit MainWindow(PowerComm::Logging::LogManager *logManager,
                        QWidget *parent = nullptr);
    ~MainWindow();

    void initUI();
    void initImportPage();
    void initValidationPage();
    void initChannelConfigPage();
    void initPointCheckPage();
    void initAcceptanceReportPage();
    /// 无工程时显示工程管理；仅成功打开工程后显示对应工作页面。
    bool selectProject();
    void loadProjectContext(const QString &projectDir);
    void startScdImport(const QString &filePath);

    /// 当前对点模式标识（ProjectMode 常量）。
    QString projectMode() const override { return m_projectMode; }
    /// 站内远动校核模式下显示或收起底层协议调试页。
    void setStationAdvancedDebugVisible(bool visible);
    /// 主厂站自动对点模式下显示或收起 104/61850 协议调试页。
    void setMasterStationAdvancedDebugVisible(bool visible);
    /// 顺序转发模式下显示或收起 IEC 61850 装置模拟页。
    void setSequenceForwardingAdvancedDebugVisible(bool visible);
    /// 主站模拟独立工作台已经打开时，启动流程不应再次显示五步向导主界面。
    bool isMasterSimWorkspaceActive() const;

    // ====================================================================
    //  供控制器访问的工程上下文
    // ====================================================================
    QString projectDir() const override { return m_currentProjectDir; }
    int projectId() const override { return m_currentProjectId; }
    void setProjectId(int id) override { m_currentProjectId = id; }

    QString scdFile() const override { return m_selected_SCDFile; }
    void setScdFile(const QString &p) override { m_selected_SCDFile = p; }
    QString rcdFile() const override { return m_selected_RCDFile; }
    void setRcdFile(const QString &p) override { m_selected_RCDFile = p; }
    QString excelFile() const override { return m_selected_ExcelFile; }
    void setExcelFile(const QString &p) override { m_selected_ExcelFile = p; }
    QString cimeFile() const override { return m_selected_CIMEFile; }
    void setCimeFile(const QString &p) override { m_selected_CIMEFile = p; }

private:
    /// 统一保存左右配置并应用网络，仅在成功后启动主工程 61850 服务。
    void saveAndStart61850();
    void closeEvent(QCloseEvent *event) override;
#ifdef Q_OS_WIN
    bool nativeEvent(const QByteArray &eventType, void *message, long *result) override;
#endif
    /// 异步写入收口前保留工程数据库；完成后在下一轮事件循环继续关闭/切换。
    bool deferUntilSequenceStopped(const std::function<void()> &continuation);
    void refreshRecentProjectsMenu();
    /// 刷新接收方列表中各源 IP 的连接/报告状态。
    void update61850ClientReceiverStatus();
    /// 按当前对点模式应用界面显隐（主站模拟预验收仅保留 104 模拟 tab 与 104 通道分组）
    void applyProjectMode();
    /// 安装控制操作的角色限制、口令复核和审计入口。
    void initializeOperationAuthorization();
private slots:
    void slot_openUserManager();

private:
    // ui 由 unique_ptr 独占持有（~MainWindow 自动释放，无需手动 delete）
    std::unique_ptr<Ui::MainWindow> ui;

    // ---- 工程状态 ----
    QString m_currentProjectDir;
    int m_currentProjectId = 0;
    QString m_projectMode;   ///< 当前工程对点模式（ProjectMode 常量）
    bool m_stationAdvancedDebug = false; ///< 站内模式是否临时显示协议调试页
    bool m_masterStationAdvancedDebug = false; ///< 主厂站模式是否临时显示协议调试页
    bool m_sequenceForwardingAdvancedDebug = false; ///< 顺序转发模式是否显示协议调试页

    // ---- 导入的文件路径 ----
    QString m_selected_SCDFile;
    QString m_selected_CIMEFile;
    QString m_selected_ExcelFile;
    QString m_selected_RCDFile;

    // ---- 最近工程菜单 ----
    QMenu *m_recentMenu = nullptr;

    // ---- 页面控制器 ----
    // 以下四个控制器未挂 QObject 父对象，由 unique_ptr 独占持有（原先泄漏）
    std::unique_ptr<ImportController> m_importCtrl;
    std::unique_ptr<ValidationController> m_validationCtrl;
    std::unique_ptr<NetworkConfigController> m_netConfigCtrl;
    std::unique_ptr<ChannelConfigController> m_channelCtrl;
    // 以下控制器均以 MainWindow 为 QObject 父对象，生命周期由 Qt 父子机制托管
    StationRemoteCheckEngine *m_stationCheckEngine = nullptr;
    std::unique_ptr<SequenceForwardingEngine> m_sequenceForwardingEngine;
    PointMatchTransportAdapter *m_pointMatchTransport = nullptr;
    StationRemoteCheckController *m_stationCheckCtrl = nullptr;
    MasterStationPointMatchEngine *m_masterStationPointMatchEngine = nullptr;
    MasterStationPointMatchController *m_masterStationPointMatchController = nullptr;
    std::unique_ptr<SequenceForwardingController> m_sequenceForwardingController;
    BackendVerifyController *m_backendCtrl = nullptr;
    ReportPageController *m_reportCtrl = nullptr;
    PowerComm::Logging::LogManager *m_logManager = nullptr;
    LogWindow *m_logWindow = nullptr;
    PerformanceMonitor *m_performanceMonitor = nullptr;

    // ---- A/B 网模拟控制器（对点工作页）----
    Simu104Controller *m_simu104Ctrl = nullptr;
    std::unique_ptr<Simu61850Controller> m_simu61850Ctrl;
    std::unique_ptr<MasterStationSimulationController> m_masterStationSimulationController;
    std::unique_ptr<WindowChrome> m_windowChrome;
    std::unique_ptr<OperationAuthorizationFilter> m_operationAuthorization;
};
