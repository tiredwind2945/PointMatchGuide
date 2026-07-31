#pragma once

#include <QWidget>
#include <QSet>
#include <QMenu>
#include <QTcpSocket>
#include <functional>

QT_BEGIN_NAMESPACE
namespace Ui { class MainWindow; }
QT_END_NAMESPACE

// 前向声明
class QLineEdit;
class QComboBox;
class QLabel;
class QPushButton;
class QTimer;
class QButtonGroup;
class QTreeView;
class QStandardItemModel;
class QStandardItem;
class QProgressDialog;
class QThread;
class Simu104FilterProxy;
class Simu61850FilterProxy;
class Simu104Controller;
class Simu61850Controller;

// 项目内头文件
#include "parser/scdparser.h"
#include "dbmanager.h"
#include "validate/validate_types.h"
#include "models/simu104_model.h"
#include "models/simu61850_model.h"
#include "models/simu61850_filter_proxy.h"
#include "iec104/iec104client.h"
#include "iec61850/iec61850server.h"

class MainWindow : public QWidget
{
    Q_OBJECT

    // ====================================================================
    //  公开接口
    // ====================================================================
public:
    MainWindow(QWidget *parent = nullptr);
    ~MainWindow();
    static MainWindow *getMainWindow() { return mainwindow_pointer; }

    void initUI();
    void initPage1();
    void initPage2();
    void initPage3();
    void initPage4();
    void loadProjectContext(const QString &projectDir);
    void startScdImport(const QString &filePath);

    // ====================================================================
    //  私有方法
    // ====================================================================
private:
    // ---- 工程 / 页面 ----
    void onFileTypeChanged();
    void closeCurrentProject();
    void refreshRecentProjectsMenu();
    void openExternalFile(const QString &path, const QString &name);

    // ---- SCD 导入 ----
    void onScdImportFinished(bool ok, const QString &err,
                             const QString &filePath,
                             QProgressDialog *progress, QThread *thread);
    void cleanupScdImport();
    QVector<IEDInfo> loadIedList();

    // ---- 文件校验 & 一致性校验 ----
    void refreshDataVerifyTable();
    void refreshDataVerifyTable(const QVector<MasterPointRecord> &masterPts,
                                const QVector<RcdPointRecord> &rcdPts,
                                const QVector<ScdPointRecord> &scdPts);
    void slot_vertifyfile();
    void applyFilter();
    void updateCoherenceStats();
    void updateOverviewUI();
    void updateOverviewTop();
    void resetValidationState();

    // ---- 通道配置 存储/加载 ----
    QButtonGroup *setupChannelGroup(const QString &radioPrefix, int *currentIndex);
    void saveCurrentChannel104Config(int projectId, int channelIndex);
    void loadChannel104ConfigToUI(int projectId, int channelIndex);
    void saveCurrentChannelBackendConfig(int projectId, int channelIndex);
    void loadChannelBackendConfigToUI(int projectId, int channelIndex);
    void saveCurrentChannel61850Config(int projectId, int channelIndex);
    void loadChannel61850ConfigToUI(int projectId, int channelIndex);
    void loadProtocol61850ConfigToUI(int projectId);
    QString saveSection104(int projectId);
    QString saveSection61850(int projectId);
    QString saveSectionBackend(int projectId);
    bool validateNotEmpty(QLineEdit *le, const QString &label);
    void selectNetcard(QComboBox *cmb, const QString &netcard);

    // ---- 网络配置（抽取 slot_set_*_net 公共逻辑） ----
    struct NetConfigArgs {
        QComboBox   *netcardCmb;
        QLineEdit   *ipLe;
        QLineEdit   *maskLe;
        QLineEdit   *gatewayLe;
        QString      label;          // 用于错误提示，如 "后台本机"
        QString      tmpFilePrefix;  // 如 "pmg_net104"
        QString      pkexecArg;      // 如 "--apply-net-104"
        QString      tag;            // 对话框标题，如 "设置网络"
        std::function<void(const QString &netcard)> onSuccess;
        std::function<void(const QString &status)> onStatusUpdate;
        bool *connectedFlag;
        // 61850 扩展
        std::function<void(QJsonObject&)> extraJson;   // pkexec JSON 附加字段
        std::function<void()> onAfterSuccess;           // 设置成功后的附加操作
        int pollTimeoutMs = 15000;
    };
    // 61850 A/B 网各自的网卡与本机网络配置槽位
    struct NetConfigPair {
        QString netcard;
        QString ip;
        QString mask;
        QString gateway;
    };
    void applyNetConfig(const NetConfigArgs &args);
    // 61850 A/B 网配置 读取/应用/切换/刷新
    void captureNet61850Fields(NetConfigPair &slot);
    void applyNet61850Fields(const NetConfigPair &slot);
    void switchNet61850Network(bool toB);
    void refreshIedIpColumn();
    // 各通道本机网络配置是否已有数据
    bool has104LocalNetData() const;
    bool hasBackendLocalNetData() const;
    bool has61850LocalNetData() const;
    // 网卡切换公共处理：无本机配置时自动回填，并刷新连接状态
    void handleNetcardChanged(const QString &netcard, bool hasLocalNetData,
                              QLineEdit *ipLe, QLineEdit *maskLe, QLineEdit *gwLe,
                              bool *connectedFlag, QLabel *statusLabel);

    // ---- A/B 网模拟（页面4）已拆分至 Simu104Controller / Simu61850Controller ----

    // ====================================================================
    //  私有槽函数
    // ====================================================================
private slots:
    // ---- 页面 2：校核 ----
    void slot_dataverify();
    void slot_verifyCoherence();

    // ---- 页面 3：通道建立 ----
    void slot_104_netcard_changed(const QString &netcard);
    void slot_backend_netcard_changed(const QString &netcard);
    void slot_61850_netcard_changed(const QString &netcard);
    void refreshNetworkStatusWidget(const QString &netcard, bool *connectedFlag, QLabel *statusLabel);
    void slot_swapIedAbIp();
    void slot_copyIedTable();
    void slot_test_104_connection();
    void slot_test_61850_connection(); 
    void slot_test_backend_connection();
    void slot_set_104_net();
    void slot_set_backend_net();
    void slot_set_61850_net();
    // 61850 专有
    void onTest61850Connected();
    void onTest61850Error(QAbstractSocket::SocketError error);
    void onTest61850Timeout();
    void onTest61850ReadyRead();
    // 通用连接测试辅助
    void onTestConnected(QPushButton *btn, QTcpSocket *socket,
                         QLineEdit *ipLe, QLineEdit *portLe,
                         bool *testPassed, bool *connected,
                         QLabel *statusLabel, QTimer *timer,
                         const QString &name);
    void onTestError(QTimer *timer, QPushButton *btn,
                     bool *testPassed, bool *connected,
                     QLabel *statusLabel, QTcpSocket *socket,
                     const QString &name);
    void onTestTimeout(QTcpSocket *socket, QPushButton *btn,
                       bool *testPassed, bool *connected,
                       QLabel *statusLabel, const QString &name);
    // 通道切换
    void switchChannel(int id, int *currentIndex, QTcpSocket *socket,
                       bool *connected, QLabel *statusLabel,
                       std::function<void(int,int)> saveFn,
                       std::function<void(int,int)> loadFn,
                       std::function<void()> clearFn,
                       QTimer *testTimer, bool *testPassed, QPushButton *testBtn);
    // 通用状态/连接辅助
    void updateConnStatus(QLabel *label, const QString &status);
    void fillNetcardInfo(const QString &netcard, QLineEdit *ipLe, QLineEdit *maskLe, QLineEdit *gwLe);
    bool startConnectionTest(QLineEdit *ipLe, QLineEdit *portLe, int timeoutMs,
                             QPushButton *btn, QTcpSocket *socket, QTimer *timer,
                             bool *testPassedFlag, QLabel *statusLabel,
                             const QString &title, bool *extraFlag = nullptr);
    QStringList collectCheckedIedIPs();
    // 项目管理
    void slot_openUserManager();
    void slot_openProjectManager();

    // ---- 页面4 A/B 网模拟槽已拆分至 Simu104Controller / Simu61850Controller ----

    // ====================================================================
    //  成员变量
    // ====================================================================
private:
    Ui::MainWindow *ui;
    static MainWindow *mainwindow_pointer;

    // ---- 工程状态 ----
    QString m_currentProjectDir;
    int m_currentProjectId = 0;

    // ---- 导入的文件路径 ----
    QString m_selected_SCDFile;
    QString m_selected_CIMEFile;
    QString m_selected_ExcelFile;
    QString m_selected_RCDFile;

    // ---- SCD 导入暂存 ----
    QList<QStandardItem*> m_importedIedItems;
    QVector<IEDInfo> m_parsedIedData;
    QString m_importedSubstationDesc;
    QStringList m_importedManufacturers;
    QVector<ScdValidationItem> m_importedValidationItems;
    bool m_scdImportInProgress = false;

    // ---- 最近工程菜单 ----
    QMenu *m_recentMenu = nullptr;

    // ---- 校验缓存 ----
    ValidateResult m_lastValidateResult;
    QMap<QString, QVector<ValidateItem>> m_categorizedResults;
    QSet<QString> m_validatedCategories;
    int m_coherencePassCount = 0;
    int m_coherenceFailCount = 0;
    int m_coherenceSuspectCount = 0;
    int m_coherenceDiffCount = 0;

    // ---- 通道建立页 ----
    int m_currentChannelIndex = 0;
    int m_currentBackendChannelIndex = 0;
    int m_current61850ChannelIndex = 0;
    // 61850 协议级配置（供高级配置弹窗/保存使用）
    QString m_61850Version = "Edition 2";
    int m_61850MmsPort = 102;
    bool m_61850GooseEnabled = true;
    bool m_61850SvEnabled = true;
    // 61850 A/B 网网络槽位（切换时保存/恢复）
    NetConfigPair m_61850NetA;
    NetConfigPair m_61850NetB;
    // 104 连接测试
    QTcpSocket *m_testSocket = nullptr;
    QTimer *m_testTimeoutTimer = nullptr;
    bool m_104Connected = false;
    bool m_104TestPassed = false;
    // 后台连接测试
    QTcpSocket *m_backendTestSocket = nullptr;
    QTimer *m_backendTestTimer = nullptr;
    bool m_backendConnected = false;
    bool m_backendTestPassed = false;
    // 61850 连接测试
    QTcpSocket *m_61850TestSocket = nullptr;
    QTimer *m_61850TestTimer = nullptr;
    bool m_61850Connected = false;
    bool m_61850TestPassed = false;
    bool m_61850TestMmsSent = false;

    // ---- A/B 网模拟控制器（页面4） ----
    Simu104Controller *m_simu104Ctrl = nullptr;
    Simu61850Controller *m_simu61850Ctrl = nullptr;
};
