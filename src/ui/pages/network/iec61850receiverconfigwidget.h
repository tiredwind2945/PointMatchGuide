#pragma once

#include "platform/network/common/iec61850receiverconfig.h"
#include "platform/network/common/iec61850timesyncconfig.h"
#include <QWidget>
#include <memory>

namespace Ui { class Iec61850ReceiverConfigWidget; }

// 页面编辑器只操作方案值对象；保存和应用由主页面统一启动入口处理。
class Iec61850ReceiverConfigWidget : public QWidget
{
    Q_OBJECT
public:
    explicit Iec61850ReceiverConfigWidget(QWidget *parent = nullptr);
    ~Iec61850ReceiverConfigWidget() override;
    void setChannelPageLayout(QWidget *timeSyncHost);
    Iec61850ReceiverConfig configuration() const;
    void setConfiguration(const Iec61850ReceiverConfig &config);
    Iec61850TimeSyncConfig timeSyncConfiguration() const;
    void setTimeSyncConfiguration(const Iec61850TimeSyncConfig &config);
    void setInterfaces(const QStringList &interfaces);
    /// 兼容入口：更新当前正在编辑的一侧承载网卡。
    void setCarrierInterface(const QString &interfaceName);
    /// 左侧 A/B 网络是承载网卡的唯一来源；右侧只显示，不反向修改左侧。
    void setNetworkContext(bool useB, bool dualNetwork,
                           const QString &carrierA, const QString &carrierB);
    bool dualNetworkEnabled() const { return m_dualNetworkEnabled; }
    bool useBNetwork() const { return m_useBNetwork; }
    void setReceiverStatus(int row, const QString &status);
    /// 显示首次及运行期间的对时结果；配置错误与接收方通信状态各自独立。
    void setTimeSyncStatus(const QString &status, bool error = false);
    QString validateConfiguration();
signals:
    void configurationChanged();
protected:
    void changeEvent(QEvent *event) override;
private:
    void rebuildReceiverCards();
    QWidget *m_cards = nullptr;
    bool m_channelPageLayout = false;
    void appendReceiver(const Iec61850ReceiverEntry &receiver);
    void refreshMode();
    void refreshTimeSyncControls();
    void edited();
    void timeSyncEdited();
    std::unique_ptr<Ui::Iec61850ReceiverConfigWidget> m_ui;
    QStringList m_interfaces;
    QString m_carrierInterfaceA;
    QString m_carrierInterfaceB;
    QString m_timeSyncInterfaceDraft;
    bool m_useBNetwork = false;
    bool m_dualNetworkEnabled = false;
    bool m_loading = false;
};
