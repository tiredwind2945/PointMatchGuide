#pragma once

#include <QObject>
#include <QString>

QT_BEGIN_NAMESPACE
namespace Ui { class MainWindow; }
QT_END_NAMESPACE

class QLineEdit;
class MainWindow;
class NetworkConfigController;

/// 通道配置控制器（通道配置页 通道部分）
///
/// 职责：104/后台/61850 通道配置的保存与回填、61850 协议级配置
///       （版本/MMS端口/GOOSE/SV）。网络相关操作委托 NetworkConfigController。
class ChannelConfigController : public QObject
{
public:
    explicit ChannelConfigController(Ui::MainWindow *ui, MainWindow *window,
                                     NetworkConfigController *network);

    void saveCurrentChannel104Config(int projectId, int channelIndex);
    void loadChannel104ConfigToUI(int projectId, int channelIndex);

    void saveCurrentChannelBackendConfig(int projectId, int channelIndex);
    void loadChannelBackendConfigToUI(int projectId, int channelIndex);


    /// 载入 61850 协议级配置（版本/端口/GOOSE/SV、A/B 网、SCD 文件、IED 表）
    void loadProtocol61850ConfigToUI(int projectId);

    /// 保存 104 通道配置；失败返回错误描述，成功返回空字符串
    QString saveSection104(int projectId, int channelIndex);

    /// 保存 61850 服务端网络和协议级配置；失败返回错误描述，成功返回空字符串
    QString saveSection61850(int projectId);

    /// 保存后台通道配置；失败返回错误描述，成功返回空字符串
    QString saveSectionBackend(int projectId, int channelIndex);

    // ---- 61850 协议级配置（高级配置弹窗读写）----
    QString protocolVersion() const { return m_61850Version; }
    void setProtocolVersion(const QString &v) { m_61850Version = v; }
    int mmsPort() const { return m_61850MmsPort; }
    void setMmsPort(int port) { m_61850MmsPort = port; }
    bool gooseEnabled() const { return m_61850GooseEnabled; }
    void setGooseEnabled(bool on) { m_61850GooseEnabled = on; }
    bool svEnabled() const { return m_61850SvEnabled; }
    void setSvEnabled(bool on) { m_61850SvEnabled = on; }
    QString remoteDeviceClientIp() const { return m_61850RemoteDeviceClientIp; }
    void setRemoteDeviceClientIp(const QString &ip) { m_61850RemoteDeviceClientIp = ip; }
    QString monitoringBackendClientIp() const { return m_61850MonitoringBackendClientIp; }
    void setMonitoringBackendClientIp(const QString &ip) { m_61850MonitoringBackendClientIp = ip; }
    bool requireDualClientReport() const { return m_61850RequireDualClientReport; }
    void setRequireDualClientReport(bool required) { m_61850RequireDualClientReport = required; }
    /// 持久化协议弹窗配置（版本/MMS端口/GOOSE/SV），失败返回错误描述，成功返回空字符串。
    /// 与 saveSection61850 的区别：只写协议级字段，不校验网卡网段、不触碰网络设置
    QString saveProtocol61850DialogSettings(int projectId);

private:
    /// 校验输入框非空且格式合法（hasAcceptableInput），不合法时标红并弹窗提示
    bool validateInput(QLineEdit *le, const QString &label);

    /// 静默校验（通道切换自动保存用）：字段为空或格式合法返回 true
    bool isValidInput(QLineEdit *le) const;

    Ui::MainWindow *ui;
    MainWindow *m_window;
    NetworkConfigController *m_network;

    // ---- 61850 协议级配置（供高级配置弹窗/保存使用）----
    QString m_61850Version = "Edition 1";
    int m_61850MmsPort = 102;
    bool m_61850GooseEnabled = false;
    bool m_61850SvEnabled = false;
    QString m_61850RemoteDeviceClientIp;
    QString m_61850MonitoringBackendClientIp;
    bool m_61850RequireDualClientReport = true;
};
