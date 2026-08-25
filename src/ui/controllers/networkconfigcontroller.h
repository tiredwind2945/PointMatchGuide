#pragma once

#include <QObject>
#include <QString>
#include <QAbstractSocket>
#include <functional>

QT_BEGIN_NAMESPACE
namespace Ui { class MainWindow; }
QT_END_NAMESPACE

class QTcpSocket;
class QTimer;
class QLabel;
class QComboBox;
class QLineEdit;
class QPushButton;
class QJsonObject;
class QProcess;
class MainWindow;

/// 61850 A/B 网各自的网卡与本机网络配置槽位
struct NetConfigPair
{
    QString netcard;
    QString ip;
    QString mask;
    QString gateway;
};

/// 网络配置控制器（通道配置页 网络部分）
///
/// 职责：网卡联动与自动回填、连接测试（104/61850/后台）、pkexec 提权设置网络、
///       61850 A/B 网切换、IED 表展示。测试 socket/定时器与连接状态由本类持有。
class NetworkConfigController : public QObject
{
public:
    explicit NetworkConfigController(Ui::MainWindow *ui, MainWindow *window);

    /// 创建测试 socket/定时器并绑定通道配置页 网络相关信号（initChannelConfigPage 调用）
    void init();

    // ---- 网卡辅助 ----
    /// 在下拉框中选择指定网卡；网卡不存在时仅记录日志并回退到当前项（不弹窗打断启动）
    void selectNetcard(QComboBox *cmb, const QString &netcard);

    /// 将所选网卡的真实 IP/掩码/网关回填到输入框
    void fillNetcardInfo(const QString &netcard, QLineEdit *ipLe,
                         QLineEdit *maskLe, QLineEdit *gwLe);

    /// 当前 104 通道本机网络配置是否已有数据
    bool has104LocalNetData() const;

    /// 当前后台通道本机网络配置是否已有数据
    bool hasBackendLocalNetData() const;

    /// 61850 本机网络配置（A/B 网任一侧有数据即视为已配置）
    bool has61850LocalNetData() const;

    /// 后台通道当前是否已连接（供通道配置回填判断）
    bool backendConnected() const { return m_backendConnected; }

    /// 61850 通道当前是否已连接（供通道配置回填判断）
    bool is61850Connected() const { return m_61850Connected; }

    /// 当前通道最近一次连接测试是否成功；切换通道或修改配置后自动失效。
    bool is104TestPassed() const { return m_104TestPassed && m_104Connected; }
    bool is61850TestPassed() const { return m_61850TestPassed && m_61850Connected; }

    /// 刷新指定通道（0=104 1=后台 2=61850）的连接状态标签
    void refreshChannelStatus(int channel, const QString &netcard);

    /// 更新指定通道（0=104 1=后台 2=61850）的状态标签
    void updateChannelConnStatus(int channel, const QString &status);

    /// 复位三个通道的连接测试状态与标签（关闭/切换工程时调用）
    void resetChannelStates();

    // ---- 通道切换（内部使用各自的 socket/定时器/状态）----
    void switchChannel104(int id, int *currentIndex,
                          const std::function<void(int,int)> &saveFn,
                          const std::function<void(int,int)> &loadFn,
                          const std::function<void()> &clearFn);
    void switchChannelBackend(int id, int *currentIndex,
                              const std::function<void(int,int)> &saveFn,
                              const std::function<void(int,int)> &loadFn,
                              const std::function<void()> &clearFn);
    void switchChannel61850(int id, int *currentIndex,
                            const std::function<void(int,int)> &saveFn,
                            const std::function<void(int,int)> &loadFn,
                            const std::function<void()> &clearFn);

    // ---- 网络应用（替代原 slot_set_*_net）----
    /// 保存并应用 104 本机网络；网络确认生效后再执行完成回调。
    void applyNetConfig104(const std::function<void()> &onApplied = {});
    void applyNetConfigBackend();
    /// 保存并应用 61850 本机网络；网络确认生效后再执行完成回调。
    /// 配置成功后回传预绑定的监听句柄；-1 表示端口无需预提权。
    void applyNetConfig61850(const std::function<void(qintptr)> &onApplied = {});

    // ---- 61850 A/B 网 ----
    void setNetSlots(const NetConfigPair &a, const NetConfigPair &b);
    NetConfigPair netSlotA() const { return m_61850NetA; }
    NetConfigPair netSlotB() const { return m_61850NetB; }

    /// 读取界面上的网卡与本机字段到当前网络槽位（isB=true 存 B 网）
    void captureNetSlotFromUi(bool isB);

    /// 把指定网络槽位的配置应用到界面（useB=true 应用 B 网）
    void applyNetSlotToUi(bool useB);

    /// 按当前选中的 A/B 网刷新 IED 表 IP 列并过滤行
    void refreshIedIpColumn();

    /// 互换全部 IED 的 A/B 网 IP（右键菜单）
    void swapIedAbIp();

    /// 复制当前可见 IED 的名称与 IP 地址到剪贴板（右键菜单）
    void copyIedTable();

    /// 全选/全不选 IED 表勾选列（跨 A/B 网共享属性，作用于全部行，含被过滤隐藏的行）
    void setAllIedChecked(bool checked);

private:
    // ---- 网卡联动（网卡下拉变化）----
    void on104NetcardChanged(const QString &netcard);
    void onBackendNetcardChanged(const QString &netcard);
    void on61850NetcardChanged(const QString &netcard);

    /// 按当前网卡数量刷新 B 网入口可用状态（启动与网卡变化时调用）
    void updateBnetEnablement();

    // ---- 连接测试入口 ----
    void test104Connection();
    void test61850Connection();
    void testBackendConnection();

    // ---- 61850 A/B 网切换（保存原网络、载入目标网络、刷新 IED 表）----
    void switchNet61850Network(bool toB);

    // ---- 槽位级存取（内部使用）----
    void captureNet61850Fields(NetConfigPair &slot);
    void applyNet61850Fields(const NetConfigPair &slot);

    /// 刷新指定网卡的连接状态标签
    void refreshNetworkStatusWidget(const QString &netcard, bool *connectedFlag,
                                    QLabel *statusLabel);

    /// 网络配置参数（pkexec 提权设置网络共用逻辑）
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
        std::function<void()> onApplied;                // 网络已确认生效后的业务回调
    };

    /// 校验输入并通过 pkexec 提权（或 root 直接）设置网卡 IP
    void applyNetConfig(const NetConfigArgs &args);

    /// 用户切换网卡后的公共处理：始终读取所选网卡的真实配置并刷新状态。
    /// 工程/通道载入使用 selectNetcard 阻断信号，因此不会覆盖已保存配置。
    void handleNetcardChanged(const QString &netcard,
                              QLineEdit *ipLe, QLineEdit *maskLe, QLineEdit *gwLe,
                              bool *connectedFlag, QLabel *statusLabel);

    /// 发起一次 TCP 连接测试
    bool startConnectionTest(QLineEdit *ipLe, QLineEdit *portLe, int timeoutMs,
                             QPushButton *btn, QTcpSocket *socket, QTimer *timer,
                             bool *testPassedFlag, QLabel *statusLabel,
                             const QString &title, bool *extraFlag = nullptr);

    /// 通用通道切换：中止测试、保存旧通道、载入新通道
    void switchChannel(int id, int *currentIndex, QTcpSocket *socket,
                       bool *connected, QLabel *statusLabel,
                       std::function<void(int,int)> saveFn,
                       std::function<void(int,int)> loadFn,
                       std::function<void()> clearFn,
                       QTimer *testTimer, bool *testPassed, QPushButton *testBtn);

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

    // 61850 远动 IP Ping 测试
    void finish61850Ping(bool passed, const QString &detail = {});
    void cancel61850Ping();

    void updateConnStatus(QLabel *label, const QString &status);
    void updateApplyButtonStates();
    QStringList collectCheckedIedIPs();

    Ui::MainWindow *ui;
    MainWindow *m_window;

    // ---- 104 连接测试 ----
    QTcpSocket *m_testSocket = nullptr;
    QTimer *m_testTimeoutTimer = nullptr;
    bool m_104Connected = false;
    bool m_104TestPassed = false;

    // ---- 后台连接测试 ----
    QTcpSocket *m_backendTestSocket = nullptr;
    QTimer *m_backendTestTimer = nullptr;
    bool m_backendConnected = false;
    bool m_backendTestPassed = false;

    // ---- 61850 连接测试 ----
    QProcess *m_61850PingProcess = nullptr;
    QTimer *m_61850TestTimer = nullptr;
    bool m_61850Connected = false;
    bool m_61850TestPassed = false;
    bool m_61850PingTimedOut = false;

    // ---- 61850 A/B 网槽位（切换时保存/恢复）----
    NetConfigPair m_61850NetA;
    NetConfigPair m_61850NetB;
};
