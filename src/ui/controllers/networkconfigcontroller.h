#pragma once

#include <QObject>
#include <QString>
#include <QAbstractSocket>
#include <functional>
#include <memory>

class QTcpSocket;
class QTimer;
class QLabel;
class QComboBox;
class QLineEdit;
class QPushButton;
class QToolButton;
class QJsonObject;
class QWidget;
class Iec61850NetworkConfigWidget;
class Iec61850ReceiverConfigWidget;
class ReceiverNetworkApplyController;

/// 网络配置控制器所需的最小页面控件集合。
struct NetworkConfigView
{
    QPushButton *btn_conntest_104 = nullptr;
    QPushButton *btn_netconfig_104 = nullptr;
    QToolButton *btn_refresh_104_netcards = nullptr;
    QToolButton *btn_dhcp_104_netcard = nullptr;
    QComboBox *cmb_104_netcard = nullptr;
    QLabel *lbl_connstatus_104 = nullptr;
    QLabel *lbl_connstatus_61850 = nullptr;
    QLineEdit *le_104_asdu = nullptr;
    QLineEdit *le_104_gateway = nullptr;
    QLineEdit *le_104_ip = nullptr;
    QLineEdit *le_104_mask = nullptr;
    QLineEdit *le_104_remote_ip = nullptr;
    QLineEdit *le_104_remote_port = nullptr;
    QLineEdit *le_104_timeout = nullptr;
    Iec61850NetworkConfigWidget *w_61850_network_config = nullptr;
    Iec61850ReceiverConfigWidget *w_61850_receiver_config = nullptr;
};

/// 61850 A/B 网各自的网卡与本机网络配置槽位
struct NetConfigPair
{
    QString netcard;
    QString ip;
    QString mask;
    QString gateway;
};

/// 网络配置控制器（网络设置页）
///
/// 职责：网卡联动与自动回填、104 连接测试、pkexec 提权设置网络、
///       61850 A/B 网切换、IED 表展示。测试 socket/定时器与连接状态由本类持有。
class NetworkConfigController : public QObject
{
public:
    explicit NetworkConfigController(const NetworkConfigView &view, QWidget *window);
    ~NetworkConfigController() override;

    /// 创建测试 socket/定时器并绑定网络设置页相关信号（initChannelConfigPage 调用）
    void init();

    // ---- 网卡辅助 ----
    /// 选择指定网卡；保存的网卡不存在时清空选择并返回 false，禁止把旧地址
    /// 静默关联到当前机器的其他网卡。
    bool selectNetcard(QComboBox *cmb, const QString &netcard);

    /// 将所选网卡的真实 IP/掩码/网关回填到输入框
    void fillNetcardInfo(const QString &netcard, QLineEdit *ipLe,
                         QLineEdit *maskLe, QLineEdit *gwLe);
    /// 读取网卡当前网络字段，供复合网络控件整体回填。
    NetConfigPair netcardConfig(const QString &netcard) const;

    /// 当前 IEC 104 本机网络配置是否已有数据。
    bool has104LocalNetData() const;

    /// 61850 本机网络配置（A/B 网任一侧有数据即视为已配置）
    bool has61850LocalNetData() const;

    /// 最近一次 IEC 104 连接测试是否成功；修改配置后自动失效。
    bool is104TestPassed() const { return m_104TestPassed && m_104Connected; }

    /// 刷新指定通道（0=104，2=61850）的连接状态标签
    void refreshChannelStatus(int channel, const QString &netcard);

    /// 更新指定通道（0=104，2=61850）的状态标签
    void updateChannelConnStatus(int channel, const QString &status);

    /// 复位通道的连接测试状态与标签（关闭/切换工程时调用）
    void resetChannelStates();

    // ---- 网络应用（替代原 slot_set_*_net）----
    /// 保存并应用 104 本机网络；网络确认生效后再执行完成回调。
    void applyNetConfig104(const std::function<void()> &onApplied = {});
    bool isReceiverNetworkBusy() const;
    void setChannelActive(int channel, bool active);
    void applyReceiverNetwork(bool startServer, bool restoreOnly,
        const std::function<void(bool, qintptr, const QString &)> &completion);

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

private:
    Iec61850NetworkConfigWidget *network61850Widget() const;
    void restoreDhcp(const QString &netcard);
    void updateDhcpButtons();
    bool m_channel104Active = false;
    bool m_channel61850Active = false;

    // ---- 网卡联动（网卡下拉变化）----
    void on104NetcardChanged(const QString &netcard);
    void on61850NetcardChanged(const QString &netcard);
    /// 重新枚举 104 网卡；保留当前选择及用户填写的网络参数。
    void refresh104NetworkCards();
    /// 按当前主题为 104 网卡刷新按钮着色。
    void refresh104NetworkCardsButtonIcon();

    // ---- 连接测试入口 ----
    void test104Connection();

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
        QString      netcard;
        QString      ip;
        QString      mask;
        QString      gateway;
        QString      label;          // 用于错误提示，如 "后台本机"
        QString      tmpFilePrefix;  // 如 "pmg_net104"
        QString      pkexecArg;      // 如 "--apply-net-104"
        QString      tag;            // 对话框标题，如 "设置网络"
        std::function<void(const QString &netcard)> onSuccess;
        std::function<void(const QString &status)> onStatusUpdate;
        bool *connectedFlag;
        std::function<void()> onApplied; // 网络已确认生效后的业务回调
    };

    /// 校验输入并通过 pkexec 提权（或 root 直接）设置网卡 IP
    void applyNetConfig(const NetConfigArgs &args);
    /// 用户切换网卡后的公共处理：始终读取所选网卡的真实配置并刷新状态。
    /// 工程载入使用 selectNetcard 阻断信号，因此不会覆盖已保存配置。
    void handleNetcardChanged(const QString &netcard,
                              QLineEdit *ipLe, QLineEdit *maskLe, QLineEdit *gwLe,
                              bool *connectedFlag, QLabel *statusLabel);

    /// 发起一次 TCP 连接测试
    bool startConnectionTest(QLineEdit *ipLe, QLineEdit *portLe, int timeoutMs,
                             QPushButton *btn, QTcpSocket *socket, QTimer *timer,
                             bool *testPassedFlag, QLabel *statusLabel,
                             const QString &title, bool *extraFlag = nullptr,
                             const QString &localIp = {});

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

    void updateConnStatus(QLabel *label, const QString &status);
    void updateApplyButtonStates();
    NetworkConfigView m_view;
    QWidget *m_window;
    std::unique_ptr<ReceiverNetworkApplyController> m_receiverNetworkApplyController;

    // ---- 104 连接测试 ----
    QTcpSocket *m_testSocket = nullptr;
    QTimer *m_testTimeoutTimer = nullptr;
    bool m_104Connected = false;
    bool m_104TestPassed = false;

    // ---- 61850 A/B 网槽位（切换时保存/恢复）----
    NetConfigPair m_61850NetA;
    NetConfigPair m_61850NetB;
};
