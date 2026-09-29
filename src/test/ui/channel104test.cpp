#include "ui_mainwindow.h"
#include "app/mainwindowcontrollerbindings.h"
#include "ui/controllers/networkconfigcontroller.h"
#include "ui/controllers/receivernetworkapplycontroller.h"
#include "ui/controllers/channelconfigcontroller.h"
#include "ui/context/projectuicontext.h"
#include "simulation/ui/simu104controller.h"
#include "store/facade/dbmanager.h"
#include <QtTest>
#include <QSettings>
#include "ui/theme/thememanager.h"
#include "ui/pages/network/iec61850receiverconfigwidget.h"
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QFile>
#include <QMessageBox>
#include <QTimer>
#include <memory>

namespace {
class TestProjectContext final : public ProjectUiContext
{
public:
    QString projectMode() const override { return "station_remote_check"; }
    QString projectDir() const override { return DBManager::instance().currentProjectDir(); }
    int projectId() const override { return DBManager::instance().currentProjectId(); }
    void setProjectId(int) override {}
    QString scdFile() const override { return {}; }
    void setScdFile(const QString &) override {}
    QString rcdFile() const override { return {}; }
    void setRcdFile(const QString &) override {}
    QString excelFile() const override { return {}; }
    void setExcelFile(const QString &) override {}
    QString cimeFile() const override { return {}; }
    void setCimeFile(const QString &) override {}
};

}

class Channel104Test : public QObject
{
    Q_OBJECT
private slots:
    void fourChannelConfiguration();
    void fourConnectionsUseOnlyCurrentData();
    void channelPagePresentation();
    void init();
    void cleanup();
    void savesWithoutLocalNetworkOrProbe();
    void protocolParametersCollapseAndSummary();
    void network61850OverviewPreservesBothDrafts();
    void validatesRemoteParameters_data();
    void validatesRemoteParameters();
    void activeChannelDisablesReconnect();
    void formalConnectionIgnoresStoredLocalAddress();
private:
    QTemporaryDir m_directory;
    std::unique_ptr<QWidget> m_window;
    Ui::MainWindow m_ui;
    TestProjectContext m_context;
    std::unique_ptr<NetworkConfigController> m_network;
    std::unique_ptr<ChannelConfigController> m_channel;
};

void Channel104Test::init()
{
    QVERIFY(m_directory.isValid());
    QFile project(m_directory.filePath("project.db"));
    QVERIFY(project.open(QIODevice::WriteOnly));
    project.close();
    QVERIFY(DBManager::instance().openProject(m_directory.path()));
    QVERIFY(DBManager::instance().ensureProject("104 test", "", "station_remote_check") > 0);
    m_window = std::make_unique<QWidget>();
    m_ui.setupUi(m_window.get());
    m_network = std::make_unique<NetworkConfigController>(MainWindowControllerBindings::networkConfig(m_ui), m_window.get());
    m_channel = std::make_unique<ChannelConfigController>(MainWindowControllerBindings::channelConfig(m_ui),
        m_window.get(), &m_context, m_network.get());
    m_network->init();
    m_ui.le_104_remote_ip->setText("127.0.0.1");
    m_ui.le_104_remote_port->setText("2404");
    m_ui.le_104_asdu->setText("1");
    m_ui.le_104_timeout->setText("3000");
}

void Channel104Test::cleanup()
{
    m_channel.reset();
    m_network.reset();
    m_window.reset();
    DBManager::instance().closeProject();
    DBManager::instance().closeConfig();
}

void Channel104Test::protocolParametersCollapseAndSummary()
{
    auto *button = m_ui.btn_104_protocol_parameters;
    auto *panel = m_ui.w_104_protocol_parameters;
    QVERIFY(panel->isHidden());
    QCOMPARE(m_ui.lbl_104_protocol_arrow->text(), QStringLiteral("▾"));
    QVERIFY(!button->isChecked());
    QVERIFY(!panel->isAncestorOf(m_ui.le_104_remote_ip));
    QCOMPARE(button->accessibleName(), QStringLiteral("协议配置"));
    button->click();
    QCOMPARE(m_ui.lbl_104_protocol_arrow->text(), QStringLiteral("▴"));
    QVERIFY(!panel->isHidden());
    m_ui.le_104_remote_port->setText("2405");
    QCOMPARE(button->accessibleName(), QStringLiteral("协议配置 · 已修改"));
    button->click();
    QCOMPARE(m_ui.lbl_104_protocol_arrow->text(), QStringLiteral("▾"));
    QCOMPARE(m_ui.lbl_104_protocol_title->text(), button->accessibleName());
    QVERIFY(panel->isHidden());
    QCOMPARE(m_ui.le_104_remote_port->text(), QStringLiteral("2405"));
    const int id = DBManager::instance().currentProjectId();
    QVERIFY(m_channel->saveSection104(id).isEmpty());
    m_ui.le_104_remote_port->setText("2404");
    QCOMPARE(button->accessibleName(), QStringLiteral("协议配置"));
    m_channel->loadIec104ConfigToUi(id);
    QCOMPARE(button->accessibleName(), QStringLiteral("协议配置 · 已修改"));
    QVERIFY(panel->isHidden());
    m_ui.le_104_remote_port->setText("2404");
    m_ui.cmb_104_sco_format->setCurrentIndex(1);
    QCOMPARE(button->accessibleName(), QStringLiteral("协议配置 · 已修改"));
    m_ui.cmb_104_sco_format->setCurrentIndex(0);
    QCOMPARE(button->accessibleName(), QStringLiteral("协议配置"));
}

void Channel104Test::savesWithoutLocalNetworkOrProbe()
{
    QVERIFY(!m_window->findChild<QLineEdit *>("le_104_ip"));
    QVERIFY(!m_window->findChild<QComboBox *>("cmb_104_netcard"));
    QVERIFY(!m_window->findChild<QPushButton *>("btn_conntest_104"));
    QVERIFY(!m_window->findChild<QLabel *>("lbl_conntest_104"));
    QVERIFY(!m_window->findChild<QToolButton *>("btn_dhcp_104_netcard"));
    QVERIFY(m_ui.btn_netconfig_104->isEnabled());
    const int id = DBManager::instance().currentProjectId();
    Iec104Config previous;
    previous.ip = "192.0.2.200";
    previous.netcard = "missing-interface";
    previous.mask = "255.255.255.0";
    previous.gateway = "192.0.2.1";
    QVERIFY(DBManager::instance().saveIec104Config(id, previous));
    QVERIFY(m_channel->saveSection104(id).isEmpty());
    const auto saved = DBManager::instance().loadIec104Config(id);
    QCOMPARE(saved.remoteIp, QStringLiteral("127.0.0.1"));
    QCOMPARE(saved.remotePort, 2404);
    QVERIFY(saved.ip.isEmpty());
    QVERIFY(saved.netcard.isEmpty());
    QVERIFY(saved.mask.isEmpty());
    QVERIFY(saved.gateway.isEmpty());
    m_ui.le_104_remote_ip->clear();
    m_channel->loadIec104ConfigToUi(id);
    QCOMPARE(m_ui.le_104_remote_ip->text(), saved.remoteIp);
    QVERIFY(m_ui.btn_netconfig_104->isEnabled());
}

void Channel104Test::validatesRemoteParameters_data()
{
    QTest::addColumn<QString>("field");
    QTest::addColumn<QString>("value");
    QTest::addColumn<bool>("valid");
    QTest::newRow("empty-ip") << "le_104_remote_ip" << "" << false;
    QTest::newRow("invalid-ip") << "le_104_remote_ip" << "256.1.1.1" << false;
    QTest::newRow("partial-ip") << "le_104_remote_ip" << "127.0.0." << false;
    QTest::newRow("zero-port") << "le_104_remote_port" << "0" << false;
    QTest::newRow("large-port") << "le_104_remote_port" << "65536" << false;
    QTest::newRow("min-port") << "le_104_remote_port" << "1" << true;
    QTest::newRow("max-port") << "le_104_remote_port" << "65535" << true;
    QTest::newRow("zero-asdu") << "le_104_asdu" << "0" << false;
    QTest::newRow("max-asdu") << "le_104_asdu" << "65535" << true;
    QTest::newRow("low-timeout") << "le_104_timeout" << "99" << false;
    QTest::newRow("min-timeout") << "le_104_timeout" << "100" << true;
    QTest::newRow("max-timeout") << "le_104_timeout" << "60000" << true;
}

void Channel104Test::validatesRemoteParameters()
{
    QFETCH(QString, field);
    QFETCH(QString, value);
    QFETCH(bool, valid);
    const int id = DBManager::instance().currentProjectId();
    QVERIFY(m_channel->saveSection104(id).isEmpty());
    m_window->findChild<QLineEdit *>(field)->setText(value);
    QTimer closeDialog;
    connect(&closeDialog, &QTimer::timeout, this, [] {
        if (auto *dialog = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
            dialog->accept();
    });
    closeDialog.start(10);
    QCOMPARE(m_channel->saveSection104(id).isEmpty(), valid);
    QCOMPARE(m_ui.btn_104_protocol_parameters->isChecked(),
             !valid && field != QStringLiteral("le_104_remote_ip"));
    QCOMPARE(m_ui.w_104_protocol_parameters->isHidden(),
             valid || field == QStringLiteral("le_104_remote_ip"));
    if (!valid) {
        const auto saved = DBManager::instance().loadIec104Config(id);
        QCOMPARE(saved.remoteIp, QStringLiteral("127.0.0.1"));
        QCOMPARE(saved.remotePort, 2404);
        QCOMPARE(saved.asdu, 1);
        QCOMPARE(saved.timeout, 3000);
    }
}



void Channel104Test::activeChannelDisablesReconnect()
{
    m_network->setChannelActive(0, true);
    QVERIFY(!m_ui.btn_netconfig_104->isEnabled());
    m_network->updateChannelConnStatus(0, "已连接");
    m_ui.le_104_remote_ip->setText("127.0.0.2");
    QCOMPARE(m_ui.lbl_connstatus_104->text(), QStringLiteral("已连接"));
    QVERIFY(!m_ui.btn_netconfig_104->isEnabled());
    m_network->setChannelActive(0, false);
    QVERIFY(m_ui.btn_netconfig_104->isEnabled());
}


void Channel104Test::formalConnectionIgnoresStoredLocalAddress()
{
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    auto &db = DBManager::instance();
    Iec104Config config;
    config.remoteIp = "127.0.0.1";
    config.remotePort = server.serverPort();
    config.ip = "192.0.2.200"; // 本机没有此地址；旧行为会导致绑定失败。
    config.netcard = "missing-interface";
    QVERIFY(db.saveIec104Config(db.currentProjectId(), config));
    Simu104Controller simulation(MainWindowControllerBindings::simu104(m_ui), m_window.get());
    simulation.init();
    simulation.connectChannel();
    QTRY_VERIFY_WITH_TIMEOUT(server.hasPendingConnections(), 5000);
    std::unique_ptr<QTcpSocket> peer(server.nextPendingConnection());
    QCOMPARE(peer->peerAddress().toIPv4Address(), QHostAddress(QHostAddress::LocalHost).toIPv4Address());
    QCOMPARE(m_ui.lbl_simu104_ip->text(), QStringLiteral("系统自动选路"));
    // 回环端只接受 TCP，并未完成 STARTDT；不得显示正式 104 已连接。
    QVERIFY(!simulation.isClientConnected());
    QTRY_VERIFY(peer->bytesAvailable() >= 6);
    QCOMPARE(peer->read(6), QByteArray::fromHex("680407000000"));
    peer->write(QByteArray::fromHex("68040b000000"));
    peer->flush();
    QTRY_VERIFY(simulation.isClientConnected());
    simulation.shutdown();
}

void Channel104Test::network61850OverviewPreservesBothDrafts()
{
    auto *widget = m_ui.w_61850_network_config;
    auto *row = widget->findChild<QHBoxLayout *>("hl_ied_selection");
    QVERIFY(row);
    QCOMPARE(row->indexOf(widget->findChild<QLineEdit *>("le_ied_search")), 0);
    auto *toggle = widget->findChild<QToolButton *>("btn_ied_select_visible");
    QCOMPARE(toggle->toolButtonStyle(), Qt::ToolButtonTextOnly);
    QVERIFY(widget->findChild<QToolButton *>("btn_ied_clear_selection")->isHidden());
    widget->setNetworkCards({"eth0", "eth1"});
    m_network->setNetSlots({"eth0", "172.16.0.100", "255.255.255.0", {}},
                           {"eth1", "172.17.0.100", "255.255.255.0", {}});
    m_network->applyNetSlotToUi(false);
    widget->setDualNetworkEnabled(true);
    auto *ip = widget->findChild<QLineEdit *>("le_ip");
    ip->setText("172.16.0.101");
    widget->findChild<QRadioButton *>("rdo_network_b")->click();
    QCOMPARE(ip->text(), QString("172.17.0.100"));
    ip->setText("172.17.0.102");
    widget->findChild<QRadioButton *>("rdo_network_a")->click();
    QCOMPARE(ip->text(), QString("172.16.0.101"));
    const auto summary = widget->findChild<QLabel *>("lbl_network_overview")->text();
    QVERIFY(summary.contains("172.16.0.101"));
    QVERIFY(summary.contains("172.17.0.102"));
    QCOMPARE(m_network->netSlotB().ip, QString("172.17.0.102"));
    m_network->updateChannelConnStatus(2, "等待 Client 连接");
    ip->setText("172.16.0.103");
    QCOMPARE(m_ui.lbl_connstatus_61850->text(), QStringLiteral("等待 Client 连接"));
    QVERIFY(m_ui.lbl_networkoperation_61850->text().contains("尚未应用"));
    auto *apply = m_window->findChild<ReceiverNetworkApplyController *>();
    QVERIFY(apply);
    emit apply->stateChanged(QStringLiteral("未就绪：B 网地址冲突"));
    QVERIFY(m_ui.lbl_networkoperation_61850->text().contains("B 网地址冲突"));
    QCOMPARE(m_ui.lbl_connstatus_61850->text(), QStringLiteral("等待 Client 连接"));
}

void Channel104Test::fourChannelConfiguration()
{
    const auto view = MainWindowControllerBindings::channelConfig(m_ui);
    for (int i = 0; i < 4; ++i) {
        view.channelEnabled[i]->setChecked(true);
        view.channelAddresses[i]->setText(QStringLiteral("127.0.0.%1").arg(i + 1));
    }
    m_ui.cmb_104_active_channel->setCurrentIndex(2);
    const int id = DBManager::instance().currentProjectId();
    QVERIFY(m_channel->saveSection104(id).isEmpty());
    const auto config = DBManager::instance().loadIec104Config(id);
    QCOMPARE(config.channels.size(), 4);
    QCOMPARE(config.activeChannel, 2);
    QCOMPARE(config.remoteIp, QStringLiteral("127.0.0.3"));
    view.channelAddresses[1]->setText("127.0.0.1");
    QVERIFY(!m_channel->saveSection104(id).isEmpty());
    m_channel->loadIec104ConfigToUi(id);
    QCOMPARE(view.channelAddresses[1]->text(), QStringLiteral("127.0.0.2"));
    view.channelEnabled[2]->setChecked(false);
    QVERIFY(!m_channel->saveSection104(id).isEmpty());
    m_ui.cmb_104_active_channel->setCurrentIndex(0);
    view.channelAddresses[2]->setText("invalid disabled draft");
    QVERIFY(m_channel->saveSection104(id).isEmpty());
}

void Channel104Test::fourConnectionsUseOnlyCurrentData()
{
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::AnyIPv4, 0));
    Iec104Config config;
    config.remotePort = server.serverPort();
    config.activeChannel = 2;
    config.remoteIp = "127.0.0.3";
    for (int i = 0; i < 4; ++i)
        config.channels.append({QStringLiteral("127.0.0.%1").arg(i + 1), true});
    QVERIFY(DBManager::instance().saveIec104Config(DBManager::instance().currentProjectId(), config));
    Simu104Controller simulation(MainWindowControllerBindings::simu104(m_ui), m_window.get());
    simulation.init();
    QSignalSpy states(&simulation, &Simu104Controller::channelStateChanged);
    QSignalSpy points(&simulation, &Simu104Controller::yxReceived);
    simulation.connectChannel();
    QList<QTcpSocket *> peers;
    QTRY_VERIFY_WITH_TIMEOUT(([&] {
        while (server.hasPendingConnections()) peers.append(server.nextPendingConnection());
        return peers.size() == 4;
    })(), 5000);
    for (auto *peer : peers) {
        QTRY_VERIFY(peer->bytesAvailable() >= 6);
        QCOMPARE(peer->read(6), QByteArray::fromHex("680407000000"));
        peer->write(QByteArray::fromHex("68040b000000"));
        peer->flush();
    }
    QTRY_VERIFY(simulation.isClientConnected());
    QTRY_VERIFY(states.count() >= 8);
    for (auto *peer : peers) {
        peer->write(QByteArray::fromHex("680e0000000001010300010001000001"));
        peer->flush();
    }
    QTRY_COMPARE(points.count(), 1);
    QTest::qWait(100);
    QCOMPARE(points.count(), 1);
    QTcpSocket *current = nullptr;
    for (auto *peer : peers)
        if (peer->localAddress().toIPv4Address() == QHostAddress("127.0.0.3").toIPv4Address())
            current = peer;
    QVERIFY(current);
    for (auto *peer : peers) peer->readAll();
    QVERIFY(simulation.sendRemoteControl(1, true));
    QTRY_VERIFY(current->bytesAvailable() > 0);
    for (auto *peer : peers)
        if (peer != current) QCOMPARE(peer->bytesAvailable(), qint64(0));
    current->disconnectFromHost();
    QTRY_VERIFY(!simulation.isClientConnected());
    QVERIFY(simulation.anyChannelActive());
    QVERIFY(m_ui.btn_simu104_disconnect->isEnabled());
    QVERIFY(!m_ui.btn_simu104_connect->isEnabled());
    QVERIFY(!simulation.sendRemoteControl(1, true)); // 不得自动改投其他已连接远动机。
    m_ui.btn_simu104_disconnect->click();
    QTRY_VERIFY(!simulation.anyChannelActive());
    simulation.shutdown();
}

void Channel104Test::channelPagePresentation()
{
    auto *network = m_ui.w_61850_network_config;
    QVERIFY(network->findChild<QWidget *>("w_network_details")->isHidden());
    network->setIedRows({{"IED1", "192.0.2.11", {}, true}, {"IED2", "192.0.2.12", {}, true}});
    auto *toggle = network->findChild<QToolButton *>("btn_ied_select_visible");
    QCOMPARE(toggle->text(), QStringLiteral("全不选"));
    toggle->click();
    QVERIFY(network->selectedIedNames().isEmpty());
    QCOMPARE(toggle->text(), QStringLiteral("全选"));
    network->findChild<QLineEdit *>("le_ied_search")->setText("IED1");
    toggle->click();
    QCOMPARE(network->selectedIedNames().size(), 2); // 全选不受搜索隐藏影响。
    auto *receiver = m_ui.w_61850_receiver_config;
    QCOMPARE(receiver->configuration().receivers.size(), 2);
    QCOMPARE(receiver->configuration().receivers.at(1).role, QStringLiteral("backend"));
    QVERIFY(receiver->findChild<QWidget *>("w_receiver_cards"));
    receiver->setInterfaces({"eth0", "eth1"});
    receiver->setTimeSyncConfiguration({true, "192.0.2.100", "eth1"});
    QCOMPARE(receiver->timeSyncConfiguration().interfaceName, QStringLiteral("eth1"));
    if (qEnvironmentVariableIsSet("PMG_CHANNEL_SCREENSHOT")) {
        QSettings settings(m_directory.filePath("theme.ini"), QSettings::IniFormat);
        ThemeManager theme(*qApp, settings);
        QVERIFY(theme.setTheme(AppTheme::Light));
        auto *page = m_ui.page_channel_config;
        auto *parent = page->parentWidget();
        page->setParent(nullptr);
        page->resize(1920, 850);
        page->show();
        QTest::qWait(50);
        QVERIFY(page->grab().save(qEnvironmentVariable("PMG_CHANNEL_SCREENSHOT")));
        page->hide();
        page->setParent(parent);
    }
}

QTEST_MAIN(Channel104Test)
#include "channel104test.moc"
