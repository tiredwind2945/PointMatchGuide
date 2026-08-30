#include "core/iec61850clientreadinesspolicy.h"
#include "core/iec61850receiverconfig.h"
#include "core/receivernetworkplan.h"
#include "custom_widgets/iec61850networkconfigwidget.h"
#include "ui/iec61850receiverconfigwidget.h"

#include <QComboBox>
#include <QPushButton>
#include <QLabel>
#include <QLineEdit>
#include <QRadioButton>
#include <QSignalSpy>
#include <QTableWidget>
#include <QtTest>

namespace {
// 使用虚拟网卡名，测试只校验方案，不修改实际网络。
Iec61850ReceiverConfig exampleConfig()
{
    auto config = Iec61850ReceiverConfigPolicy::defaults();
    config.switchInterface = "eth0";
    for (int row = 0; row < config.receivers.size(); ++row) {
        config.receivers[row].ip = QStringLiteral("172.16.0.%1").arg(row + 1);
        config.receivers[row].directInterface = QStringLiteral("eth%1").arg(row);
    }
    return config;
}
}

class Iec61850ReceiverConfigTest : public QObject
{
    Q_OBJECT
private slots:
    void threeReceiversAndSingleReceiver();
    void invalidInputs_data();
    void invalidInputs();
    void roundTripAndCorruptInput();
    void modeSwitchPreservesDraft();
    void rowEditingAndStatus();
    void sharedInterfaceFollowsIedSelection();
    void missingCarrierDoesNotFallBackToSnapshot();
    void threeClientRoles();
};

void Iec61850ReceiverConfigTest::threeReceiversAndSingleReceiver()
{
    auto config = exampleConfig();
    QVERIFY(Iec61850ReceiverConfigPolicy::validate(config).isEmpty());
    config.directLink = true;
    QVERIFY(Iec61850ReceiverConfigPolicy::validate(config).isEmpty());
    config.receivers[1].enabled = false;
    config.receivers[1].ip.clear();
    config.receivers[2].enabled = false;
    config.receivers[2].directInterface.clear();
    QVERIFY(Iec61850ReceiverConfigPolicy::validate(config).isEmpty());
    config.receivers[0].enabled = false;
    QVERIFY(!Iec61850ReceiverConfigPolicy::validate(config).isEmpty());
}

void Iec61850ReceiverConfigTest::invalidInputs_data()
{
    QTest::addColumn<int>("kind");
    for (int i = 0; i < 14; ++i)
        QTest::newRow(qPrintable(QString::number(i))) << i;
}

void Iec61850ReceiverConfigTest::invalidInputs()
{
    QFETCH(int, kind);
    auto config = exampleConfig();
    switch (kind) {
    case 0: config.receivers[0].ip.clear(); break;
    case 1: config.receivers[0].ip = "172.16.0.256"; break;
    case 2: config.receivers[0].ip = "172.16.00.1"; break;
    case 3: config.receivers[0].ip = "127.0.0.1"; break;
    case 4: config.receivers[0].ip = "224.0.0.1"; break;
    case 5: config.receivers[0].ip = "172.16.0.1:102"; break;
    case 6: config.receivers[0].ip = config.receivers[1].ip; break;
    case 7: config.receivers[0].name.clear(); break;
    case 8: config.receivers[0].name = config.receivers[1].name; break;
    case 9: config.receivers[0].role = "invalid"; break;
    case 10: config.switchInterface.clear(); break;
    case 11:
        config.directLink = true;
        config.receivers[2].directInterface = config.receivers[0].directInterface;
        break;
    case 12:
        config.directLink = true;
        config.receivers[2].directInterface.clear();
        break;
    case 13: config.receivers.clear(); break;
    }
    QVERIFY(!Iec61850ReceiverConfigPolicy::validate(config).isEmpty());
}

void Iec61850ReceiverConfigTest::roundTripAndCorruptInput()
{
    auto config = exampleConfig();
    config.directLink = true;
    const QString encoded = Iec61850ReceiverConfigPolicy::encode(config);
    Iec61850ReceiverConfig decoded;
    QVERIFY(Iec61850ReceiverConfigPolicy::decode(encoded, &decoded));
    QCOMPARE(Iec61850ReceiverConfigPolicy::encode(decoded), encoded);
    // 解析失败不得覆盖调用方已有数据。
    for (const auto &bad : QStringList{"", "[]", "{", "{}",
             "{\"version\":2,\"mode\":\"switch\",\"receivers\":[]}",
             "{\"version\":1,\"mode\":\"switch\",\"receivers\":[{}]}"}) {
        QVERIFY(!Iec61850ReceiverConfigPolicy::decode(bad, &decoded));
        QCOMPARE(Iec61850ReceiverConfigPolicy::encode(decoded), encoded);
    }
    QVERIFY(!Iec61850ReceiverConfigPolicy::decode(encoded, nullptr));
}

void Iec61850ReceiverConfigTest::modeSwitchPreservesDraft()
{
    Iec61850ReceiverConfigWidget widget;
    widget.setInterfaces({"eth0", "eth1", "eth2"});
    const auto config = exampleConfig();
    widget.setCarrierInterface(config.switchInterface);
    widget.setConfiguration(config);
    auto *table = widget.findChild<QTableWidget *>("tbw_receiver_list");
    auto *direct = widget.findChild<QRadioButton *>("rdo_receiver_direct");
    auto *switchMode = widget.findChild<QRadioButton *>("rdo_receiver_switch");
    auto *shared = widget.findChild<QWidget *>("w_receiver_switch_interface");
    QVERIFY(table && direct && switchMode && shared);
    QVERIFY(table->isColumnHidden(4));
    direct->setChecked(true);
    QVERIFY(!table->isColumnHidden(4));
    QVERIFY(shared->isHidden());
    table->item(1, 3)->setText("172.16.0.22");
    auto *interfaceCombo = qobject_cast<QComboBox *>(table->cellWidget(1, 4));
    QVERIFY(interfaceCombo);
    interfaceCombo->setCurrentIndex(interfaceCombo->findData("eth2"));
    switchMode->setChecked(true);
    QVERIFY(table->isColumnHidden(4));
    QVERIFY(!shared->isHidden());
    QCOMPARE(widget.configuration().switchInterface, config.switchInterface);
    direct->setChecked(true);
    QCOMPARE(widget.configuration().receivers[1].ip, QString("172.16.0.22"));
    QCOMPARE(widget.configuration().receivers[1].directInterface, QString("eth2"));
    QVERIFY(!widget.validateConfiguration().isEmpty()); // 重复直连网卡被拦截。
    const auto before = Iec61850ReceiverConfigPolicy::encode(widget.configuration());
    widget.setInterfaces({"eth9"}); // 缺失网卡保留原值，不静默改选。
    QCOMPARE(Iec61850ReceiverConfigPolicy::encode(widget.configuration()), before);
}

void Iec61850ReceiverConfigTest::rowEditingAndStatus()
{
    Iec61850ReceiverConfigWidget widget;
    widget.setCarrierInterface("eth0");
    widget.setConfiguration(exampleConfig());
    auto *table = widget.findChild<QTableWidget *>("tbw_receiver_list");
    auto *add = widget.findChild<QPushButton *>("btn_receiver_add");
    auto *remove = widget.findChild<QPushButton *>("btn_receiver_remove");
    auto *save = widget.findChild<QPushButton *>("btn_receiver_save");
    QVERIFY(table && add && remove && save);
    QSignalSpy changed(&widget, &Iec61850ReceiverConfigWidget::configurationChanged);
    widget.setReceiverStatus(0, "已连接");
    widget.setReceiverStatus(1, "等待连接");
    widget.setReceiverStatus(-1, "无效行");
    QCOMPARE(table->item(0, 5)->text(), QString("已连接"));
    QCOMPARE(table->item(1, 5)->text(), QString("等待连接"));
    QCOMPARE(changed.count(), 0); // 状态刷新不触发配置更新或递归。
    add->click();
    QCOMPARE(table->rowCount(), 4);
    table->selectRow(3);
    remove->click();
    QCOMPARE(table->rowCount(), 3);
    QVERIFY(changed.count() >= 2);
    QSignalSpy requested(&widget, &Iec61850ReceiverConfigWidget::saveRequested);
    save->click();
    QCOMPARE(requested.count(), 1);
    QVERIFY(widget.validateConfiguration().isEmpty());
    auto *restore = widget.findChild<QPushButton *>("btn_receiver_restore");
    QVERIFY(restore && restore->isEnabled());
    QCOMPARE(save->text(), QString("保存并应用接收方网络"));
    QSignalSpy restored(&widget, &Iec61850ReceiverConfigWidget::restoreRequested);
    restore->click();
    QCOMPARE(restored.count(), 1);
    widget.setApplyStatus("已应用并验证");
    QCOMPARE(widget.findChild<QLabel *>("lbl_receiver_apply_status")->text(), QString("已应用并验证"));
    table->item(0, 3)->setText("172.16.0.11");
    QVERIFY(widget.findChild<QLabel *>("lbl_receiver_apply_status")->text().contains("尚未保存"));
}

void Iec61850ReceiverConfigTest::sharedInterfaceFollowsIedSelection()
{
    // 与通道 Controller 使用相同的单向绑定，不访问系统网卡或启动服务。
    Iec61850NetworkConfigWidget left;
    Iec61850ReceiverConfigWidget right;
    connect(&left, &Iec61850NetworkConfigWidget::networkCardSelectionChanged,
            &right, &Iec61850ReceiverConfigWidget::setCarrierInterface);
    right.setInterfaces({"eth0", "eth1", "eth2"});
    left.setNetworkCards({"eth0", "eth1", "eth2"});
    auto config = exampleConfig();
    config.switchInterface = "eth2"; // 接收方快照不能反向覆盖左侧。
    right.setConfiguration(config);
    auto *shared = right.findChild<QLineEdit *>("le_receiver_switch_interface");
    auto *leftCombo = left.findChild<QComboBox *>("cmb_netcard");
    auto *direct = right.findChild<QRadioButton *>("rdo_receiver_direct");
    auto *switchMode = right.findChild<QRadioButton *>("rdo_receiver_switch");
    QVERIFY(shared && shared->isReadOnly() && leftCombo && direct && switchMode);
    QVERIFY(!right.findChild<QComboBox *>("cmb_receiver_switch_interface"));
    QCOMPARE(shared->text(), left.fields().netcard);
    QCOMPARE(right.configuration().switchInterface, QString("eth0"));

    QSignalSpy userSelection(&left, &Iec61850NetworkConfigWidget::networkCardChanged);
    QSignalSpy changed(&right, &Iec61850ReceiverConfigWidget::configurationChanged);
    right.setApplyStatus("已应用");
    const Iec61850NetworkSettings fields{"eth1", "172.16.0.100", "255.255.255.0", {}};
    left.setFields(fields); // 模拟工程/A-B 槽位回填，不应触发系统 IP 回填。
    QCOMPARE(userSelection.count(), 0);
    QCOMPARE(changed.count(), 1);
    QCOMPARE(shared->text(), fields.netcard);
    QCOMPARE(left.fields().ip, fields.ip);
    QVERIFY(right.findChild<QLabel *>("lbl_receiver_apply_status")->text().contains("尚未保存"));
    right.setCarrierInterface(" eth1 ");
    QCOMPARE(changed.count(), 1); // 同值同步不能递归或重复触发状态刷新。

    left.setIedRows({{"IED1", "172.16.0.101", {}, true}});
    ReceiverNetworkPlan plan;
    QVERIFY(ReceiverNetworkPlanPolicy::build(right.configuration(), left.fields(), false,
        false, left.iedRows(), &plan).isEmpty());
    QCOMPARE(plan.carrier, fields.netcard);
    for (const auto &peer : plan.peers)
        QCOMPARE(peer.interfaceName, fields.netcard);

    direct->setChecked(true);
    leftCombo->setCurrentIndex(leftCombo->findText("eth2"));
    QCOMPARE(userSelection.count(), 1);
    QCOMPARE(right.configuration().switchInterface, QString("eth2"));
    for (int row = 0; row < config.receivers.size(); ++row)
        QCOMPARE(right.configuration().receivers[row].directInterface, config.receivers[row].directInterface);
    QVERIFY(ReceiverNetworkPlanPolicy::build(right.configuration(), left.fields(), false,
        false, left.iedRows(), &plan).isEmpty());
    QCOMPARE(plan.carrier, QString("eth2"));
    QCOMPARE(plan.peers.at(0).interfaceName, QString("eth0"));
    QCOMPARE(plan.peers.at(1).interfaceName, QString("eth1"));
    switchMode->setChecked(true);
    QCOMPARE(shared->text(), QString("eth2"));

    // 保存再加载：右侧恢复接收方列表，网卡仍由当前工程的左侧字段决定。
    Iec61850ReceiverConfig saved;
    QVERIFY(Iec61850ReceiverConfigPolicy::decode(
        Iec61850ReceiverConfigPolicy::encode(right.configuration()), &saved));
    QCOMPARE(saved.switchInterface, QString("eth2"));
    left.setFields(fields);
    right.setConfiguration(saved);
    QCOMPARE(right.configuration().switchInterface, fields.netcard);
    QCOMPARE(shared->text(), fields.netcard);
    QCOMPARE(left.fields().ip, fields.ip);
    QVERIFY(right.findChild<QLabel *>("lbl_receiver_apply_status")->text().contains("未校验"));
}

void Iec61850ReceiverConfigTest::missingCarrierDoesNotFallBackToSnapshot()
{
    Iec61850NetworkConfigWidget left;
    Iec61850ReceiverConfigWidget right;
    connect(&left, &Iec61850NetworkConfigWidget::networkCardSelectionChanged,
            &right, &Iec61850ReceiverConfigWidget::setCarrierInterface);
    left.setNetworkCards({"eth0", "eth1"});
    left.setFields({"eth1", "172.16.0.100", "255.255.255.0", {}});
    right.setConfiguration(exampleConfig());
    left.setNetworkCards({"eth9"}); // 原网卡消失，不能改用右侧快照或另一张网卡。
    right.setInterfaces({"eth9"});
    QCOMPARE(left.fields().netcard, QString());
    QCOMPARE(right.configuration().switchInterface, QString());
    QVERIFY(right.findChild<QLineEdit *>("le_receiver_switch_interface")->text().isEmpty());
    QVERIFY(right.validateConfiguration().contains("左侧"));
    QCOMPARE(right.configuration().receivers.at(1).directInterface, QString("eth1"));
    ReceiverNetworkPlan plan;
    QVERIFY(!ReceiverNetworkPlanPolicy::build(right.configuration(), left.fields(), false,
        false, {{"IED1", "172.16.0.101", {}, true}}, &plan).isEmpty());
    left.setNetworkCards({"eth0", "eth1"}); // 网卡重新出现也不静默选择。
    QVERIFY(right.configuration().switchInterface.isEmpty());
    left.setFields({"eth1", "172.16.0.100", "255.255.255.0", {}});
    QCOMPARE(right.configuration().switchInterface, QString("eth1"));
    QVERIFY(right.validateConfiguration().isEmpty());
}

void Iec61850ReceiverConfigTest::threeClientRoles()
{
    Iec61850ClientReadinessConfig config;
    config.receiverRoles = {{"172.16.0.1", Iec61850ClientRole::RemoteDevice},
                            {"172.16.0.2", Iec61850ClientRole::RemoteDevice},
                            {"172.16.0.3", Iec61850ClientRole::MonitoringBackend}};
    QCOMPARE(Iec61850ClientReadinessPolicy::roleForRemoteIp("172.16.0.2", config),
             Iec61850ClientRole::RemoteDevice);
    QCOMPARE(Iec61850ClientReadinessPolicy::roleForRemoteIp("172.16.0.3", config),
             Iec61850ClientRole::MonitoringBackend);
    QCOMPARE(Iec61850ClientReadinessPolicy::roleForRemoteIp("172.16.0.4", config),
             Iec61850ClientRole::Unknown);
    const QVector<Iec61850ClientReceiverSession> sessions{
        {1, "172.16.0.2", "IED1", true, false}};
    QVERIFY(Iec61850ClientReadinessPolicy::isRoleReady(
        Iec61850ClientRole::RemoteDevice, "IED1", sessions, config));
    QVERIFY(Iec61850ClientReadinessPolicy::isForwardingReady("IED1", sessions, config));
    QVERIFY(!Iec61850ClientReadinessPolicy::isForwardingReady("IED2", sessions, config));
}

QTEST_MAIN(Iec61850ReceiverConfigTest)
#include "iec61850receiverconfigtest.moc"
