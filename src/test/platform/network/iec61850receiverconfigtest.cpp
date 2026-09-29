#include "platform/network/common/iec61850clientreadinesspolicy.h"
#include "platform/network/common/iec61850receiverconfig.h"
#include "platform/network/common/iec61850timesyncconfig.h"
#include "platform/network/common/receivernetworkplan.h"
#include "platform/network/common/iec61850networkrequestbuilder.h"
#include "ui/components/network/iec61850networkconfigwidget.h"
#include "ui/pages/network/iec61850receiverconfigwidget.h"

#include <QComboBox>
#include <QCheckBox>
#include <QPushButton>
#include <QToolButton>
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
    config.receivers.insert(1, {QStringLiteral("远动机2"), "remote", {}, {}, {}, true});
    config.switchInterface = "eth0";
    config.switchInterfaceB = "eth1";
    for (int row = 0; row < config.receivers.size(); ++row) {
        config.receivers[row].ip = QStringLiteral("172.16.0.%1").arg(row + 1);
        config.receivers[row].ipB = QStringLiteral("172.17.0.%1").arg(row + 1);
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
    void receiverEditorHasNoNetworkActions();
    void rowEditingAndStatus();
    void validationFeedbackAfterEditing();
    void sharedInterfaceFollowsIedSelection();
    void missingCarrierDoesNotFallBackToSnapshot();
    void combinedDraftPlan_data();
    void combinedDraftPlan();
    void dualSwitchPlan();
    void timeSyncEditorAndPlan();
    void timeSyncValidationAndCodec();
    void threeClientRoles();
    void standaloneServicePlan();
    void iedAddressOverviewAndMissingRows();
    void iedSearchPreservesServiceSelection();
    void networkOverviewTracksCurrentDraft();
    void incompleteDualSelectionStillFailsPlan();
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
    auto *sharedLabel = widget.findChild<QLabel *>("lbl_switch_interface");
    auto *shared = widget.findChild<QLineEdit *>("le_receiver_switch_interface");
    QVERIFY(table && direct && switchMode && sharedLabel && shared);
    QVERIFY(table->isColumnHidden(5));
    QVERIFY(!sharedLabel->isHidden() && !shared->isHidden());
    direct->setChecked(true);
    QVERIFY(!table->isColumnHidden(5));
    QVERIFY(sharedLabel->isHidden() && shared->isHidden());
    table->item(1, 3)->setText("172.16.0.22");
    auto *interfaceCombo = qobject_cast<QComboBox *>(table->cellWidget(1, 5));
    QVERIFY(interfaceCombo);
    interfaceCombo->setCurrentIndex(interfaceCombo->findData("eth2"));
    switchMode->setChecked(true);
    QVERIFY(table->isColumnHidden(5));
    QVERIFY(!sharedLabel->isHidden() && !shared->isHidden());
    QCOMPARE(widget.configuration().switchInterface, config.switchInterface);
    direct->setChecked(true);
    QCOMPARE(widget.configuration().receivers[1].ip, QString("172.16.0.22"));
    QCOMPARE(widget.configuration().receivers[1].directInterface, QString("eth2"));
    QVERIFY(!widget.validateConfiguration().isEmpty()); // 重复直连网卡被拦截。
    const auto before = Iec61850ReceiverConfigPolicy::encode(widget.configuration());
    widget.setInterfaces({"eth9"}); // 缺失网卡保留原值，不静默改选。
    QCOMPARE(Iec61850ReceiverConfigPolicy::encode(widget.configuration()), before);
    QVERIFY(sharedLabel->isHidden() && shared->isHidden());
    // 工程回填也必须同步两个控件，不能只处理用户点击切换。
    widget.setConfiguration(config);
    QVERIFY(!sharedLabel->isHidden() && !shared->isHidden());
    auto directConfig = config;
    directConfig.directLink = true;
    widget.setConfiguration(directConfig);
    QVERIFY(sharedLabel->isHidden() && shared->isHidden());
}

void Iec61850ReceiverConfigTest::receiverEditorHasNoNetworkActions()
{
    Iec61850ReceiverConfigWidget widget;
    // 删除的是操作入口及信号，不是隐藏按钮；右侧只保留接收方增删操作。
    QVERIFY(!widget.findChild<QPushButton *>("btn_receiver_save"));
    QVERIFY(!widget.findChild<QPushButton *>("btn_receiver_restore"));
    QCOMPARE(widget.findChildren<QPushButton *>().size(), 2);
    QCOMPARE(widget.metaObject()->indexOfSignal("saveRequested()"), -1);
    QCOMPARE(widget.metaObject()->indexOfSignal("restoreRequested()"), -1);
    auto *notice = widget.findChild<QLabel *>("lbl_receiver_apply_notice");
    QVERIFY(notice);
    QVERIFY(notice->text().contains("保存并启动"));
    QVERIFY(notice->text().contains("A/B 双网"));
}

void Iec61850ReceiverConfigTest::rowEditingAndStatus()
{
    Iec61850ReceiverConfigWidget widget;
    widget.setCarrierInterface("eth0");
    widget.setConfiguration(exampleConfig());
    auto *table = widget.findChild<QTableWidget *>("tbw_receiver_list");
    auto *add = widget.findChild<QPushButton *>("btn_receiver_add");
    auto *remove = widget.findChild<QPushButton *>("btn_receiver_remove");
    QVERIFY(table && add && remove);
    QSignalSpy changed(&widget, &Iec61850ReceiverConfigWidget::configurationChanged);
    widget.setReceiverStatus(0, "已连接");
    widget.setReceiverStatus(1, "等待连接");
    widget.setReceiverStatus(-1, "无效行");
    QCOMPARE(table->item(0, 6)->text(), QString("已连接"));
    QCOMPARE(table->item(1, 6)->text(), QString("等待连接"));
    QCOMPARE(changed.count(), 0); // 状态刷新不触发配置更新或递归。
    add->click();
    QCOMPARE(table->rowCount(), 4);
    table->selectRow(3);
    remove->click();
    QCOMPARE(table->rowCount(), 3);
    QVERIFY(changed.count() >= 2);
    QVERIFY(widget.validateConfiguration().isEmpty());
    // 移除应用状态标签后，编辑通知与表格通信状态仍应各自工作。
    changed.clear();
    table->item(0, 3)->setText("172.16.0.11");
    QCOMPARE(changed.count(), 1);
    QCOMPARE(widget.configuration().receivers.at(0).ip, QString("172.16.0.11"));
    QCOMPARE(table->item(0, 6)->text(), QString("已连接"));
    QVERIFY(widget.validateConfiguration().isEmpty());
}

void Iec61850ReceiverConfigTest::validationFeedbackAfterEditing()
{
    Iec61850ReceiverConfigWidget widget;
    widget.setCarrierInterface("eth0");
    widget.setConfiguration(exampleConfig());
    auto *table = widget.findChild<QTableWidget *>("tbw_receiver_list");
    auto *error = widget.findChild<QLabel *>("lbl_receiver_error");
    QVERIFY(table && error);
    QVERIFY(error->text().isEmpty());

    // 配置错误仍就地提示；通信状态刷新不能清除或覆盖错误。
    for (const auto &badIp : QStringList{QString(), "172.16.0.256", "172.16.0.2"}) {
        table->item(0, 3)->setText(badIp);
        const QString expected = Iec61850ReceiverConfigPolicy::validate(widget.configuration());
        QVERIFY(!expected.isEmpty());
        QCOMPARE(error->text(), expected);
        QSignalSpy changed(&widget, &Iec61850ReceiverConfigWidget::configurationChanged);
        widget.setReceiverStatus(0, "已连接");
        QCOMPARE(changed.count(), 0);
        QCOMPARE(error->text(), expected);
        table->item(0, 3)->setText("172.16.0.1");
        QVERIFY(error->text().isEmpty());
    }

    table->item(0, 3)->setText("172.16.0.2");
    QVERIFY(!error->text().isEmpty());
    table->item(0, 0)->setCheckState(Qt::Unchecked);
    QVERIFY(error->text().isEmpty()); // 不启用的接收方不参与 IP 重复校验。
    table->item(0, 0)->setCheckState(Qt::Checked);
    QVERIFY(!error->text().isEmpty());
    QSignalSpy changed(&widget, &Iec61850ReceiverConfigWidget::configurationChanged);
    widget.setConfiguration(exampleConfig());
    QCOMPARE(changed.count(), 0); // 回填不应被视作用户编辑。
    QVERIFY(error->text().isEmpty());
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
    const Iec61850NetworkSettings fields{"eth1", "172.16.0.100", "255.255.255.0", {}};
    left.setFields(fields); // 模拟工程/A-B 槽位回填，不应触发系统 IP 回填。
    QCOMPARE(userSelection.count(), 0);
    QCOMPARE(changed.count(), 1);
    QCOMPARE(shared->text(), fields.netcard);
    QCOMPARE(left.fields().ip, fields.ip);
    QVERIFY(right.validateConfiguration().isEmpty());
    right.setCarrierInterface(" eth1 ");
    QCOMPARE(changed.count(), 1); // 同值同步不能递归或重复触发状态刷新。

    left.setIedRows({{"IED1", "172.16.0.101", {}, true}});
    ReceiverNetworkPlan plan;
    QVERIFY(ReceiverNetworkPlanPolicy::build(right.configuration(), left.fields(), false,
        false, left.iedRows(), &plan).isEmpty());
    QCOMPARE(plan.legs.first().carrier, fields.netcard);
    for (const auto &peer : plan.legs.first().peers)
        QCOMPARE(peer.interfaceName, fields.netcard);

    direct->setChecked(true);
    leftCombo->setCurrentIndex(leftCombo->findText("eth2"));
    QCOMPARE(userSelection.count(), 1);
    QCOMPARE(right.configuration().switchInterface, QString("eth2"));
    for (int row = 0; row < config.receivers.size(); ++row)
        QCOMPARE(right.configuration().receivers[row].directInterface, config.receivers[row].directInterface);
    QVERIFY(ReceiverNetworkPlanPolicy::build(right.configuration(), left.fields(), false,
        false, left.iedRows(), &plan).isEmpty());
    QCOMPARE(plan.legs.first().carrier, QString("eth2"));
    QCOMPARE(plan.legs.first().peers.at(0).interfaceName, QString("eth0"));
    QCOMPARE(plan.legs.first().peers.at(1).interfaceName, QString("eth1"));
    switchMode->setChecked(true);
    QCOMPARE(shared->text(), QString("eth2"));

    // 保存再加载：右侧恢复接收方列表，网卡仍由当前工程的左侧字段决定。
    Iec61850ReceiverConfig saved;
    QVERIFY(Iec61850ReceiverConfigPolicy::decode(
        Iec61850ReceiverConfigPolicy::encode(right.configuration()), &saved));
    QCOMPARE(saved.switchInterface, QString("eth2"));
    left.setFields(fields);
    const int changesBeforeReload = changed.count();
    right.setConfiguration(saved);
    QCOMPARE(changed.count(), changesBeforeReload);
    QCOMPARE(right.configuration().switchInterface, fields.netcard);
    QCOMPARE(shared->text(), fields.netcard);
    QCOMPARE(left.fields().ip, fields.ip);
    QVERIFY(right.validateConfiguration().isEmpty());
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

void Iec61850ReceiverConfigTest::combinedDraftPlan_data()
{
    QTest::addColumn<bool>("direct");
    QTest::addColumn<QString>("scenario");
    for (bool direct : {false, true}) {
        for (const auto &scenario : QStringList{"valid", "one-receiver", "no-ied",
                 "no-receiver", "invalid-ip", "service-peer-conflict", "stale-gateway", "invalid-gateway"}) {
            const QString name = (direct ? "direct-" : "switch-") + scenario;
            QTest::newRow(qPrintable(name)) << direct << scenario;
        }
    }
}

void Iec61850ReceiverConfigTest::combinedDraftPlan()
{
    QFETCH(bool, direct);
    QFETCH(QString, scenario);
    Iec61850NetworkConfigWidget left;
    Iec61850ReceiverConfigWidget right;
    connect(&left, &Iec61850NetworkConfigWidget::networkCardSelectionChanged,
            &right, &Iec61850ReceiverConfigWidget::setCarrierInterface);
    left.setNetworkCards({"eth0", "eth1", "eth2"});
    right.setInterfaces({"eth0", "eth1", "eth2"});
    auto config = exampleConfig();
    config.directLink = direct;
    right.setConfiguration(config);

    // 模拟左右均有未保存编辑；启动用的方案必须同时读取当前两侧，而非旧快照。
    left.setFields({"eth1", "172.16.0.110", "255.255.255.0", {}});
    left.setGatewayVisible(false);
    if (scenario.endsWith("gateway")) {
        auto fields = left.fields();
        fields.gateway = scenario == "stale-gateway" ? "192.168.1.1" : "not-an-ip";
        left.setFields(fields); // 模拟旧工程/系统回填，不依赖输入框阻止无关网关。
    }
    left.setIedRows({{"IED1", "172.16.0.111", {}, scenario != "no-ied"}});
    auto *table = right.findChild<QTableWidget *>("tbw_receiver_list");
    QVERIFY(table);
    table->item(1, 3)->setText("172.16.0.22");
    if (scenario == "one-receiver" || scenario == "no-receiver") {
        for (int row = 0; row < table->rowCount(); ++row)
            table->item(row, 0)->setCheckState(scenario == "one-receiver" && row == 1
                ? Qt::Checked : Qt::Unchecked);
    } else if (scenario == "invalid-ip") {
        table->item(1, 3)->setText("172.16.0.256");
    } else if (scenario == "service-peer-conflict") {
        table->item(1, 3)->setText("172.16.0.111");
    }

    ReceiverNetworkPlan plan;
    // 对应统一保存入口的左右联合校验，不启动服务或调用系统网络后端。
    const QString error = ReceiverNetworkPlanPolicy::build(right.configuration(), left.fields(),
        left.useBNetwork(), left.dualNetworkEnabled(), left.iedRows(), &plan);
    if (scenario != "valid" && scenario != "one-receiver" && !scenario.endsWith("gateway")) {
        QVERIFY2(!error.isEmpty(), qPrintable(scenario));
        QVERIFY(plan.legs.isEmpty()); // 失败不输出可执行的半份方案。
        return;
    }
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(plan.directLink, direct);
    const auto &networkLeg = plan.legs.first();
    QCOMPARE(networkLeg.carrier, QString("eth1"));
    QCOMPARE(networkLeg.addresses, QStringList({"172.16.0.110", "172.16.0.111"}));
    QCOMPARE(networkLeg.peers.size(), scenario == "one-receiver" ? 1 : 3);
    const int editedPeer = scenario == "one-receiver" ? 0 : 1;
    QCOMPARE(networkLeg.peers.at(editedPeer).ip, QString("172.16.0.22"));
    QCOMPARE(networkLeg.peers.at(editedPeer).interfaceName, QString("eth1"));
    for (const auto &peer : networkLeg.peers) {
        if (!direct)
            QCOMPARE(peer.interfaceName, networkLeg.carrier);
        QVERIFY(!networkLeg.addresses.contains(peer.ip));
    }
}

void Iec61850ReceiverConfigTest::dualSwitchPlan()
{
    const auto receivers = exampleConfig();
    const Iec61850NetworkSettings networkA{
        "eth0", "172.16.0.100", "255.255.255.0", {}};
    const Iec61850NetworkSettings networkB{
        "eth1", "172.17.0.100", "255.255.255.0", {}};
    const QVector<Iec61850IedAddressRow> ieds{
        {"IED1", "172.16.0.101", "172.17.0.101", true},
        {"IED2", "172.16.0.102", "172.17.0.102", true}};
    ReceiverNetworkPlan plan;
    QVERIFY(ReceiverNetworkPlanPolicy::build(
        receivers, networkA, networkB, false, true, ieds, &plan).isEmpty());
    QCOMPARE(plan.legs.size(), 2);
    QCOMPARE(plan.legs.at(0).name, QString("A"));
    QCOMPARE(plan.legs.at(1).name, QString("B"));
    QCOMPARE(plan.legs.at(0).carrier, QString("eth0"));
    QCOMPARE(plan.legs.at(1).carrier, QString("eth1"));
    QCOMPARE(plan.legs.at(0).peers.first().ip, QString("172.16.0.1"));
    QCOMPARE(plan.legs.at(1).peers.first().ip, QString("172.17.0.1"));
    const Iec61850TimeSyncConfig timeSync{true, "172.16.0.50", "eth0"};
    QVERIFY(Iec61850TimeSyncConfigPolicy::appendToPlan(timeSync, &plan).isEmpty());
    QCOMPARE(plan.legs.at(0).peers.last().ip, QString("172.16.0.50"));
    QCOMPARE(plan.legs.at(0).peers.last().interfaceName, QString("eth0"));
    QCOMPARE(plan.legs.at(1).peers.size(), receivers.receivers.size());
    const Iec61850TimeSyncConfig timeSyncB{true, "172.17.0.50", "eth1"};
    QVERIFY(Iec61850TimeSyncConfigPolicy::appendToPlan(timeSyncB, &plan).isEmpty());
    QCOMPARE(Iec61850TimeSyncConfigPolicy::sourceAddress(timeSyncB, plan), QString("172.17.0.100"));
    QVERIFY(Iec61850TimeSyncConfigPolicy::validatePlanMembership(timeSyncB, plan).isEmpty());
    QVERIFY(!Iec61850TimeSyncConfigPolicy::appendToPlan(
        {true, "172.16.0.50", "missing-sntp-card"}, &plan).isEmpty());
    QVERIFY(Iec61850TimeSyncConfigPolicy::sourceAddress(
        {true, "172.16.0.50", "missing-sntp-card"}, plan).isEmpty());

    QVERIFY(Iec61850TimeSyncConfigPolicy::validatePlanMembership(timeSync, plan).isEmpty());

    QVector<Iec61850IedAddressRow> bulkIeds;
    bulkIeds.reserve(170);
    for (int i = 0; i < 170; ++i) {
        bulkIeds.append({QStringLiteral("IED%1").arg(i + 1),
            QStringLiteral("172.16.0.%1").arg(i + 10),
            QStringLiteral("172.17.0.%1").arg(i + 10), true});
    }
    auto bulkA = networkA;
    auto bulkB = networkB;
    bulkA.ip = "172.16.0.250";
    bulkB.ip = "172.17.0.250";
    QVERIFY(ReceiverNetworkPlanPolicy::build(
        receivers, bulkA, bulkB, false, true, bulkIeds, &plan).isEmpty());
    QCOMPARE(plan.legs.at(0).addresses.size(), 171);
    QCOMPARE(plan.legs.at(1).addresses.size(), 171);

    Iec61850ReceiverConfigWidget widget;
    widget.setConfiguration(receivers);
    widget.setNetworkContext(false, true, "eth0", "eth1");
    auto *table = widget.findChild<QTableWidget *>("tbw_receiver_list");
    auto *directMode = widget.findChild<QRadioButton *>("rdo_receiver_direct");
    QVERIFY(table && directMode && !directMode->isEnabled());
    QVERIFY(!table->isColumnHidden(3) && !table->isColumnHidden(4));
    widget.setTimeSyncConfiguration({true, "172.16.0.50", "eth9"});
    QCOMPARE(widget.timeSyncConfiguration().interfaceName, QString("eth0"));
    QVERIFY(widget.validateConfiguration().isEmpty());

    auto direct = receivers;
    direct.directLink = true;
    QVERIFY(!ReceiverNetworkPlanPolicy::build(
        direct, networkA, networkB, false, true, ieds, &plan).isEmpty());
    QVERIFY(plan.legs.isEmpty());
    auto incomplete = ieds;
    incomplete[1].ipB.clear();
    QVERIFY(!ReceiverNetworkPlanPolicy::build(
        receivers, networkA, networkB, false, true, incomplete, &plan).isEmpty());
    auto withGooseOnly = ieds;
    withGooseOnly.append({"IED_GOOSE_ONLY", {}, {}, true});
    QVERIFY(ReceiverNetworkPlanPolicy::build(
        receivers, networkA, networkB, false, true, withGooseOnly, &plan).isEmpty());
    QCOMPARE(plan.legs.at(0).addresses.size(), 3);
    QCOMPARE(plan.legs.at(1).addresses.size(), 3);
    auto sameCardB = networkB;
    sameCardB.netcard = networkA.netcard;
    QVERIFY(!ReceiverNetworkPlanPolicy::build(
        receivers, networkA, sameCardB, false, true, ieds, &plan).isEmpty());
}

void Iec61850ReceiverConfigTest::timeSyncEditorAndPlan()
{
    Iec61850ReceiverConfigWidget right;
    right.setInterfaces({"eth0", "eth1", "eth2", "eth3"});
    right.setCarrierInterface("eth0");
    right.setConfiguration(exampleConfig());
    right.setTimeSyncConfiguration({true, "172.16.0.50", "eth3"});

    auto *enabled = right.findChild<QCheckBox *>("chk_timesync_enable");
    auto *server = right.findChild<QLineEdit *>("le_timesync_server");
    auto *interfaceCombo = right.findChild<QComboBox *>("cmb_timesync_interface");
    auto *status = right.findChild<QLabel *>("lbl_timesync_status");
    auto *direct = right.findChild<QRadioButton *>("rdo_receiver_direct");
    auto *switchMode = right.findChild<QRadioButton *>("rdo_receiver_switch");
    QVERIFY(enabled && server && interfaceCombo && status && direct && switchMode);
    QVERIFY(enabled->isChecked());
    QVERIFY(server->isEnabled());
    QVERIFY(!interfaceCombo->isEnabled());
    QCOMPARE(right.timeSyncConfiguration().interfaceName, QString("eth0"));

    direct->setChecked(true);
    QVERIFY(interfaceCombo->isEnabled());
    QCOMPARE(interfaceCombo->currentData().toString(), QString("eth3"));
    QCOMPARE(right.timeSyncConfiguration().interfaceName, QString("eth3"));
    switchMode->setChecked(true);
    QCOMPARE(right.timeSyncConfiguration().interfaceName, QString("eth0"));
    right.setInterfaces({"eth0", "eth1", "eth2", "eth3"});
    direct->setChecked(true);
    QCOMPARE(interfaceCombo->currentData().toString(), QString("eth3"));

    QSignalSpy changed(&right, &Iec61850ReceiverConfigWidget::configurationChanged);
    right.setTimeSyncStatus(QStringLiteral("对时成功：偏差 2 ms，时延 1 ms"));
    QCOMPARE(changed.count(), 0);
    QVERIFY(status->text().startsWith(QStringLiteral("对时成功")));
    server->setText("172.16.0.256");
    QVERIFY(!right.validateConfiguration().isEmpty());
    server->setText("172.16.0.50");

    ReceiverNetworkPlan plan;
    const Iec61850NetworkSettings network{"eth0", "172.16.0.100", "255.255.255.0", {}};
    QVERIFY(ReceiverNetworkPlanPolicy::build(right.configuration(), network, false, false,
        {{"IED1", "172.16.0.101", {}, true}}, &plan).isEmpty());
    QVERIFY(Iec61850TimeSyncConfigPolicy::appendToPlan(
        right.timeSyncConfiguration(), &plan).isEmpty());
    QCOMPARE(plan.legs.first().peers.last().ip, QString("172.16.0.50"));
    QCOMPARE(plan.legs.first().peers.last().interfaceName, QString("eth3"));
    QVERIFY(Iec61850TimeSyncConfigPolicy::validatePlanMembership(
        right.timeSyncConfiguration(), plan).isEmpty());
}

void Iec61850ReceiverConfigTest::timeSyncValidationAndCodec()
{
    Iec61850TimeSyncConfig disabled;
    QCOMPARE(Iec61850TimeSyncConfigPolicy::modeName(false), QString("本地时钟"));
    QVERIFY(!Iec61850TimeSyncConfigPolicy::isEnabledMode("本地时钟"));
    QVERIFY(Iec61850TimeSyncConfigPolicy::isEnabledMode("sntp"));
    QVERIFY(Iec61850TimeSyncConfigPolicy::validateInput(disabled, false, {}).isEmpty());

    Iec61850TimeSyncConfig config{true, "172.16.0.50", "eth2"};
    Iec61850TimeSyncConfig decoded;
    QVERIFY(Iec61850TimeSyncConfigPolicy::decode(
        Iec61850TimeSyncConfigPolicy::encode(config), &decoded));
    QCOMPARE(decoded.enabled, config.enabled);
    QCOMPARE(decoded.serverIp, config.serverIp);
    QCOMPARE(decoded.interfaceName, config.interfaceName);
    QVERIFY(!Iec61850TimeSyncConfigPolicy::decode({}, &decoded));

    ReceiverNetworkPlan plan;
    QVERIFY(ReceiverNetworkPlanPolicy::build(exampleConfig(),
        {"eth0", "172.16.0.100", "255.255.255.0", {}}, false, false,
        {{"IED1", "172.16.0.101", {}, true}}, &plan).isEmpty());
    auto outside = config;
    outside.serverIp = "172.17.0.50";
    QVERIFY(!Iec61850TimeSyncConfigPolicy::appendToPlan(outside, &plan).isEmpty());
    auto duplicate = config;
    duplicate.serverIp = "172.16.0.1";
    duplicate.interfaceName = "eth0";
    const int peerCount = plan.legs.first().peers.size();
    QVERIFY(Iec61850TimeSyncConfigPolicy::appendToPlan(duplicate, &plan).isEmpty());
    QCOMPARE(plan.legs.first().peers.size(), peerCount); // 远动机同时提供 SNTP 时复用已有对端。
    QVERIFY(Iec61850TimeSyncConfigPolicy::validatePlanMembership(duplicate, plan).isEmpty());

    auto directReceivers = exampleConfig();
    directReceivers.directLink = true;
    ReceiverNetworkPlan directPlan;
    QVERIFY(ReceiverNetworkPlanPolicy::build(directReceivers,
        {"eth0", "172.16.0.100", "255.255.255.0", {}}, false, false,
        {{"IED1", "172.16.0.101", {}, true}}, &directPlan).isEmpty());
    duplicate.interfaceName = "eth0";
    QVERIFY(Iec61850TimeSyncConfigPolicy::appendToPlan(duplicate, &directPlan).isEmpty());
    QCOMPARE(directPlan.legs.first().peers.size(), directReceivers.receivers.size());
    duplicate.interfaceName = "eth2";
    QVERIFY(!Iec61850TimeSyncConfigPolicy::appendToPlan(duplicate, &directPlan).isEmpty());
    auto serviceConflict = config;
    serviceConflict.serverIp = "172.16.0.101";
    QVERIFY(!Iec61850TimeSyncConfigPolicy::appendToPlan(serviceConflict, &plan).isEmpty());
    config.interfaceName.clear();
    QVERIFY(!Iec61850TimeSyncConfigPolicy::validateInput(config, true, "eth0").isEmpty());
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

void Iec61850ReceiverConfigTest::standaloneServicePlan()
{
    Iec61850NetworkApplyRequest request;
    request.legs = {
        {QStringLiteral("A网"),
         {QStringLiteral("eth0"), QStringLiteral("172.16.0.254"),
          QStringLiteral("255.255.255.0"), {}},
         {QStringLiteral("172.16.0.101")}},
        {QStringLiteral("B网"),
         {QStringLiteral("eth1"), QStringLiteral("172.17.0.254"),
          QStringLiteral("255.255.255.0"), {}},
         {QStringLiteral("172.17.0.101")}}};
    ReceiverNetworkPlan plan;
    QVERIFY(ReceiverNetworkPlanPolicy::buildServiceOnly(request, &plan).isEmpty());
    QVERIFY(plan.serviceOnly);
    QCOMPARE(plan.legs.size(), 2);
    QVERIFY(plan.legs.first().peers.isEmpty());

    ReceiverNetworkPlan decoded;
    QVERIFY(ReceiverNetworkPlanPolicy::decode(
        ReceiverNetworkPlanPolicy::encode(plan), &decoded));
    QVERIFY(decoded.serviceOnly);
    QCOMPARE(decoded.legs.at(1).carrier, QStringLiteral("eth1"));

    request.legs[1].network.netcard = QStringLiteral("eth0");
    QVERIFY(!ReceiverNetworkPlanPolicy::buildServiceOnly(request, &plan).isEmpty());
    request.legs[1].name = QStringLiteral("C网");
    request.legs[1].network.netcard = QStringLiteral("eth1");
    QVERIFY(!ReceiverNetworkPlanPolicy::buildServiceOnly(request, &plan).isEmpty());
}

void Iec61850ReceiverConfigTest::iedAddressOverviewAndMissingRows()
{
    Iec61850NetworkConfigWidget widget;
    widget.setDualNetworkEnabled(true);
    widget.setIedRows({{"Both", "172.16.0.20", "172.17.0.20", true},
                       {"OnlyA", "172.16.0.21", {}, true},
                       {"Process", {}, {}, true}});
    auto *table = widget.findChild<QTableWidget *>("tbw_ied_addresses");
    QCOMPARE(table->columnCount(), 5);
    QVERIFY(!table->isColumnHidden(2));
    QVERIFY(!table->isColumnHidden(3));
    QCOMPARE(table->item(0, 2)->text(), QString("172.16.0.20"));
    QCOMPARE(table->item(0, 3)->text(), QString("172.17.0.20"));
    QVERIFY(table->item(1, 4)->text().contains("缺少 B"));
    for (int row = 0; row < 3; ++row)
        QVERIFY(!table->isRowHidden(row));
    QVERIFY(!(table->item(2, 0)->flags() & Qt::ItemIsUserCheckable));
    QCOMPARE(table->item(2, 0)->checkState(), Qt::Unchecked);
    QCOMPARE(widget.selectedIedNames(), QStringList({"Both", "OnlyA"}));
    widget.findChild<QRadioButton *>("rdo_network_b")->click();
    QVERIFY(widget.findChild<QLabel *>("lbl_local_title")->text().contains("B 网"));
    QCOMPARE(widget.selectedVisibleIedNames(), QStringList({"Both"}));
    widget.setDualNetworkEnabled(false); // 返回单 A 网，仍保留行和选择。
    QVERIFY(!widget.useBNetwork());
    QVERIFY(table->isColumnHidden(3));
    QCOMPARE(widget.selectedVisibleIedNames(), QStringList({"Both", "OnlyA"}));
    widget.setIedRows({});
    QCOMPARE(table->rowCount(), 0);
    QVERIFY(widget.findChild<QLabel *>("lbl_ied_hint")->text().contains("请先导入 SCD"));
}

void Iec61850ReceiverConfigTest::iedSearchPreservesServiceSelection()
{
    Iec61850NetworkConfigWidget widget;
    widget.setDualNetworkEnabled(true);
    widget.setIedRows({{"First", "172.16.0.20", "172.17.0.20", true},
                       {"Second", "172.16.0.21", "172.17.0.21", true}});
    auto *search = widget.findChild<QLineEdit *>("le_ied_search");
    auto *table = widget.findChild<QTableWidget *>("tbw_ied_addresses");
    search->setText("no-match");
    QCOMPARE(widget.visibleIedCount(), 0);
    QCOMPARE(widget.selectedIedNames().size(), 2);
    QCOMPARE(widget.selectedVisibleIedNames().size(), 2);
    QCOMPARE(widget.selectedVisibleIedIps().size(), 2);
    search->setText("first");
    QVERIFY(!table->isRowHidden(0));
    QVERIFY(table->isRowHidden(1));
    QVERIFY(widget.visibleIedAddressText().contains("172.17.0.20"));
    widget.findChild<QToolButton *>("btn_ied_clear_selection")->click();
    QVERIFY(widget.selectedIedNames().isEmpty()); // 清空包括隐藏项。
    widget.findChild<QToolButton *>("btn_ied_select_visible")->click();
    QCOMPARE(widget.selectedIedNames(), QStringList({"First"}));
    search->setText("172.17.0.21");
    widget.findChild<QToolButton *>("btn_ied_select_visible")->click();
    QCOMPARE(widget.selectedIedNames(), QStringList({"First", "Second"}));
    widget.setDualNetworkEnabled(false);
    QCOMPARE(widget.selectedVisibleIedNames().size(), 2);
    QCOMPARE(widget.selectedVisibleIedIps(), QStringList({"172.16.0.20", "172.16.0.21"}));
}

void Iec61850ReceiverConfigTest::networkOverviewTracksCurrentDraft()
{
    Iec61850NetworkConfigWidget widget;
    widget.setNetworkCards({"eth0", "eth1"});
    const Iec61850NetworkSettings a{"eth0", "172.16.0.100", "255.255.255.0", {}};
    const Iec61850NetworkSettings b{"eth1", "172.17.0.100", "255.255.255.0", {}};
    widget.setFields(a);
    widget.setNetworkOverview(a, b);
    widget.setDualNetworkEnabled(true);
    auto *summary = widget.findChild<QLabel *>("lbl_network_overview");
    QVERIFY(summary->text().contains(a.ip));
    QVERIFY(summary->text().contains(b.ip));
    widget.findChild<QLineEdit *>("le_ip")->setText("172.16.0.101");
    QVERIFY(summary->text().contains("172.16.0.101"));
    QVERIFY(summary->text().contains(b.ip));
    QVERIFY(summary->text().contains("草稿"));
    widget.setNetworkCards({"eth0"});
    QVERIFY(summary->text().contains("网卡未检测到"));
    widget.setNetworkOverview({}, {});
    QVERIFY(summary->text().contains("未填写"));
}

void Iec61850ReceiverConfigTest::incompleteDualSelectionStillFailsPlan()
{
    Iec61850NetworkConfigWidget widget;
    widget.setDualNetworkEnabled(true);
    widget.setIedRows({{"Complete", "172.16.0.20", "172.17.0.20", true},
                       {"Incomplete", "172.16.0.21", {}, true}});
    widget.findChild<QLineEdit *>("le_ied_search")->setText("172.17.0.20");
    QVERIFY(widget.findChild<QTableWidget *>("tbw_ied_addresses")->isRowHidden(1));
    ReceiverNetworkPlan plan;
    const QString error = ReceiverNetworkPlanPolicy::build(exampleConfig(),
        {"eth0", "172.16.0.100", "255.255.255.0", {}},
        {"eth1", "172.17.0.100", "255.255.255.0", {}}, false, true,
        widget.iedRows(), &plan);
    QVERIFY(!error.isEmpty());
    QVERIFY(error.contains("Incomplete"));
}

QTEST_MAIN(Iec61850ReceiverConfigTest)
#include "iec61850receiverconfigtest.moc"
