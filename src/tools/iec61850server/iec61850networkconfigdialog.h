#pragma once

#include <QDialog>
#include <QStringList>
#include <QVector>
#include <memory>

#include "ui/components/network/iec61850networkconfigwidget.h"

namespace Ui { class Iec61850NetworkConfigDialog; }

/// 独立 61850 服务启动前的网络设置对话框。
class Iec61850NetworkConfigDialog : public QDialog
{
    Q_OBJECT
public:
    explicit Iec61850NetworkConfigDialog(QWidget *parent = nullptr);
    ~Iec61850NetworkConfigDialog() override;

    void setInitialSettings(const Iec61850NetworkSettings &networkA,
                            const Iec61850NetworkSettings &networkB,
                            bool useB, bool dualNetwork);
    void setIedRows(const QVector<Iec61850IedAddressRow> &rows);

    Iec61850NetworkSettings networkA() const { return m_networkA; }
    Iec61850NetworkSettings networkB() const { return m_networkB; }
    bool useBNetwork() const;
    bool dualNetworkEnabled() const;
    QString listenIp() const;
    QStringList selectedIedNames() const;

protected:
    void accept() override;

private:
    void onNetworkSideChanged(bool useB);
    void onNetworkCardChanged(const QString &netcard);
    void captureCurrentSide();
    void applySide(bool useB);
    std::unique_ptr<Ui::Iec61850NetworkConfigDialog> ui;
    Iec61850NetworkSettings m_networkA;
    Iec61850NetworkSettings m_networkB;
    bool m_switchingSide = false;
    bool m_displayedUseB = false;
};
