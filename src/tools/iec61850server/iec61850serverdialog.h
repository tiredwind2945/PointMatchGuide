#pragma once

#include <QDialog>
#include <QString>
#include <QStringList>
#include <QVector>
#include <memory>

#include "integration/powercomm/dataparsers.h"
#include "platform/network/common/iec61850networktypes.h"
#include "platform/network/common/iec61850networkvalidation.h"

namespace Ui { class Iec61850ServerDialog; }
class Simu61850Controller;
class ReceiverNetworkApplyController;

/// 独立 61850 装置模拟工具。
///
/// 仅负责独立工具特有的 SCD 选择并应用默认监听参数；IED 树、点表、筛选、单点/批量
/// 操作、自动模拟和协议生命周期统一由 Simu61850Controller 编排。
class Iec61850ServerDialog : public QDialog
{
    Q_OBJECT
public:
    explicit Iec61850ServerDialog(QWidget *parent = nullptr);
    ~Iec61850ServerDialog() override;

protected:
    void closeEvent(QCloseEvent *event) override;

private slots:
    void onChooseScd();

private:
    bool configureNetworkBeforeStart();
    void startWithNetworkConfiguration();
    QVector<Iec61850IedAddressRow> networkIedRows() const;
    bool parseScd(const QString &path, const QString &title, QVector<IEDInfo> *ieds);

    std::unique_ptr<Ui::Iec61850ServerDialog> ui;
    std::unique_ptr<Simu61850Controller> m_controller;
    std::unique_ptr<ReceiverNetworkApplyController> m_networkApplyController;
    QVector<IEDInfo> m_currentIeds;
    QStringList m_selectedIedNames;
    Iec61850NetworkSettings m_networkA;
    Iec61850NetworkSettings m_networkB;
    bool m_useBNetwork = false;
    bool m_dualNetworkEnabled = false;
};
