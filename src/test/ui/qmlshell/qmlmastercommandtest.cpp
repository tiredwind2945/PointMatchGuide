#include "test/projectdata/qmlimportfixture.h"
#include "ui/qml/importpagestate.h"
#include "ui/qml/networkpagestate.h"
#include "ui/qml/masterstationmonitor.h"
#include "ui/qml/masterstationdiagnostics.h"
#include "ui/qml/masterstationcommandstate.h"
#include "store/configuration/channelconfigstore.h"
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include <QQuickStyle>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QQuickItem>
#include "ui/qml/workflowstate.h"

class CommandPeer final : public QObject
{
public:
    QTcpServer server;
    QPointer<QTcpSocket> socket;
    QByteArray buffer;
    QList<QByteArray> commands, frames;
    int sequence = 0;
    CommandPeer()
    {
        connect(&server, &QTcpServer::newConnection, this, [this] {
            socket = server.nextPendingConnection();
            connect(socket, &QTcpSocket::readyRead, this, [this] {
                buffer += socket->readAll();
                while (buffer.size() >= 2 && buffer.size() >= quint8(buffer[1])+2) {
                    const auto frame = buffer.left(quint8(buffer[1])+2); buffer.remove(0, frame.size());
                    frames.append(frame);
                    if (frame == QByteArray::fromHex("680413000000")) socket->write(QByteArray::fromHex("680423000000"));
                    else if (frame == QByteArray::fromHex("680443000000")) socket->write(QByteArray::fromHex("680483000000"));
                    else if (frame == QByteArray::fromHex("680407000000")) socket->write(QByteArray::fromHex("68040b000000"));
                    else if (frame.size() > 6 && !(quint8(frame[2]) & 1)) commands.append(frame);
                }
            });
        });
    }
    void acknowledge(QByteArray frame, int cot = 7)
    {
        const int ack = (quint8(frame[2]) | (quint8(frame[3])<<8)) + 2;
        frame[2] = char(sequence*2); frame[3] = char((sequence*2)>>8); ++sequence;
        frame[4] = char(ack); frame[5] = char(ack>>8); frame[8] = char(cot);
        socket->write(frame); socket->flush();
    }
};

class QmlMasterCommandTest final : public QObject
{
    Q_OBJECT
    static QQuickItem *find(QQuickItem *root, const QString &name)
    {
        if (root->objectName() == name) return root;
        for (auto *child : root->childItems()) if (auto *found = find(child, name)) return found;
        return nullptr;
    }
private slots:
    void initTestCase() { QStandardPaths::setTestModeEnabled(true); QQuickStyle::setStyle("Basic"); }
    void diagnosticsAndLinkOperations()
    {
        ProjectFixture f; QVERIFY(f.init());
        ProjectStore files; files.setDatabase(f.db);
        PointTableStore points; points.setDatabase(f.db);
        QVERIFY(files.saveProjectFile(4, "1", "master.xlsx", f.master()) > 0);
        QVERIFY(points.saveMasterPoint(1, 1, "signal", "", 1, 7, 1) > 0);
        ChannelConfigStore config; config.setDatabase(f.db); config.createTables();
        QSqlQuery query(f.db); QVERIFY(query.exec("UPDATE project SET point_match_mode='master_station_simulation'"));
        ImportPageState imports; imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        auto *network = qobject_cast<NetworkPageState *>(imports.network()); QTRY_VERIFY(network->ready());
        auto *monitor = qobject_cast<MasterStationMonitor *>(imports.masterMonitor());
        auto *diagnostics = qobject_cast<MasterStationDiagnostics *>(monitor->diagnostics()); QVERIFY(diagnostics);
        monitor->operate("clock"); QVERIFY(monitor->message().contains("连接"));
        CommandPeer peer; QVERIFY(peer.server.listen(QHostAddress::LocalHost, 0));
        network->setField("port104", peer.server.serverPort());
        for (int i=0; i<4; ++i) network->setChannel(i, i==0, "127.0.0.1");
        network->connect104(); QTRY_VERIFY(monitor->connected());
        diagnostics->filter("TX", "68 04 07 00 00 00"); QTRY_COMPARE(diagnostics->table()->rowCount(), 1);
        diagnostics->filter("RX", "68 04 0B 00 00 00"); QTRY_COMPARE(diagnostics->table()->rowCount(), 1);
        monitor->interrogate(); QTRY_COMPARE(peer.commands.size(), 1); QCOMPARE(quint8(peer.commands[0][6]), quint8(100));
        monitor->interrogate(); QVERIFY(monitor->message().contains("未提交")); QCOMPARE(peer.commands.size(), 1);
        monitor->operate("unknown"); QVERIFY(monitor->message().contains("不支持"));
        monitor->operate("clock"); QTRY_COMPARE(peer.commands.size(), 2); QCOMPARE(quint8(peer.commands[1][6]), quint8(103));
        QCOMPARE(peer.commands[1].size(), 22); // CP56Time2a, seven bytes.
        monitor->operate("test"); QTRY_VERIFY(peer.frames.contains(QByteArray::fromHex("680443000000")));
        diagnostics->filter("RX", "68 04 83 00 00 00"); QTRY_COMPARE(diagnostics->table()->rowCount(), 1);
        monitor->operate("reset"); QTRY_VERIFY(peer.frames.contains(QByteArray::fromHex("680413000000")));
        QTRY_COMPARE(peer.frames.count(QByteArray::fromHex("680407000000")), 2); QTRY_VERIFY(monitor->connected());
        diagnostics->filter("事件", "复位"); QTRY_VERIFY(diagnostics->table()->rowCount()>0);
        diagnostics->filter("", "");
        WorkflowState workflow; QTRY_VERIFY(imports.workflowNavigation().at(3).toMap().value("available").toBool()); workflow.setNavigation(imports.workflowNavigation());workflow.setCurrentPage(3); QQmlApplicationEngine engine; QList<QQmlError> warnings;
        connect(&engine, &QQmlApplicationEngine::warnings, &engine, [&](const QList<QQmlError> &items) { warnings += items; });
        engine.setInitialProperties({{"imports", QVariant::fromValue(&imports)}, {"workflow", QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml")); QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first()); QVERIFY(window);
        auto *button = find(window->contentItem(), "btn_master_diagnostics"); QVERIFY(button); QVERIFY(QMetaObject::invokeMethod(button, "clicked"));
        auto *list = find(window->contentItem(), "list_master_records"); QVERIFY(list); QTRY_VERIFY(list->isVisible());
        QTest::qWait(100); workflow.setTheme(2); QCoreApplication::processEvents();
        const auto capture = qEnvironmentVariable("PMG_QML_DIAGNOSTICS_CAPTURE");
        if (!capture.isEmpty()) { workflow.setTheme(0); window->resize(1920, 1000); QTest::qWait(100); QVERIFY(window->grabWindow().save(capture)); }
        QVERIFY2(warnings.isEmpty(), warnings.isEmpty() ? "" : qPrintable(warnings.first().toString()));
        auto *clear = find(window->contentItem(), "btn_master_clear_records"); QVERIFY(clear);
        QVERIFY(QMetaObject::invokeMethod(clear, "clicked")); QCOMPARE(diagnostics->count(), 0);
        network->disconnect104(); QTRY_VERIFY(!monitor->connected()); QTRY_VERIFY(diagnostics->count()>0);
        const auto count = peer.frames.size(); monitor->operate("test"); QCOMPARE(peer.frames.size(), count);
        imports.closeProject(); QVERIFY(!imports.hasProject()); QCOMPARE(diagnostics->count(), 0);
    }
    void commands_data()
    {
        QTest::addColumn<bool>("setpoint");
        QTest::newRow("remote-control") << false;
        QTest::newRow("setpoint") << true;
    }
    void commands()
    {
        QFETCH(bool, setpoint);
        ProjectFixture f; QVERIFY(f.init());
        ProjectStore files; files.setDatabase(f.db);
        PointTableStore points; points.setDatabase(f.db);
        QVERIFY(files.saveProjectFile(4, "1", "master.xlsx", f.master()) > 0);
        QVERIFY(points.saveMasterPoint(1, 1, "signal", "", 1, 7, 1) > 0);
        ChannelConfigStore config; config.setDatabase(f.db); config.createTables();
        QSqlQuery query(f.db); QVERIFY(query.exec("UPDATE project SET point_match_mode='master_station_simulation'"));
        ImportPageState imports; imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        auto *network = qobject_cast<NetworkPageState *>(imports.network()); QTRY_VERIFY(network->ready());
        auto *monitor = qobject_cast<MasterStationMonitor *>(imports.masterMonitor());
        auto *state = qobject_cast<MasterStationCommandState *>(monitor->commands()); QVERIFY(state);
        state->execute(); QVERIFY(!state->busy()); QVERIFY(state->message().contains("连接"));
        CommandPeer peer; QVERIFY(peer.server.listen(QHostAddress::LocalHost, 0));
        network->setField("port104", peer.server.serverPort()); network->setField("timeout", 1000);
        for (int i=0; i<4; ++i) network->setChannel(i, i==0, "127.0.0.1");
        network->connect104(); QTRY_VERIFY(state->connected());
        WorkflowState workflow; QTRY_VERIFY(imports.workflowNavigation().at(3).toMap().value("available").toBool()); workflow.setNavigation(imports.workflowNavigation());workflow.setCurrentPage(3);
        QQmlApplicationEngine engine; QList<QQmlError> warnings;
        connect(&engine, &QQmlApplicationEngine::warnings, &engine, [&](const QList<QQmlError> &items) { warnings += items; });
        engine.setInitialProperties({{"imports", QVariant::fromValue(&imports)}, {"workflow", QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml")); QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first()); QVERIFY(window);
        auto *panel = find(window->contentItem(), "btn_master_commands"); QVERIFY(panel);
        QVERIFY(QMetaObject::invokeMethod(panel, "clicked"));
        auto *execute = find(window->contentItem(), "btn_master_execute"); QVERIFY(execute); QVERIFY(!execute->isEnabled());
        auto *input = find(window->contentItem(), "le_master_command_ioa"); QVERIFY(input);
        auto *dialog = window->findChild<QObject *>("dlg_master_preset"); QVERIFY(dialog);
        const QString value = setpoint ? "12.5" : "1";
        for (const auto &invalid : {QString("0"), QString("-1"), QString("16777216"), QString("1.5"), QString("abc")}) {
            state->requestPreset(setpoint, invalid, value, false); QVERIFY(!state->awaitingConfirmation()); QVERIFY(!state->busy());
        }
        state->requestPreset(setpoint, "16777215", value, true); QVERIFY(!state->awaitingConfirmation());
        state->requestPreset(setpoint, "7", setpoint ? "NaN" : "2", false); QVERIFY(!state->awaitingConfirmation());
        state->requestPreset(setpoint, "7", "1e100", false); QVERIFY(!state->awaitingConfirmation());
        QCOMPARE(peer.commands.size(), 0);
        state->requestPreset(setpoint, "16752639", value, true); QVERIFY(state->awaitingConfirmation()); QVERIFY(state->summary().contains("16777215"));
        state->confirmPreset(false);
        state->requestPreset(setpoint, "7", value, true); QVERIFY(state->awaitingConfirmation()); QVERIFY(state->summary().contains("24583"));
        QTRY_VERIFY(dialog->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(dialog, "reject")); QVERIFY(!state->awaitingConfirmation()); QCOMPARE(peer.commands.size(), 0);
        state->requestPreset(setpoint, "7", value, true); state->confirmPreset(true);
        QVERIFY(state->busy()); QVERIFY(!state->prepared()); QTRY_COMPARE(peer.commands.size(), 1);
        const auto preset = peer.commands.last(); QCOMPARE(quint8(preset[6]), quint8(setpoint ? 50 : 45));
        QCOMPARE(preset.mid(12, 3), QByteArray::fromHex("076000"));
        QCOMPARE(quint8(preset.back()), quint8(setpoint ? 0x80 : 0x81));
        state->execute(); state->requestPreset(setpoint, "99", value, false); QCOMPARE(peer.commands.size(), 1);
        // A different IOA and sequenced callback cannot unlock this UI's command.
        network->currentClient()->commandFinished(setpoint ? 50 : 45, 99, true, "other", false);
        network->currentClient()->commandFinished(setpoint ? 50 : 45, 24583, true, "sequence", true);
        QVERIFY(state->busy()); QVERIFY(!state->prepared());
        peer.acknowledge(preset); QTRY_VERIFY(state->prepared()); QVERIFY(!state->busy());
        monitor->operate("reset"); QVERIFY(monitor->message().contains("撤销")); QVERIFY(state->prepared());
        QVERIFY(!peer.frames.contains(QByteArray::fromHex("680413000000")));
        QTRY_VERIFY(execute->isEnabled()); input->setProperty("text", "999");
        QVERIFY(QMetaObject::invokeMethod(execute, "clicked")); QVERIFY(!state->prepared()); QTRY_COMPARE(peer.commands.size(), 2);
        const auto execution = peer.commands.last();
        QCOMPARE(execution.mid(12, 3), preset.mid(12, 3));
        QCOMPARE(quint8(execution.back()), quint8(setpoint ? 0 : 1));
        if (setpoint) QCOMPARE(execution.mid(15, 4), preset.mid(15, 4));
        // Replayed selection confirmation must not complete execution.
        peer.acknowledge(preset); QTest::qWait(30); QVERIFY(state->busy());
        peer.acknowledge(execution); QTRY_VERIFY(!state->busy()); QVERIFY(!state->prepared());
        state->execute(); QVERIFY(!state->busy()); QCOMPARE(peer.commands.size(), 2);
        state->requestPreset(setpoint, "9", value, false); state->confirmPreset(true); QTRY_COMPARE(peer.commands.size(), 3);
        peer.acknowledge(peer.commands.last()); QTRY_VERIFY(state->prepared());
        state->cancel(); QTRY_COMPARE(peer.commands.size(), 4); QCOMPARE(quint8(peer.commands.last()[8]), quint8(8));
        peer.acknowledge(peer.commands.last(), 9); QTRY_VERIFY(!state->busy()); QVERIFY(!state->prepared());
        // Negative acknowledgement never grants execution.
        state->requestPreset(setpoint, "11", value, false); state->confirmPreset(true); QTRY_COMPARE(peer.commands.size(), 5);
        peer.acknowledge(peer.commands.last(), 0x47); QTRY_VERIFY(!state->busy()); QVERIFY(!state->prepared());
        state->requestPreset(setpoint, "12", value, false); state->confirmPreset(true); QTRY_COMPARE(peer.commands.size(), 6);
        QTRY_VERIFY_WITH_TIMEOUT(!state->busy(), 3000); QVERIFY(!state->prepared()); QVERIFY(state->message().contains("超时"));
        QCOMPARE(peer.commands.size(), 6); // No automatic retry.
        state->requestPreset(setpoint, "13", value, false); state->confirmPreset(true); QTRY_COMPARE(peer.commands.size(), 7);
        peer.acknowledge(peer.commands.last()); QTRY_VERIFY(state->prepared());
        state->execute(); QTRY_COMPARE(peer.commands.size(), 8);
        QTRY_VERIFY_WITH_TIMEOUT(!state->busy(), 3000); QVERIFY(!state->prepared());
        state->execute(); QCOMPARE(peer.commands.size(), 8);
        state->requestPreset(setpoint, "13", value, false); state->confirmPreset(true); QTRY_COMPARE(peer.commands.size(), 9);
        peer.acknowledge(peer.commands.last()); QTRY_VERIFY(state->prepared());
        state->requestPreset(setpoint, "14", value, false); QVERIFY(state->awaitingConfirmation());
        network->disconnect104(); QTRY_VERIFY(!state->connected());
        QVERIFY(!state->prepared()); QVERIFY(!state->awaitingConfirmation()); QVERIFY(!state->busy());
        state->confirmPreset(true); state->execute(); QCOMPARE(peer.commands.size(), 9);
        network->setField("activeChannel", 1); QVERIFY(!state->prepared());
        QTRY_VERIFY(!dialog->property("visible").toBool());
        workflow.setTheme(2); QCoreApplication::processEvents();
        QVERIFY2(warnings.isEmpty(), warnings.isEmpty() ? "" : qPrintable(warnings.first().toString()));
    }
};
QTEST_MAIN(QmlMasterCommandTest)
#include "qmlmastercommandtest.moc"
