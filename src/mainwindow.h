#pragma once

#include <QWidget>
#include <QSet>
#include <QMenu>
#include <QTcpSocket>


QT_BEGIN_NAMESPACE
namespace Ui { class MainWindow; }
QT_END_NAMESPACE

// 前向声明
class QEvent;
class QGraphicsScene;
class QGraphicsSvgItem;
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
class QTreeWidgetItem;
class Simu104FilterProxy;
class Simu61850FilterProxy;

// 项目内头文件
#include "parser/scdparser.h"
#include "dbmanager.h"
#include "validate/validate_types.h"
#include "models/simu104_model.h"
#include "models/simu61850_model.h"
#include "models/simu61850_filter_proxy.h"
#include "iec104/iec104client.h"
#include "iec61850/iec61850server.h"

struct OsInfo {
    QString id;
    QString versionId;
    QString name;
};

// 61850 A/B 网各自的本机网卡与本机 IP 配置（工程级，跨通道共享）
struct NetConfigPair {
    QString netcard;
    QString ip;
    QString mask;
    QString gateway;
};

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
    void applyNetConfig(const NetConfigArgs &args);

    // ---- A网模拟 (104 主站) ----
    void updateSimu104IpLabels();
    void updateSimu61850IpLabels();
    void updateSimu104ConnStatus(Iec104Client::ConnState state);
    void loadSimu104Events(const QString &event);

    // ---- B网模拟 (61850 Server) ----
    void connectSimu61850Signals();
    void updateSimu61850StatusBar();
    void updateSimu61850StatsBar();
    void loadSimu61850Events(const QString &event);
    void populateIedTree();

    // ====================================================================
    //  私有槽函数
    // ====================================================================
private slots:
    // ---- 页面 2：校核 ----
    void slot_dataverify();
    void slot_verifyCoherence();

    // ---- 页面 3：通道建立 ----
    // ---- 页面 3：通道建立 ----
    void slot_104_netcard_changed(const QString &netcard);
    void slot_backend_netcard_changed(const QString &netcard);
    void slot_61850_netcard_changed(const QString &netcard);
    void refreshNetworkStatusWidget(const QString &netcard, bool *connectedFlag, QLabel *statusLabel);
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
                       std::function<void()> clearFn = nullptr,
                       QTimer *testTimer = nullptr,
                       bool *testPassed = nullptr,
                       QPushButton *testBtn = nullptr);
    // 通用状态/连接辅助
    void updateConnStatus(QLabel *label, const QString &status);
    void fillNetcardInfo(const QString &netcard, QLineEdit *ipLe, QLineEdit *maskLe, QLineEdit *gwLe);
    // 判断当前通道本机网络配置是否已有数据（网卡联动时决定是否自动回填所选网卡真实参数）
    bool has104LocalNetData() const;
    bool hasBackendLocalNetData() const;
    bool has61850LocalNetData() const;
    bool startConnectionTest(QLineEdit *ipLe, QLineEdit *portLe, int timeoutMs,
                             QPushButton *btn, QTcpSocket *socket, QTimer *timer,
                             bool *testPassedFlag, QLabel *statusLabel,
                             const QString &title, bool *extraFlag = nullptr);
    QStringList collectCheckedIedIPs();
    // A/B 网切换：刷新 IED 表 IP 列
    void refreshIedIpColumn();
    // 61850 A/B 网本机网卡配置 存取
    void captureNet61850Fields(NetConfigPair &slot);
    void applyNet61850Fields(const NetConfigPair &slot);
    void switchNet61850Network(bool toB);
    // IED 表格右键菜单
    void slot_swapIedAbIp();
    void slot_copyIedTable();
    // 项目管理
    void slot_openUserManager();
    void slot_openProjectManager();

    // ---- 页面 4：A网模拟 (104 主站) ----
    void onSimu104Connect();
    void onSimu104Disconnect();
    void onSimu104Reconnect();
    void onSimu104GI();
    void onSimu104TimeSync();
    void onSimu104TestFrame();
    void onSimu104LinkReset();
    void onSimu104TableDoubleClicked(const QModelIndex &index);
    void onSimu104ClientEvent(const QString &event);
    void onSimu104ClientStateChanged(Iec104Client::ConnState state);
    void onSimu104YXReceived(quint16 ioa, bool value, quint8 quality);
    void onSimu104YCReceived(quint16 ioa, float value, quint8 quality);
    void onSimu104FilterChanged();
    void onSimu104RCPreset();
    void onSimu104RCExec();
    void onSimu104YTPreset();
    void onSimu104YTExec();

    // ---- 页面 4：B网模拟 (61850 Server) ----
    void onSimu61850Start();
    void onSimu61850Stop();
    void onSimu61850ReloadSCD();
    void onSimu61850TableDoubleClicked(const QModelIndex &index);
    void onSimu61850TableContextMenu(const QPoint &pos);
    void onSimu61850FilterChanged();
    void onSimu61850IedClicked(const QModelIndex &index);
    void onSimu61850ServerStateChanged(Iec61850Server::ServerState state);
    void onSimu61850ClientConnected(const QString &ip);
    void onSimu61850ClientDisconnected(const QString &ip);
    void onSimu61850ReportSent(const QString &ied, const QString &ref);
    void onSimu61850PointChanged(const QString &ied, const QString &ref,
                                  const QVariant &value, quint8 quality);
    void onSimu61850AutoStart();
    void onSimu61850AutoStop();
    void onSimu61850AutoTick();
    void onSimu61850ResetAllYX();
    void onSimu61850ResetAllValues();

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
    // 61850 A/B 网各自的本机网卡与本机 IP（内存槽位，随 A/B 切换交换）
    NetConfigPair m_61850NetA;
    NetConfigPair m_61850NetB;
    // 61850 协议配置（由高级配置弹窗维护）
    QString m_61850Version = "Edition 2";
    int m_61850MmsPort = 102;
    bool m_61850GooseEnabled = true;
    bool m_61850SvEnabled = true;

    // ---- A网模拟 (104 主站) ----
    Iec104Client *m_104Client = nullptr;
    Simu104Model *m_simu104Model = nullptr;
    Simu104FilterProxy *m_simu104Proxy = nullptr;

    // ---- B网模拟 (61850 Server) ----
    Iec61850Server *m_61850Server = nullptr;
    Simu61850Model *m_simu61850Model = nullptr;
    Simu61850FilterProxy *m_simu61850Proxy = nullptr;
    QTimer *m_61850AutoTimer = nullptr;
    int m_61850AutoRow = -1;
    int m_61850AutoTick = 0;
    double m_61850AutoStep = 1.0;
    double m_61850AutoMin = 0.0;
    double m_61850AutoMax = 300.0;
    QStandardItemModel *m_61850IedModel = nullptr;
};
