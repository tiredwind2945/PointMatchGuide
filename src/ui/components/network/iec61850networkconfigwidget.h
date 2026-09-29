#pragma once

#include <QWidget>
#include <QString>
#include <QStringList>
#include <QVector>
#include <memory>

#include "platform/network/common/iec61850networktypes.h"
#include "platform/network/common/iec61850networkvalidation.h"

namespace Ui { class Iec61850NetworkConfigWidget; }

/// 可复用的 IEC 61850 模拟装置网络设置控件。
///
/// 本控件只维护输入与展示状态，不访问数据库、不修改系统网卡，也不启动协议服务；
/// 主页面 Controller 和独立工具对话框分别负责业务编排。
class Iec61850NetworkConfigWidget : public QWidget
{
    Q_OBJECT
public:
    explicit Iec61850NetworkConfigWidget(QWidget *parent = nullptr);
    ~Iec61850NetworkConfigWidget() override;

    void setChannelPageLayout();
    void addProtocolSettingsControl(QWidget *control);
    void expandDetails();
    Iec61850NetworkSettings fields() const;
    void setFields(const Iec61850NetworkSettings &fields);
    void setNetworkCards(const QStringList &cards);
    /// 展示 Controller 提供的 A/B 草稿概览；当前编辑侧实时覆盖摘要，不改变配置。
    void setNetworkOverview(const Iec61850NetworkSettings &a,
                            const Iec61850NetworkSettings &b);
    /// 由使用方决定是否展示网关；独立网络工具默认保留，接收方方案不配置网关。
    void setGatewayVisible(bool visible);

    void setDhcpRestoreVisible(bool visible);
    void setDhcpRestoreEnabled(bool enabled);

    bool useBNetwork() const;
    void setUseBNetwork(bool useB);
    bool dualNetworkEnabled() const;
    void setDualNetworkEnabled(bool enabled);
    /// 主页面启用 IED 地址交换/复制菜单；独立弹窗只保留选择操作。
    void setIedAddressToolsEnabled(bool enabled);

    void setIedRows(const QVector<Iec61850IedAddressRow> &rows);
    QVector<Iec61850IedAddressRow> iedRows() const;
    QStringList selectedIedNames() const;
    /// 返回当前 A/B 网侧有地址且已勾选的 IED；搜索不改变单网服务范围。
    QStringList selectedVisibleIedNames() const;
    QStringList selectedVisibleIedIps() const;
    QString visibleIedAddressText() const;
    int visibleIedCount() const;

signals:
    /// 仅请求重新枚举；系统网卡查询由外部编排层执行。
    void refreshNetworkCardsRequested();
    void restoreDhcpRequested(const QString &netcard);
    /// 用户选择网卡的意图，外部可据此回填系统 IP；不由 setFields 触发。
    void networkCardChanged(const QString &netcard);
    /// 当前选择实际变化（包括配置回填、网卡刷新），仅用于同步展示。
    void networkCardSelectionChanged(const QString &netcard);
    void networkSideChanged(bool useB);
    void dualNetworkChanged(bool enabled);
    void swapIedAddressesRequested();
    void copyIedAddressesRequested();

private:
    /// 使用主题资源重绘刷新图标，使其颜色始终匹配当前主题。
    void refreshNetworkCardsButtonIcon();
    void selectNetworkCard(const QString &card);
    void refreshIedAddressColumn();
    void setAllIedsChecked(bool checked);
    void refreshNetworkOverview();
    /// 按双网开关刷新 B 网单选的可用状态；网卡完整性在保存/应用时校验。
    void applyBNetworkEnablement();

    std::unique_ptr<Ui::Iec61850NetworkConfigWidget> ui;
    QVector<Iec61850IedAddressRow> m_iedRows;
    bool m_channelPageLayout = false;
    bool m_iedAddressToolsEnabled = false;
    bool m_hasNetworkOverview = false;
    Iec61850NetworkSettings m_overviewA;
    Iec61850NetworkSettings m_overviewB;
};
