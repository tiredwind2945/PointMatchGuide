#pragma once

#include "core/iec61850receiverconfig.h"
#include <QWidget>
#include <memory>

namespace Ui { class Iec61850ReceiverConfigWidget; }

// 页面编辑器只操作方案值对象，不访问数据库或执行网络命令。
class Iec61850ReceiverConfigWidget : public QWidget
{
    Q_OBJECT
public:
    explicit Iec61850ReceiverConfigWidget(QWidget *parent = nullptr);
    ~Iec61850ReceiverConfigWidget() override;
    Iec61850ReceiverConfig configuration() const;
    void setConfiguration(const Iec61850ReceiverConfig &config);
    void setInterfaces(const QStringList &interfaces);
    /// 左侧 IED 网络是承载网卡的唯一来源；右侧只显示，不反向修改左侧。
    void setCarrierInterface(const QString &interfaceName);
    void setReceiverStatus(int row, const QString &status);
    QString validateConfiguration();
    void setApplyStatus(const QString &status);
signals:
    void saveRequested();
    void restoreRequested();
    void configurationChanged();
private:
    void appendReceiver(const Iec61850ReceiverEntry &receiver);
    void refreshMode();
    void edited();
    std::unique_ptr<Ui::Iec61850ReceiverConfigWidget> m_ui;
    QStringList m_interfaces;
    QString m_carrierInterface;
    bool m_loading = false;
};
