#include "core/iec61850clientreadinesspolicy.h"
#include "core/iec61850receiverconfig.h"
#include "ui/iec61850receiverconfigwidget.h"

#include <QComboBox>
#include <QPushButton>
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
