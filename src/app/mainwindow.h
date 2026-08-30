#pragma once

#include <QWidget>
#include <QMenu>
#include <QPointer>
#include <memory>

QT_BEGIN_NAMESPACE
namespace Ui { class MainWindow; }
QT_END_NAMESPACE

class QButtonGroup;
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
class LogManager;
class LogWindow;
class Simu104Controller;
class Simu61850Controller;
class Iec104ClientDialog;
class LinuxDirectLinkRouteController;

/// 主窗口
///
/// 职责收敛为：页面编排（5 步向导）、工程上下文（打开/关闭/最近工程）、
/// 以及各页面控制器的组装。页面内具体逻辑已拆分为：
///   ImportController（数据导入页 数据导入）、ValidationController（数据校验页 校验）、
///   ChannelConfigController + NetworkConfigController（通道配置页 通道与网络）、
///   Simu104Controller / Simu61850Controller（对点工作页 模拟）。
class MainWindow : public QWidget
{
    Q_OBJECT

public:
    MainWindow(QWidget *parent = nullptr);
    ~MainWindow();
    static MainWindow *getMainWindow() { return mainwindow_pointer; }

    void initUI();
    void initImportPage();
    void initValidationPage();
    void initChannelConfigPage();
    void initPointCheckPage();
    void initAcceptanceReportPage();
    void loadProjectContext(const QString &projectDir);
    void startScdImport(const QString &filePath);

    /// 当前对点模式标识（ProjectMode 常量）。
    QString projectMode() const { return m_projectMode; }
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
    QString projectDir() const { return m_currentProjectDir; }
    int projectId() const { return m_currentProjectId; }
    void setProjectId(int id) { m_currentProjectId = id; }

    QString scdFile() const { return m_selected_SCDFile; }
    void setScdFile(const QString &p) { m_selected_SCDFile = p; }
    QString rcdFile() const { return m_selected_RCDFile; }
    void setRcdFile(const QString &p) { m_selected_RCDFile = p; }
    QString excelFile() const { return m_selected_ExcelFile; }
    void setExcelFile(const QString &p) { m_selected_ExcelFile = p; }
    QString cimeFile() const { return m_selected_CIMEFile; }
    void setCimeFile(const QString &p) { m_selected_CIMEFile = p; }

    int current104ChannelIndex() const { return m_currentChannelIndex; }
    int current61850ChannelIndex() const { return m_current61850ChannelIndex; }

    Simu104Controller *simu104Controller() const { return m_simu104Ctrl; }
    Simu61850Controller *simu61850Controller() const { return m_simu61850Ctrl.get(); }
    BackendVerifyController *backendController() const { return m_backendCtrl; }
    LogManager *logManager() const { return m_logManager; }

private:
    void closeCurrentProject();
    void refreshRecentProjectsMenu();
    QButtonGroup *setupChannelGroup(const QString &radioPrefix, int *currentIndex);
    /// 刷新通道建立页中两个入站 MMS Client 的独立连接/报告状态。
    void update61850ClientReceiverStatus();
    /// 按当前对点模式应用界面显隐（主站模拟预验收仅保留 104 模拟 tab 与 104 通道分组）
    void applyProjectMode();
    /// 打开或激活模拟主站专用的 IEC 104 客户端窗口。
    void showMasterSimDialog();

private slots:
    void slot_openUserManager();

private:
    // ui 由 unique_ptr 独占持有（~MainWindow 自动释放，无需手动 delete）
    std::unique_ptr<Ui::MainWindow> ui;
    static MainWindow *mainwindow_pointer;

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

    // ---- 通道索引（通道配置页 通道互斥组，网络控制器经 getter 读取）----
    int m_currentChannelIndex = 0;
    int m_current61850ChannelIndex = 0;

    // ---- 页面控制器 ----
    // 以下四个控制器未挂 QObject 父对象，由 unique_ptr 独占持有（原先泄漏）
    std::unique_ptr<ImportController> m_importCtrl;
    std::unique_ptr<ValidationController> m_validationCtrl;
    std::unique_ptr<NetworkConfigController> m_netConfigCtrl;
    std::unique_ptr<ChannelConfigController> m_channelCtrl;
    std::unique_ptr<LinuxDirectLinkRouteController> m_linuxDirectLinkRouteCtrl;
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
    LogManager *m_logManager = nullptr;
    LogWindow *m_logWindow = nullptr;

    // ---- A/B 网模拟控制器（对点工作页）----
    Simu104Controller *m_simu104Ctrl = nullptr;
    std::unique_ptr<Simu61850Controller> m_simu61850Ctrl;
    QPointer<Iec104ClientDialog> m_masterSimDialog;
};
