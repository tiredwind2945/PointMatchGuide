#pragma once

#include <QObject>
#include <QString>
#include <functional>
#include <memory>
#include <array>

class QLabel;
class QLineEdit;
class QPushButton;
class QWidget;
class Iec61850NetworkConfigWidget;
class Iec61850ReceiverConfigWidget;
class ReceiverNetworkApplyController;

/// 网络配置控制器所需的最小页面控件集合。
struct NetworkConfigView
{
    QPushButton *btn_netconfig_104 = nullptr;
    QLabel *lbl_connstatus_104 = nullptr;
    QLabel *lbl_connstatus_61850 = nullptr;
    QLabel *lbl_networkoperation_61850 = nullptr;
    std::array<QLineEdit *, 4> channelAddresses{};
    QLineEdit *le_104_asdu = nullptr;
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
/// 职责：104 连接操作状态、61850 网卡联动与自动回填、
///       61850 A/B 网切换、IED 表展示。网络操作状态由本类展示。
class NetworkConfigController : public QObject
{
public:
    explicit NetworkConfigController(const NetworkConfigView &view, QWidget *window);
    ~NetworkConfigController() override;

    /// 绑定网络设置页相关信号（initChannelConfigPage 调用）
    void init();

    // ---- 网卡辅助 ----
    /// 读取网卡当前网络字段，供复合网络控件整体回填。
    NetConfigPair netcardConfig(const QString &netcard) const;

    /// 61850 本机网络配置（A/B 网任一侧有数据即视为已配置）
    bool has61850LocalNetData() const;

    /// 更新指定通道（0=104，2=61850）的状态标签
    void updateChannelConnStatus(int channel, const QString &status);

    /// 复位通道状态标签（关闭/切换工程时调用）
    void resetChannelStates();

    // ---- 网络应用（替代原 slot_set_*_net）----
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
    void on61850NetcardChanged(const QString &netcard);
    void refresh61850NetworkOverview();
    // ---- 61850 A/B 网切换（保存原网络、载入目标网络、刷新 IED 表）----
    void switchNet61850Network(bool toB);

    // ---- 槽位级存取（内部使用）----
    void captureNet61850Fields(NetConfigPair &slot);
    void applyNet61850Fields(const NetConfigPair &slot);

    void updateConnStatus(QLabel *label, const QString &status);
    void updateApplyButtonStates();
    NetworkConfigView m_view;
    QWidget *m_window;
    std::unique_ptr<ReceiverNetworkApplyController> m_receiverNetworkApplyController;

    // ---- 61850 A/B 网槽位（切换时保存/恢复）----
    NetConfigPair m_61850NetA;
    NetConfigPair m_61850NetB;
};
