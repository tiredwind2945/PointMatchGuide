#pragma once

#include <QObject>
#include <QString>
#include <array>
class QCheckBox;

class QLabel;
class QToolButton;
class QComboBox;
class QLineEdit;
class QWidget;
class ProjectUiContext;
class NetworkConfigController;
class Iec61850NetworkConfigWidget;
class Iec61850ReceiverConfigWidget;

/// 通道配置控制器所需的最小页面控件集合。
struct ChannelConfigView
{
    QToolButton *btn_104_protocol_parameters = nullptr;
    QLabel *lbl_104_protocol_title = nullptr;
    QLabel *lbl_104_protocol_arrow = nullptr;
    QWidget *w_104_protocol_parameters = nullptr;
    std::array<QLineEdit *, 4> channelAddresses{};
    std::array<QCheckBox *, 4> channelEnabled{};
    QComboBox *cmb_104_active_channel = nullptr;
    QWidget *w_61850_timesync_host = nullptr;
    QWidget *protocolSettingsControl = nullptr;
    QComboBox *cmb_104_sco_format = nullptr;
    QLineEdit *le_104_asdu = nullptr;
    QLineEdit *le_104_remote_ip = nullptr;
    QLineEdit *le_104_remote_port = nullptr;
    QLineEdit *le_104_timeout = nullptr;
    Iec61850NetworkConfigWidget *w_61850_network_config = nullptr;
    Iec61850ReceiverConfigWidget *w_61850_receiver_config = nullptr;
};

/// 协议配置控制器（网络设置页的 IEC 104/61850 配置部分）
///
/// 职责：IEC 104/61850 配置的保存与回填、61850 协议级配置
///       （版本/MMS端口/GOOSE/SV）。网络相关操作委托 NetworkConfigController。
class ChannelConfigController : public QObject
{
public:
    explicit ChannelConfigController(const ChannelConfigView &view,
                                     QWidget *window,
                                     ProjectUiContext *projectContext,
                                     NetworkConfigController *network);

    void loadIec104ConfigToUi(int projectId);


    /// 载入 61850 协议级配置（版本/端口/GOOSE/SV、A/B 网、SCD 文件、IED 表）
    void loadProtocol61850ConfigToUI(int projectId);

    /// 保存 IEC 104 客户端配置；失败返回错误描述，成功返回空字符串。
    QString saveSection104(int projectId);

    /// 保存 61850 服务端网络和协议级配置；失败返回错误描述，成功返回空字符串
    QString saveSection61850(int projectId);

    /// 保存接入方案及接收方列表，不修改系统网络。
    /// 源 IP 只用于识别主动连入 Server 的角色，不作为访问控制。
    QString saveClientReceiverConfig(int projectId);
    /// 将接线方案与当前 IED 网络一次性保存；校验失败不写库。
    QString saveReceiverNetworkConfig(int projectId);

    // ---- 61850 协议级配置（高级配置弹窗读写）----
    QString protocolVersion() const { return m_61850Version; }
    void setProtocolVersion(const QString &v) { m_61850Version = v; }
    int mmsPort() const { return m_61850MmsPort; }
    void setMmsPort(int port) { m_61850MmsPort = port; }
    bool gooseEnabled() const { return m_61850GooseEnabled; }
    void setGooseEnabled(bool on) { m_61850GooseEnabled = on; }
    bool svEnabled() const { return m_61850SvEnabled; }
    void setSvEnabled(bool on) { m_61850SvEnabled = on; }
    /// 持久化协议弹窗配置（版本/MMS端口/GOOSE/SV），失败返回错误描述，成功返回空字符串。
    /// 与 saveSection61850 的区别：只写协议级字段，不校验网卡网段、不触碰网络设置
    QString saveProtocol61850DialogSettings(int projectId);

private:
    void refresh104ParameterSummary();

    /// 即时校验并更新错误提示，保存入口也调用该方法拦截非法值。
    QString refreshClientReceiverValidation();

    /// 校验输入框非空且格式合法（hasAcceptableInput），不合法时标红并弹窗提示
    bool validateInput(QLineEdit *le, const QString &label);

    ChannelConfigView m_view;
    QWidget *m_window;
    ProjectUiContext *m_projectContext;
    NetworkConfigController *m_network;

    // ---- 61850 协议级配置（供高级配置弹窗/保存使用）----
    QString m_61850Version = "Edition 1";
    int m_61850MmsPort = 102;
    bool m_61850GooseEnabled = false;
    bool m_61850SvEnabled = false;
    QString m_61850RemoteDeviceClientIp;
    QString m_61850MonitoringBackendClientIp;
    QString m_61850RemoteDeviceInterface;
    QString m_61850MonitoringBackendInterface;
    QString m_61850ReceiverNetworkJson;
};
