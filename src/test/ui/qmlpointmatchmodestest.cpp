#include "test/projectdata/qmlimportfixture.h"
#include "ui/qml/states/importpagestate.h"
#include "ui/qml/states/accountstate.h"
#include "ui/qml/states/masterstationpointmatchstate.h"
#include "ui/qml/states/sequencemanualstate.h"
#include "ui/qml/states/preacceptancestate.h"
#include "ui/qml/states/reportpagestate.h"
#include "ui/qml/states/networkpagestate.h"
#include "ui/qml/states/workflowstate.h"
#include "pointmatch/common/core/pointmatchtransport.h"
#include "pointmatch/common/models/pointmatchtablemodel.h"
#include "pointmatch/masterstationpointmatch/store/masterstationpointmatchstore.h"
#include "pointmatch/masterstationsimulation/store/preacceptancestore.h"
#include "pointmatch/sequenceforwarding/store/sequenceforwardingstore.h"
#include "pointmatch/stationremotecheck/store/backendverificationstore.h"
#include "store/configuration/channelconfigstore.h"
#include "store/configuration/pointmatchconfigstore.h"
#include "pointmatch/report/pointmatchreportreader.h"
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlExpression>
#include <QQuickWindow>
#include <QQuickItem>
#include <QQuickStyle>
#include <QAbstractItemModelTester>
#include <QJSValue>
#include <QStandardPaths>
#include <QStyleHints>
#include <QTcpServer>
#include <QTcpSocket>
#include <QSignalSpy>
#include <QScopeGuard>
#include <QColor>
#include <QSet>
#include <QMetaMethod>
#include <QMetaProperty>
#include <memory>

class ModeTransport final : public PointMatchTransport
{
public:
    ModeTransport()
        : PointMatchTransport(nullptr)
    {
    }
    bool server = true, connected = true, receiver = true, current = false, accept = true, autoReply = true;
    bool disconnectGateTarget = false;
    int writes = 0;
    int address = 1;
    double measurement = 0;
    quint64 next = 1, pending = 0;
    QVariant pendingValue;
    QStringList requestedReferences;
    QSet<QString> unavailableReferences;
    QSet<QString> unavailableChannels;
    QSet<QString> disconnectedSendTargets;
    QSet<QString> disconnectedIeds;
    bool overrideChannels = false;
    QVariantList channelOverrides;
    QVariantList sessions;
    bool is104Connected() const override { return connected; }
    QVariantList acceptanceChannels() const override
    { return overrideChannels ? channelOverrides : PointMatchTransport::acceptanceChannels(); }
    int commonAddress() const override { return address; }
    bool is61850ServerRunning() const override { return server; }
    int clientCount() const override { return receiver ? 1 : 0; }
    bool hasRequiredReportReceivers() const override { return receiver; }
    QString receiverHint;
    QString masterReceiverIssue() const override { return receiverHint.isEmpty() ? PointMatchTransport::masterReceiverIssue() : receiverHint; }
    QVariantList mmsSessionSnapshot() const override { return sessions; }
    bool is61850PointReady(const QString&, int) const override { return server && receiver; }
    bool is61850PointChannelReady(const QString& ref, int) const override
    {
        if (!receiver || unavailableChannels.contains(ref)) return false;
        for (const auto &ied : disconnectedIeds) if (ref.startsWith(ied)) return false;
        return true;
    }
    bool readYXValue(const QString&, bool& v) const override
    {
        v = current;
        return accept;
    }
    bool simulateYX(const QString&, bool v, quint8, const QDateTime&) override
    {
        ++writes;
        if (accept)
            current = v;
        return accept;
    }
    bool simulateYC(const QString&, double v, quint8, const QDateTime&) override
    {
        ++writes;
        measurement = v;
        return accept;
    }
    bool sendRemoteControl(int, bool) override { return false; }
    bool sendSetpoint(int, double) override { return false; }
    PointMatchReadiness asyncPointReadiness(const QString& ref, int) const override
    {
        if (!server)
            return PointMatchReadiness::ServerStopped;
        if (ref.startsWith("Gate.LD0."))
            return PointMatchReadiness::Ready;
        if (unavailableReferences.contains(ref))
            return PointMatchReadiness::ReferenceUnavailable;
        if (!receiver) return PointMatchReadiness::ClientDisconnected;
        return disconnectedSendTargets.contains(ref) ? PointMatchReadiness::IedDisconnected : PointMatchReadiness::Ready;
    }
    quint64 requestUpdate(const QString& reference, int, const QVariant& v, const QDateTime&, quint8 = 0) override
    {
        ++writes;
        requestedReferences.append(reference);
        pending = next++;
        pendingValue = v;
        const auto id = pending;
        if (autoReply)
            QTimer::singleShot(0, this, [this, id] { reply(id); });
        return id;
    }
    void reply(quint64 id)
    {
        if (accept)
        {
            if (pendingValue.metaType().id() == QMetaType::Bool)
                current = pendingValue.toBool();
            else
                measurement = pendingValue.toDouble();
        }
        if (disconnectGateTarget && requestedReferences.last().startsWith("Gate.LD0.")) {
            if (pendingValue.toBool()) disconnectedIeds.insert("IED1");
            else disconnectedIeds.remove("IED1");
            emit channelStateChanged();
        }
        emit updateFinished(id, accept ? UpdateResult::Updated : UpdateResult::Rejected);
    }
    void cancelUpdate(quint64) override { } // Atomic update already started; actual result must settle.
};
class QmlPointMatchModesTest final : public QObject
{
    Q_OBJECT
    static bool hasText(QQuickItem* root, const QString& text)
    {
        if (root->property("text").toString() == text)
            return true;
        for (auto* child : root->childItems())
            if (hasText(child, text))
                return true;
        return false;
    }
    static QQuickItem* findVisualItem(QQuickItem* root, const QString& name)
    {
        if (!root->isVisible())
            return nullptr;
        if (root->objectName() == name)
            return root;
        for (auto* child : root->childItems())
            if (auto* item = findVisualItem(child, name))
                return item;
        return nullptr;
    }
    static bool clickButton(QQuickWindow* window, QQuickItem* button)
    {
        if (!button || !QTest::qWaitFor([&] {
            return button->isVisible() && button->isEnabled() && button->width() > 0 && button->height() > 0;
        }))
            return false;
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
            button->mapToScene(QPointF(button->width() / 2, button->height() / 2)).toPoint());
        return true;
    }
    static bool toggleExceptionFilter(QQuickWindow* window, QQuickItem* button,
        const QString& actionName)
    {
        auto* menu = window->findChild<QObject*>(button->objectName() + "_menu");
        if (!menu || !clickButton(window, button)
            || !QTest::qWaitFor([&] { return menu->property("opened").toBool(); }))
            return false;
        auto* category = qobject_cast<QQuickItem*>(menu->findChild<QObject*>(actionName));
        return clickButton(window, category)
            && QTest::qWaitFor([&] { return !menu->property("visible").toBool() && button->hasActiveFocus(); });
    }
    static bool isInside(QQuickItem* item, QQuickItem* parent)
    {
        while (item && item != parent) item = item->parentItem();
        return item == parent;
    }
    static bool configure(ProjectFixture& f, const QString& mode)
    {
        if (!f.init())
        {
            qWarning() << "fixture init failed";
            return false;
        }
        if (!f.importScd())
        {
            qWarning() << "fixture SCD failed";
            return false;
        }
        ChannelConfigStore channels;
        channels.setDatabase(f.db);
        channels.createTables();
        PointMatchConfigStore config;
        config.setDatabase(f.db);
        config.createTables();
        BackendVerificationStore backend;
        backend.setDatabase(f.db);
        backend.createTables();
        MasterStationPointMatchStore master;
        master.setDatabase(f.db);
        master.createTables();
        SequenceForwardingStore sequence;
        sequence.setDatabase(f.db);
        sequence.createTables();
        if (mode == "master_station_simulation")
        {
            PreAcceptanceStore acceptance;
            acceptance.setDatabase(f.db);
            if (!acceptance.createTables())
                return false;
        }
        QSqlQuery query(f.db);
        query.prepare("UPDATE project SET point_match_mode=?");
        query.addBindValue(mode);
        if (!query.exec())
            return false;
        IedStore ieds;
        ieds.setDatabase(f.db);
        const auto scd = ieds.loadAllScdPoints();
        if (scd.size() < 2)
        {
            qWarning() << "scd count" << scd.size();
            return false;
        }
        PointTableStore points;
        points.setDatabase(f.db);
        MappingStore maps;
        maps.setDatabase(f.db);
        for (int n = 0; n < 2; ++n)
        {
            const int type = n + 1;
            auto p = scd[n];
            query.prepare("UPDATE scd_point SET point_type=? WHERE id=?");
            query.addBindValue(type);
            query.addBindValue(p.id);
            if (!query.exec())
                return false;
            const int id = points.saveRcdPoint(
                1, 1, 7 + n, type, "RCD" + QString::number(type), "", "", p.reference, 0, true, "");
            const int m = points.saveMasterPoint(
                1, 101 + n, "主站" + QString::number(type), "", type, 500 + n, 1, type == 2 ? 2 : 1);
            if (id <= 0 || m <= 0 || maps.savePointMapping(1, p.id, id, m, 0, 1, "AUTO") <= 0)
            {
                qWarning() << "save fixture" << id << m << f.db.lastError();
                return false;
            }
        }
        ProjectStore files; files.setDatabase(f.db);
        if (files.saveProjectFile(2, "1", "points.rcd", f.rcd()) <= 0
            || files.saveProjectFile(4, "1", "master.xlsx", f.master()) <= 0) return false;
        return true;
    }
private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QQuickStyle::setStyle("Basic");
    }
#if POINTMATCH_ENABLE_TEST_SECURITY
    void startAuthorizationLocksModeButtons_data()
    {
        QTest::addColumn<QString>("mode");
        QTest::newRow("master") << QString("master_station_point_match");
        QTest::newRow("sequence") << QString("sequence_forwarding");
    }
    void startAuthorizationLocksModeButtons()
    {
        QFETCH(QString,mode);
        const auto oldName=QCoreApplication::applicationName();
        auto restore=qScopeGuard([&]{QCoreApplication::setApplicationName(oldName);});
        QCoreApplication::setApplicationName("QmlStartAuthorization-"+QUuid::createUuid().toString(QUuid::WithoutBraces));
        ProjectFixture fixture;QVERIFY(configure(fixture,mode));ModeTransport transport;
        ImportPageState imports(nullptr,&transport,&transport);auto *accounts=imports.accounts();
        accounts->initialize();QTRY_VERIFY_WITH_TIMEOUT(accounts->initialized() && !accounts->busy(),15000);
        accounts->login("admin","admin123");QTRY_VERIFY_WITH_TIMEOUT(!accounts->busy(),15000);
        accounts->changePassword("admin123","Operator12345");QTRY_VERIFY_WITH_TIMEOUT(!accounts->busy(),20000);QVERIFY(accounts->ready());
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        auto *master=qobject_cast<MasterStationPointMatchState*>(imports.masterPointMatch());
        auto *sequence=qobject_cast<SequenceManualState*>(imports.sequenceManual());
        QVERIFY(master);QVERIFY(sequence);
        const bool isMaster=mode=="master_station_point_match";
        auto canStart=[&]{return isMaster?master->canStart():sequence->canStart();};
        auto hint=[&]{return isMaster?master->startHint():sequence->startHint();};
        auto start=[&]{if(isMaster)master->start();else sequence->start();};
        QTRY_VERIFY(canStart());start();QVERIFY(accounts->pending());QVERIFY(!canStart());QVERIFY(hint().contains("账号授权"));
        accounts->confirmOperation("incorrect");QTRY_VERIFY_WITH_TIMEOUT(!accounts->busy(),15000);
        QVERIFY(accounts->pending());QVERIFY(!canStart());QVERIFY(hint().contains("账号授权"));
        accounts->cancelOperation();QTRY_VERIFY(!accounts->busy());QVERIFY(!accounts->pending());QTRY_VERIFY(canStart());
        start();QVERIFY(accounts->pending());QVERIFY(!canStart());
        accounts->confirmOperation("Operator12345");
        QTRY_VERIFY_WITH_TIMEOUT(!accounts->busy() && !accounts->pending(),15000);
        if(isMaster){QTRY_VERIFY(master->running());master->stop();QTRY_VERIFY(!master->busy());}
        else {QTRY_VERIFY(sequence->active());sequence->finish();sequence->finish(true);QTRY_VERIFY(!sequence->busy());}
    }
#endif
    void availabilitySurvivesReadinessChanges_data()
    {
        QTest::addColumn<QString>("mode");
        QTest::newRow("master") << QString("master_station_point_match");
        QTest::newRow("sequence") << QString("sequence_forwarding");
    }
    void availabilitySurvivesReadinessChanges()
    {
        QFETCH(QString, mode);
        ProjectFixture f; QVERIFY(configure(f, mode));
        PointTableStore points; points.setDatabase(f.db);
        QVERIFY(points.saveMasterPoint(1, 103, "未关联主站点", "", PointType::YX, 502, 1) > 0);
        ModeTransport transport; ImportPageState imports(nullptr, &transport, &transport);
        auto *master = qobject_cast<MasterStationPointMatchState*>(imports.masterPointMatch());
        auto *sequence = qobject_cast<SequenceManualState*>(imports.sequenceManual());
        const bool forwarding = mode == "sequence_forwarding";
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        QTRY_VERIFY(forwarding ? sequence->canStart() : master->canStart());
        if (forwarding) sequence->filter(PointType::YX, "", false);
        else master->filter(PointType::YX, "", false);
        auto *model = forwarding ? sequence->table() : master->table();
        const auto availability = [&](int row) { return model->data(model->index(row, 0), Qt::UserRole + 5).toString(); };
        QCOMPARE(model->rowCount(), 2);
        QCOMPARE(availability(0), QString("READY")); QCOMPARE(availability(1), QString("BLOCKED"));
        const auto blockedReason = model->data(model->index(1, 0), Qt::UserRole + 6).toString();
        QVERIFY(!blockedReason.isEmpty());
        const auto reference = model->data(model->index(0, forwarding ? 11 : 8)).toString();
        QVERIFY(!reference.isEmpty());
        transport.accept = false;
        if (forwarding) {
            sequence->start(); QTRY_VERIFY(sequence->active() && !sequence->sending());
            // A targeted send reports the mapped IED without guessing an A/B leg.
            transport.disconnectedSendTargets.insert(reference);
            const auto targetIed = model->data(model->index(0, 8)).toString();
            QVERIFY(!targetIed.isEmpty());
            sequence->send(0, 1);
            QVERIFY(sequence->message().contains("目标 IED 未连接（" + targetIed + "）"));
            QCOMPARE(transport.writes, 0);
            transport.disconnectedSendTargets.clear();
            // A rejected write follows a successful read of the live YX value.
            transport.accept = true; sequence->send(0, 1); transport.accept = false;
            QTRY_COMPARE(transport.writes, 1); QTRY_VERIFY(!sequence->sending());
        } else {
            master->start(); QTRY_VERIFY(master->running());
            emit transport.yxReceived(500, true, 0, {});
            QTRY_COMPARE(transport.writes, 1);
            QTRY_COMPARE(model->data(model->index(0, 10)).toString(), QString("异常"));
        }
        const auto savedStatus = model->data(model->index(0, 0), Qt::UserRole + 4).toString();
        QCOMPARE(savedStatus, forwarding ? QString("FAILED") : QString("SEND_FAILED"));
        const auto savedResult = model->data(model->index(0, forwarding ? 5 : 10)).toString();
        transport.unavailableReferences.insert(reference); emit transport.channelStateChanged();
        QTRY_COMPARE(availability(0), QString("WAITING"));
        QCOMPARE(model->data(model->index(0, 0), Qt::UserRole + 4).toString(), savedStatus);
        QCOMPARE(model->data(model->index(0, forwarding ? 5 : 10)).toString(), savedResult);
        QCOMPARE(availability(1), QString("BLOCKED"));
        transport.unavailableReferences.clear(); emit transport.channelStateChanged();
        QTRY_COMPARE(availability(0), QString("READY"));
        QCOMPARE(model->data(model->index(0, 0), Qt::UserRole + 4).toString(), savedStatus);
        QCOMPARE(transport.writes, 1);
        if (forwarding) {
            sequence->finish(); QVERIFY(!sequence->confirmation().isEmpty());
            sequence->finish(true); QTRY_VERIFY(!sequence->busy()); sequence->clearDisplay();
        }
        else {
            master->stop(); QTRY_VERIFY(!master->busy());
            transport.address = 2; emit transport.channelStateChanged();
            QTRY_COMPARE(availability(0), QString("BLOCKED"));
            QCOMPARE(model->data(model->index(0, 0), Qt::UserRole + 4).toString(), savedStatus);
            transport.address = 1; emit transport.channelStateChanged();
            QTRY_COMPARE(availability(0), QString("READY"));
            master->clear();
        }
        QCOMPARE(availability(0), QString("READY")); QCOMPARE(availability(1), QString("BLOCKED"));
        QCOMPARE(model->data(model->index(1, 0), Qt::UserRole + 6).toString(), blockedReason);
    }
    void preAcceptanceAvailabilityDoesNotRequireMappings()
    {
        ProjectFixture f; QVERIFY(configure(f, "master_station_simulation"));
        QSqlQuery query(f.db); QVERIFY(query.exec("DELETE FROM point_mapping"));
        ModeTransport transport; ImportPageState imports(nullptr, nullptr, nullptr, &transport);
        auto *state = qobject_cast<PreAcceptanceState*>(imports.preAcceptance());
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); QTRY_VERIFY(state->canStart());
        auto *model = state->table();
        const auto availability = [&] { return model->data(model->index(0, 0), Qt::UserRole + 5).toString(); };
        QCOMPARE(availability(), QString("WAITING"));
        QVERIFY(model->data(model->index(0, 0), Qt::UserRole + 6).toString().contains("暂不能确认通过"));
        state->start(); QTRY_VERIFY(state->active());
        emit transport.yxReceived(500, true, 0x80, {}); QTRY_COMPARE(availability(), QString("WAITING"));
        emit transport.yxReceived(500, true, 0, {}); QTRY_COMPARE(availability(), QString("READY"));
        QCOMPARE(model->data(model->index(0, 7)).toString(), QString("未测"));
        state->finish(); QTRY_VERIFY(!state->busy()); state->clearDisplay();
        QCOMPARE(availability(), QString("WAITING"));
    }
    void closingDuringPointMatch_data()
    {
        QTest::addColumn<QString>("mode");
        QTest::newRow("master-point-match") << QStringLiteral("master_station_point_match");
        QTest::newRow("sequence-forwarding") << QStringLiteral("sequence_forwarding");
        QTest::newRow("master-simulation") << QStringLiteral("master_station_simulation");
    }
    void closingDuringPointMatch()
    {
        QFETCH(QString, mode);
        ProjectFixture fixture;
        QVERIFY(configure(fixture, mode));
        ModeTransport transport;
        ImportPageState imports(nullptr, &transport, &transport, &transport);
        WorkflowState workflow;
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        auto* master = qobject_cast<MasterStationPointMatchState*>(imports.masterPointMatch());
        auto* sequence = qobject_cast<SequenceManualState*>(imports.sequenceManual());
        auto* acceptance = qobject_cast<PreAcceptanceState*>(imports.preAcceptance());
        if (mode == "master_station_point_match") QTRY_VERIFY(master->canStart());
        else if (mode == "sequence_forwarding") QTRY_VERIFY(sequence->canStart());
        else QTRY_VERIFY(acceptance->canStart());

        QQmlApplicationEngine engine;
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.setInitialProperties({{"imports", QVariant::fromValue(&imports)},
            {"workflow", QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        if (mode == "master_station_point_match") master->start();
        else if (mode == "sequence_forwarding") sequence->start();
        else acceptance->start();
        if (mode == "master_station_point_match") QTRY_VERIFY(master->running());
        else if (mode == "sequence_forwarding") QTRY_VERIFY(sequence->active());
        else QTRY_VERIFY(acceptance->active());
        if (mode == "master_station_point_match") {
            transport.autoReply = false;
            emit transport.yxReceived(500, true, 0, { });
            QTRY_COMPARE(transport.writes, 1);
        }

        QVERIFY(!window->close());
        auto* confirmation = window->findChild<QObject*>("dlg_exit_point_match");
        QVERIFY(confirmation && confirmation->property("visible").toBool());
        auto* continueButton = window->findChild<QQuickItem*>("btn_continue_point_match");
        auto* exitButton = window->findChild<QQuickItem*>("btn_end_point_match_exit");
        QVERIFY(continueButton && exitButton);
        QVERIFY(clickButton(window, continueButton));
        QTRY_VERIFY(!confirmation->property("visible").toBool());
        QVERIFY(window->isVisible());
        QVERIFY(mode == "master_station_point_match" ? master->running()
            : mode == "sequence_forwarding" ? sequence->active() : acceptance->active());

        QVERIFY(!window->close());
        QTRY_VERIFY(confirmation->property("visible").toBool());
        QVERIFY(clickButton(window, exitButton));
        if (mode == "master_station_point_match") {
            QVERIFY(window->isVisible());
            QVERIFY(master->executing());
            transport.reply(transport.pending);
        }
        QTRY_VERIFY(!window->isVisible());
        QCOMPARE(fixture.scalar(mode == "master_station_point_match"
            ? "SELECT state FROM master_station_point_match_run"
            : mode == "sequence_forwarding" ? "SELECT state FROM sequence_forwarding_run"
            : "SELECT state FROM master_simulation_run").toString(), QStringLiteral("INTERRUPTED"));
        QCOMPARE(warnings.size(), 0);
    }
    void masterStartHintsAndDisabledTooltip()
    {
        ProjectFixture f; QVERIFY(configure(f, "master_station_point_match"));
        ModeTransport transport;
        ImportPageState imports(nullptr, &transport);
        auto *state = qobject_cast<MasterStationPointMatchState *>(imports.masterPointMatch());
        QVERIFY(state);
        QVERIFY(!state->canStart());
        QVERIFY(state->startHint().contains("有效"));
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        QTRY_VERIFY(state->canStart());
        QVERIFY(state->startHint().contains("通信就绪"));
        transport.server = false; transport.connected = false; emit transport.channelStateChanged();
        QVERIFY(!state->canStart());
        QVERIFY(state->startHint().contains("104 通道未连接"));
        QVERIFY(state->startHint().contains("61850 服务未启动"));
        QVERIFY(!state->startHint().contains("接收方未接入"));
        transport.connected = true;
        transport.server = false; emit transport.channelStateChanged();
        QVERIFY(!state->canStart()); QVERIFY(state->startHint().contains("服务未启动"));
        transport.server = true; transport.receiver = false; emit transport.channelStateChanged();
        QVERIFY(!state->canStart()); QVERIFY(state->startHint().contains("接收方未接入"));
        transport.receiver = true; transport.connected = false; emit transport.channelStateChanged();
        QVERIFY(!state->canStart()); QVERIFY(state->startHint().contains("104 通道未连接"));
        WorkflowState workflow;
        QQmlApplicationEngine engine;
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.setInitialProperties({{"imports", QVariant::fromValue(&imports)}, {"workflow", QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first()); QVERIFY(window);
        workflow.setCurrentPage(3);
        auto *start = findVisualItem(window->contentItem(), "btn_master_station_start"); QVERIFY(start);
        auto *tip = start->findChild<QObject *>("tip_btn_master_station_start"); QVERIFY(tip);
        QTRY_VERIFY(start->isVisible() && start->width() > 0);
        QVERIFY(!start->isEnabled());
        QTest::qWait(50);
        QTest::mouseMove(window, start->mapToScene(QPointF(start->width()/2, start->height()/2)).toPoint());
        QTRY_VERIFY(tip->property("visible").toBool());
        transport.connected = true; transport.receiver = false;
        transport.receiverHint = "已检测到 61850 客户端，但源 IP 或网侧与远动机配置不匹配。期望源 IP（远动机 1：A 网 192.0.2.21）；实际来源（A 网 192.0.2.42）";
        emit transport.channelStateChanged();
        QTRY_VERIFY(tip->property("text").toString().contains(transport.receiverHint));
        QVERIFY(!start->isEnabled());
        QCOMPARE(tip->property("text").toString(), state->startHint());
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
            start->mapToScene(QPointF(start->width()/2, start->height()/2)).toPoint());
        QVERIFY(!state->running());
        transport.receiver = true; emit transport.channelStateChanged();
        QTRY_VERIFY(start->isEnabled());
        QCOMPARE(tip->property("text").toString(), state->startHint());
        QVERIFY(tip->property("text").toString().contains("通信就绪"));
        QTest::mouseMove(window, QPoint(1, 1));
        QTRY_VERIFY(!tip->property("visible").toBool());
        QCOMPARE(warnings.size(), 0);
    }
    void modeStartHintsFollowRequiredProtocols_data()
    {
        QTest::addColumn<QString>("mode");QTest::addColumn<bool>("connected");QTest::addColumn<bool>("server");
        QTest::addColumn<bool>("receiver");QTest::addColumn<int>("channels");
        QTest::addColumn<bool>("allowed");QTest::addColumn<QString>("expected");QTest::addColumn<QString>("absent");
        const QString sequence = "sequence_forwarding", simulation = "master_station_simulation";
        QTest::newRow("sequence-all-offline") << sequence << false << false << false << -1 << false << QString("61850 服务未启动") << QString("104");
        QTest::newRow("sequence-no-receiver") << sequence << false << true << false << -1 << true << QString("接收方尚未接入") << QString("104");
        QTest::newRow("sequence-ready-without-104") << sequence << false << true << true << -1 << true << QString("手动批次") << QString("104");
        QTest::newRow("simulation-all-offline") << simulation << false << false << false << -1 << false << QString("104 通道未连接") << QString("61850");
        QTest::newRow("simulation-ready-without-61850") << simulation << true << false << false << -1 << true << QString("全部启用通道在线") << QString("61850");
        QTest::newRow("simulation-no-channels") << simulation << true << false << false << 0 << false << QString("未配置启用的 104") << QString("61850");
        QTest::newRow("simulation-partial-channels") << simulation << true << false << false << 2 << false << QString("104 通道未全部连接") << QString("61850");
    }
    void modeStartHintsFollowRequiredProtocols()
    {
        QFETCH(QString,mode);QFETCH(bool,connected);QFETCH(bool,server);QFETCH(bool,receiver);
        QFETCH(int,channels);QFETCH(bool,allowed);QFETCH(QString,expected);QFETCH(QString,absent);
        ProjectFixture fixture;QVERIFY(configure(fixture,mode));ModeTransport transport;
        ImportPageState imports(nullptr,&transport,&transport,&transport);WorkflowState workflow;
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        QObject* state = mode == "sequence_forwarding" ? imports.sequenceManual() : imports.preAcceptance();
        QTRY_VERIFY(state->property("canStart").toBool());
        transport.connected=connected;transport.server=server;transport.receiver=receiver;
        if(channels>=0){
            transport.overrideChannels=true;
            for(int channel=0;channel<channels;++channel)
                transport.channelOverrides.append(QVariantMap{{"channel",channel},{"endpoint",QString("192.0.2.%1:2404/1").arg(channel+10)},{"connected",channel==0}});
        }
        emit transport.channelStateChanged();
        QCOMPARE(state->property("canStart").toBool(),allowed);
        QVERIFY(state->property("startHint").toString().contains(expected));
        if (mode == "master_station_simulation" && channels == 2) {
            const auto hint = state->property("startHint").toString();
            QVERIFY(hint.contains("通道 2（192.0.2.11:2404）"));
            QVERIFY(!hint.contains("192.0.2.10"));
            QVERIFY(QMetaObject::invokeMethod(state, "start"));
            QCOMPARE(state->property("message").toString(), hint);
        }
        QVERIFY(!state->property("startHint").toString().contains(absent));
        QQmlApplicationEngine engine;QSignalSpy warnings(&engine,&QQmlEngine::warnings);
        engine.setInitialProperties({{"imports",QVariant::fromValue(&imports)},{"workflow",QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml"));QVERIFY(!engine.rootObjects().isEmpty());
        auto* window=qobject_cast<QQuickWindow*>(engine.rootObjects().first());QVERIFY(window);
        window->resize(1440,900);workflow.setCurrentPage(3);
        QVERIFY(QTest::qWaitForWindowExposed(window));QTRY_VERIFY(window->property("workspaceReady").toBool());
        const QString name=mode=="sequence_forwarding"?"btn_sequence_manual_start":"btn_preacceptance_start";
        auto* start=findVisualItem(window->contentItem(),name);QVERIFY(start);
        QTRY_VERIFY(start->isVisible() && start->width()>0);QCOMPARE(start->isEnabled(),allowed);
        QCOMPARE(start->property("toolTipText").toString(),state->property("startHint").toString());
        auto* tip=start->findChild<QObject*>("tip_"+name);QVERIFY(tip);
        QTest::qWait(50);
        QTest::mouseMove(window,start->mapToScene(QPointF(start->width()/2,start->height()/2)).toPoint());
        QTRY_VERIFY(tip->property("visible").toBool());
        QCOMPARE(tip->property("text").toString(),state->property("startHint").toString());
        if(!allowed){QTest::mouseClick(window,Qt::LeftButton,Qt::NoModifier,start->mapToScene(QPointF(start->width()/2,start->height()/2)).toPoint());
            QVERIFY(!state->property("executing").toBool());QCOMPARE(transport.writes,0);}
        transport.server=true;transport.connected=true;transport.receiver=true;transport.overrideChannels=false;
        emit transport.channelStateChanged();QTRY_VERIFY(start->isEnabled());
        QCOMPARE(tip->property("text").toString(),state->property("startHint").toString());
        QVERIFY(!tip->property("text").toString().contains("通信未就绪"));
        QTest::mouseMove(window,QPoint(1,1));QTRY_VERIFY(!tip->property("visible").toBool());
        QCOMPARE(warnings.size(),0);
    }
    void masterInitializationPersistenceAndReport()
    {
        ProjectFixture f;
        QVERIFY(configure(f, "master_station_point_match"));
        QSqlQuery names(f.db);
        QVERIFY(names.exec("UPDATE rcd_point SET name='RCD current name',"
                           " description='RCD description distinct from name' WHERE point_no=7"));
        ModeTransport transport;
        ImportPageState imports(nullptr, &transport);
        auto* state = qobject_cast<MasterStationPointMatchState*>(imports.masterPointMatch());
        auto* report = qobject_cast<ReportPageState*>(imports.report());
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        QTRY_VERIFY(state->ready());
        QTRY_VERIFY(state->canStart());
        QAbstractItemModelTester tester(
            state->table(), QAbstractItemModelTester::FailureReportingMode::QtTest);
        QCOMPARE(state->table()->rowCount(), 2);
        QCOMPARE(state->table()->data(state->table()->index(0, 3)).toString(),
                 QString("RCD current name"));
        state->start();
        QTRY_VERIFY(state->running());
        emit transport.yxReceived(500, true, 0, { });
        emit transport.ycReceived(0x4000 + 501, 2.1f, 0, { });
        QTRY_COMPARE(transport.writes, 2);
        QTRY_COMPARE(state->table()->data(state->table()->index(1, 10)).toString(), QStringLiteral("模型已更新"));
        QCOMPARE(state->table()->data(state->table()->index(0, 5)).toString(), QStringLiteral("合"));
        QCOMPARE(state->table()->data(state->table()->index(0, 6)).toString(), QStringLiteral("合"));
        QCOMPARE(transport.measurement, static_cast<double>(2.1f));
        const auto received = state->table()->data(state->table()->index(1, 5)).toString();
        QCOMPARE(received, QStringLiteral("2.0999999"));
        QCOMPARE(state->table()->data(state->table()->index(1, 6)).toString(), received);
        state->pause();
        QVERIFY(state->paused());
        emit transport.yxReceived(500, false, 0, { });
        QCOMPARE(transport.writes, 2);
        QTRY_COMPARE(state->table()->data(state->table()->index(0, 5)).toString(), QStringLiteral("分"));
        QCOMPARE(state->table()->data(state->table()->index(0, 6)).toString(), QString());
        state->pause();
        QVERIFY(!state->paused());
        state->stop();
        QTRY_VERIFY(!state->busy());
        QCOMPARE(f.scalar("SELECT count(*) FROM master_station_point_match_result").toInt(), 3);
        QCOMPARE(f.scalar("SELECT received_value FROM master_station_point_match_result "
                          "WHERE point_type=1 ORDER BY sequence DESC LIMIT 1").toString(), QStringLiteral("0"));
        QCOMPARE(f.scalar("SELECT converted_value FROM master_station_point_match_result "
                          "WHERE point_type=1 ORDER BY sequence LIMIT 1").toString(), QStringLiteral("1"));
        QCOMPARE(f.scalar("SELECT converted_value FROM master_station_point_match_result "
                          "WHERE point_type=2").toString(), received);
        report->setActive(true);
        QTRY_VERIFY(!report->busy());
        QCOMPARE(report->summary().value("total").toInt(), 2);
        QCOMPARE(report->summary().value("pass").toInt(), 1);
        QCOMPARE(report->summary().value("unexecuted").toInt(), 1);
        QCOMPARE(PointMatchReportReader::read(f.directory.path()).data.auditRows.size(), 3);
        report->exportReport(QUrl::fromLocalFile(f.directory.filePath("master.xlsx")));
        QTRY_VERIFY(!report->exporting());
        QVERIFY2(QFileInfo::exists(f.directory.filePath("master.xlsx")), qPrintable(report->message()));
        QXlsx::Document book(f.directory.filePath("master.xlsx"));
        QVERIFY(book.selectSheet("主厂站执行明细"));
        QCOMPARE(book.read(1, 2).toString(), QStringLiteral("主站点名"));
        QCOMPARE(book.read(2, 2).toString(), QStringLiteral("主站1"));
        QCOMPARE(book.read(1, 6).toString(), QStringLiteral("转换值"));
        transport.connected = false;
        emit transport.channelStateChanged();
        QVERIFY(!state->canStart());
    }
    void masterIncompleteSchemaDoesNotShowCandidateRows()
    {
        ProjectFixture f;
        QVERIFY(configure(f, "master_station_point_match"));
        QSqlQuery query(f.db);
        QVERIFY(query.exec("DROP TABLE master_station_child_binding"));
        ModeTransport transport;
        ImportPageState imports(nullptr, &transport);
        auto* state = qobject_cast<MasterStationPointMatchState*>(imports.masterPointMatch());
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        QTRY_VERIFY(state->message().contains(QStringLiteral("master_station_child_binding")));
        QVERIFY(!state->ready());
        QVERIFY(!state->canStart());
        QCOMPARE(state->table()->rowCount(), 0);
        QCOMPARE(state->counts(), QStringLiteral("已收到点数 0/0 · 点值接收 0 次"));
    }

    void masterReferencesIncludeUnmappedAndUnknownPoints()
    {
        ProjectFixture f;
        QVERIFY(configure(f, "master_station_point_match"));
        QSqlQuery query(f.db);
        QVERIFY(query.exec("UPDATE rcd_point SET reference='RCD.Mapped.Unique' WHERE point_no=7"));
        QVERIFY(query.exec("UPDATE rcd_point SET reference='' WHERE point_no=8"));
        PointTableStore points;
        points.setDatabase(f.db);
        QVERIFY(points.saveRcdPoint(1, 3, 9, 1, "未映射引用", "", "", "RCD.Unmapped.Unique", 0, true, "") > 0);
        QVERIFY(points.saveRcdPoint(1, 4, 10, 1, "未映射空引用", "", "", "", 0, true, "") > 0);
        QVERIFY(points.saveMasterPoint(1, 9, "未映射主站点", "", 1, 509, 1) > 0);
        QVERIFY(points.saveMasterPoint(1, 110, "无对应RCD点", "", 1, 510, 1) > 0);
        MappingStore mappings;
        mappings.setDatabase(f.db);
        QString scdReference;
        for (const auto& mapping : mappings.loadPointMappings(1))
            if (mapping.rcdPointNo == 7)
                scdReference = mapping.scdReference;
        QVERIFY(!scdReference.isEmpty());
        QVERIFY(scdReference != "RCD.Mapped.Unique");
        ModeTransport transport;
        ImportPageState imports(nullptr, &transport);
        auto* state = qobject_cast<MasterStationPointMatchState*>(imports.masterPointMatch());
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        QTRY_VERIFY(state->canStart());
        auto* model = state->table();
        QAbstractItemModelTester tester(model, QAbstractItemModelTester::FailureReportingMode::QtTest);
        QCOMPARE(model->columnCount(), 13);
        QCOMPARE(model->headerData(0, Qt::Horizontal).toString(), QStringLiteral("主站点号"));
        QCOMPARE(model->headerData(1, Qt::Horizontal).toString(), QStringLiteral("主站点名"));
        QCOMPARE(model->headerData(2, Qt::Horizontal).toString(), QStringLiteral("RCD点号"));
        QCOMPARE(model->headerData(3, Qt::Horizontal).toString(), QStringLiteral("RCD点名"));
        QCOMPARE(model->headerData(7, Qt::Horizontal).toString(), QString("RCD Reference"));
        QCOMPARE(model->headerData(8, Qt::Horizontal).toString(), QString("SCD 61850 Reference"));
        const auto cell = [&](int row, int column) { return model->data(model->index(row, column)).toString(); };
        state->filter(1, "RCD.Mapped.Unique", false);
        QCOMPARE(model->rowCount(), 1);
        QCOMPARE(cell(0, 0), QString("101"));
        QCOMPARE(cell(0, 1), QStringLiteral("主站1"));
        QCOMPARE(cell(0, 2), QString("7"));
        QCOMPARE(cell(0, 3), QString("RCD1"));
        QCOMPARE(cell(0, 7), QString("RCD.Mapped.Unique"));
        QCOMPARE(cell(0, 8), scdReference);
        state->filter(1, scdReference, false);
        QCOMPARE(model->rowCount(), 1);
        QCOMPARE(cell(0, 7), QString("RCD.Mapped.Unique"));
        state->filter(2, "RCD2", false);
        QCOMPARE(model->rowCount(), 1);
        QVERIFY(cell(0, 7).isEmpty());
        QVERIFY(!cell(0, 8).isEmpty());
        state->filter(1, "未映射主站点", false);
        QCOMPARE(model->rowCount(), 1);
        QCOMPARE(cell(0, 1), QStringLiteral("未映射主站点"));
        QCOMPARE(cell(0, 2), QString("9"));
        QCOMPARE(cell(0, 3), QStringLiteral("未映射引用"));
        QVERIFY(cell(0, 8).isEmpty());
        QCOMPARE(cell(0, 10), QStringLiteral("不可执行"));
        QCOMPARE(cell(0, 11), QStringLiteral("仅按点号找到 RCD；未建立转发映射"));
        state->filter(1, "RCD.Unmapped.Unique", false);
        QCOMPARE(model->rowCount(), 1);
        QCOMPARE(cell(0, 2), QString("9"));
        state->filter(1, "无对应RCD点", false);
        QCOMPARE(model->rowCount(), 1);
        QCOMPARE(cell(0, 2), QStringLiteral("—"));
        QCOMPARE(cell(0, 3), QStringLiteral("未关联"));
        QCOMPARE(cell(0, 10), QStringLiteral("不可执行"));
        state->start();
        QTRY_VERIFY(state->running());
        const auto timestamp = QDateTime::currentDateTime();
        emit transport.yxReceived(500, true, 0x80, timestamp);
        emit transport.yxReceived(99, true, 0, timestamp);
        QTRY_COMPARE(transport.writes, 1);
        state->filter(1, "RCD.Mapped.Unique", false);
        QTRY_COMPARE(cell(0, 10), QString("模型已更新"));
        QCOMPARE(cell(0, 5), QStringLiteral("合"));
        QCOMPARE(cell(0, 6), QStringLiteral("合"));
        QCOMPARE(cell(0, 7), QString("RCD.Mapped.Unique"));
        QCOMPARE(cell(0, 8), scdReference);
        QCOMPARE(cell(0, 9), QStringLiteral("无效"));
        QCOMPARE(cell(0, 12), timestamp.toString("yyyy-MM-dd HH:mm:ss.zzz"));
        state->filter(1, "未知 IOA 99", false);
        QCOMPARE(model->rowCount(), 0);
        QCOMPARE(state->counts(), QStringLiteral("已收到点数 1/4 · 点值接收 1 次"));
        state->filter(2, "RCD2", false);
        emit transport.ycReceived(0x4000 + 501, 20, 0x01, timestamp);
        QTRY_COMPARE(cell(0, 9), QStringLiteral("溢出"));
        emit transport.ycReceived(0x4000 + 501, 20, 0, timestamp);
        QTRY_COMPARE(cell(0, 9), QStringLiteral("正常"));
        state->filter(1, "RCD.Mapped.Unique", false);
        emit transport.yxReceived(500, false, 0xF0, timestamp);
        QTRY_COMPARE(cell(0, 9), QStringLiteral("无效、非当前值、取代、封锁"));
        QCOMPARE(cell(0, 5), QStringLiteral("分"));
        QCOMPARE(cell(0, 6), QStringLiteral("分"));
        state->stop();
        QTRY_VERIFY(!state->busy());
        state->reload();
        QTRY_VERIFY(state->ready());
        state->filter(1, "RCD.Mapped.Unique", false);
        QCOMPARE(model->rowCount(), 1);
        QCOMPARE(cell(0, 7), QString("RCD.Mapped.Unique"));
        QCOMPARE(cell(0, 8), scdReference);
        QCOMPARE(cell(0, 10), QString("模型已更新"));
        QCOMPARE(cell(0, 5), QStringLiteral("分"));
        QCOMPARE(cell(0, 6), QStringLiteral("分"));
        QCOMPARE(f.scalar("SELECT count(*) FROM master_station_point_match_result WHERE ioa=99").toInt(), 0);
    }
    void masterFreshRunClearsRowsAndReloadsCounters()
    {
        ProjectFixture f;
        QVERIFY(configure(f, "master_station_point_match"));
        ModeTransport transport;
        ImportPageState imports(nullptr, &transport);
        auto* state = qobject_cast<MasterStationPointMatchState*>(imports.masterPointMatch());
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        QTRY_VERIFY(state->canStart());
        state->start();
        QTRY_VERIFY(state->running());
        emit transport.yxReceived(500, true, 0, { });
        emit transport.yxReceived(99, true, 0, { });
        QTRY_COMPARE(state->counts(), QStringLiteral("已收到点数 1/2 · 点值接收 1 次"));
        emit transport.yxReceived(500, false, 0, { });
        QTRY_COMPARE(state->counts(), QStringLiteral("已收到点数 1/2 · 点值接收 2 次"));
        transport.accept = false;
        emit transport.yxReceived(500, true, 0, { });
        QTRY_COMPARE(state->table()->data(state->table()->index(0, 10)).toString(), QStringLiteral("异常"));
        QVERIFY(!state->table()->data(state->table()->index(0, 11)).toString().isEmpty());
        QTRY_COMPARE(state->table()->rowCount(), 2);
        state->stop();
        QTRY_VERIFY(!state->busy());
        state->reload();
        QTRY_VERIFY(!state->busy());
        QCOMPARE(state->counts(), QStringLiteral("已收到点数 1/2 · 点值接收 3 次"));
        QCOMPARE(state->table()->data(state->table()->index(0, 10)).toString(), QStringLiteral("异常"));
        QVERIFY(!state->table()->data(state->table()->index(0, 11)).toString().isEmpty());
        QSqlQuery query(f.db);
        QVERIFY(query.exec("CREATE TRIGGER reject_restart BEFORE INSERT ON master_station_point_match_run "
                           "BEGIN SELECT RAISE(ABORT,'injected');END"));
        state->start();
        QCOMPARE(state->table()->data(state->table()->index(0, 10)).toString(), QStringLiteral("待执行"));
        QTRY_VERIFY(!state->busy());
        QVERIFY(state->persistenceFailed());
        QCOMPARE(state->table()->data(state->table()->index(0, 10)).toString(), QStringLiteral("异常"));
        QVERIFY(!state->table()->data(state->table()->index(0, 11)).toString().isEmpty());
        QCOMPARE(state->counts(), QStringLiteral("已收到点数 1/2 · 点值接收 3 次"));
        QVERIFY(query.exec("DROP TRIGGER reject_restart"));
        state->start();
        QCOMPARE(state->table()->data(state->table()->index(0, 10)).toString(), QStringLiteral("待执行"));
        QCOMPARE(state->table()->data(state->table()->index(0, 11)).toString(), QString());
        QTRY_VERIFY(state->running());
        QCOMPARE(state->table()->rowCount(), 2);
        QCOMPARE(state->counts(), QStringLiteral("已收到点数 0/2 · 点值接收 0 次"));
        for (int row = 0; row < state->table()->rowCount(); ++row)
        {
            QCOMPARE(state->table()->data(state->table()->index(row, 10)).toString(), QStringLiteral("待执行"));
            for (const int column : { 5, 6, 9, 11, 12 })
                QVERIFY(state->table()->data(state->table()->index(row, column)).toString().isEmpty());
        }
        state->stop();
        QTRY_VERIFY(!state->busy());
        imports.closeProject();
        QTRY_VERIFY(!imports.hasProject());
        QCOMPARE(state->counts(), QStringLiteral("已收到点数 0/0 · 点值接收 0 次"));
    }
    void masterCompositeChildBindingUsesItsOwnIoa()
    {
        ProjectFixture f;
        QVERIFY(configure(f, "master_station_point_match"));
        IedStore ieds;
        ieds.setDatabase(f.db);
        const auto scd = ieds.loadAllScdPoints();
        QVERIFY(!scd.isEmpty());
        const QString secondReference = scd.first().reference + QStringLiteral("Alt");
        QVERIFY(ieds.saveScdPoint(1, scd.first().iedId, QStringLiteral("Op"),
            QStringLiteral("第二分相动作"),
            PointType::YX, scd.first().fc, scd.first().ldInst, scd.first().lnClass,
            scd.first().lnInst, scd.first().doName, scd.first().daName,
            secondReference, scd.first().iedName) > 0);
        PointTableStore points;
        points.setDatabase(f.db);
        MappingStore maps;
        maps.setDatabase(f.db);
        const int parentId = points.saveRcdPoint(1, 3, 30, PointType::YX,
            "合成输出", "", "", "NULL", 1, true, "");
        QVERIFY(parentId > 0);
        const int memberId = points.saveRcdMergedMember(1, parentId, 1,
            scd.first().reference, false, "分相动作", "");
        QVERIFY(memberId > 0);
        const int secondMemberId = points.saveRcdMergedMember(1, parentId, 2,
            secondReference, false, "另一分相动作", "");
        QVERIFY(secondMemberId > 0);
        QVERIFY(points.saveRcdMergedMember(1, parentId, 3,
            "MISSING/LD0$ST$Alm$stVal", false, "无目标子信号", "") > 0);
        const int outputId = points.saveMasterPoint(1, 110, "合成输出主站点", "",
            PointType::YX, 530, 1);
        const int childId = points.saveMasterPoint(1, 111, "子信号主站点", "",
            PointType::YX, 777, 1);
        QVERIFY(outputId > 0 && childId > 0);
        QVERIFY(maps.savePointMapping(1, scd.first().id, parentId, outputId, 0, 1, "AUTO") > 0);
        const int unlinkedParentId = points.saveRcdPoint(1, 4, 31, PointType::YX,
            "未关联合成输出", "", "", "NULL", 0, true, "");
        QVERIFY(unlinkedParentId > 0);
        const int unlinkedMemberId = points.saveRcdMergedMember(1, unlinkedParentId, 1,
            scd.first().reference, false, "独立合成点子信号", "");
        QVERIFY(unlinkedMemberId > 0);
        QVERIFY(points.saveMasterPoint(1, 112, "未关联输出主站点", "",
            PointType::YX, 31, 1) > 0);
        MasterStationPointMatchStore bindings;
        bindings.setDatabase(f.db);
        QVERIFY(bindings.selectChild(1, childId, memberId));
        QVERIFY(!bindings.selectChild(1, outputId, unlinkedMemberId));

        ModeTransport transport;
        ImportPageState imports(nullptr, &transport);
        auto* state = qobject_cast<MasterStationPointMatchState*>(imports.masterPointMatch());
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        QTRY_VERIFY(state->ready());
        QCOMPARE(state->table()->rowCount(), 5);
        QCOMPARE(state->table()->data(state->table()->index(0, 4)).toString(), QStringLiteral("无子信号"));
        QCOMPARE(state->table()->data(state->table()->index(2, 10)).toString(), QStringLiteral("待执行"));
        QCOMPARE(state->table()->data(state->table()->index(4, 10)).toString(), QStringLiteral("待执行"));
        QCOMPARE(state->table()->data(state->table()->index(2, 8)).toString(), scd.first().reference);
        QCOMPARE(state->table()->data(state->table()->index(3, 0)).toString(), QStringLiteral("111"));
        QCOMPARE(state->table()->data(state->table()->index(3, 1)).toString(), QStringLiteral("子信号主站点"));
        const auto outputChoices = state->table()->data(state->table()->index(2, 4), Qt::UserRole + 1).toList();
        QCOMPARE(outputChoices.size(), 3);
        QVERIFY(outputChoices[0].toMap().value("text").toString().contains(scd.first().reference));
        QCOMPARE(outputChoices[1].toMap().value("text").toString(),
                 QStringLiteral("第二分相动作 [%1]").arg(secondReference));
        QVERIFY(outputChoices[2].toMap().value("text").toString().contains(QStringLiteral("未匹配 SCD")));
        QCOMPARE(state->table()->data(state->table()->index(3, 4), Qt::UserRole + 1).toList().size(), 3);
        const auto otherChoices = state->table()->data(state->table()->index(4, 4), Qt::UserRole + 1).toList();
        QCOMPARE(otherChoices.size(), 1);
        QCOMPARE(otherChoices[0].toMap().value("id").toInt(), unlinkedMemberId);
        QVERIFY(state->table()->data(state->table()->index(4, 4), Qt::UserRole + 3).toBool());
        QCOMPARE(f.scalar("SELECT count(*) FROM master_station_child_binding").toInt(), 1);
        state->selectChild(2, 1);
        QTRY_COMPARE(f.scalar("SELECT rcd_merged_member_id FROM master_station_child_binding "
                              "WHERE master_point_id=" + QString::number(outputId)).toInt(), secondMemberId);
        QTRY_VERIFY(state->ready() && !state->busy());
        QCOMPARE(state->table()->data(state->table()->index(2, 4)).toString(),
                 QStringLiteral("第二分相动作 [%1]").arg(secondReference));
        QCOMPARE(state->table()->data(state->table()->index(3, 4)).toString(),
                 outputChoices[0].toMap().value("text").toString());
        QCOMPARE(state->table()->data(state->table()->index(3, 2)).toString(), QString("30"));
        QCOMPARE(state->table()->data(state->table()->index(3, 3)).toString(), QStringLiteral("合成输出"));
        state->selectChild(2, 2);
        QTRY_COMPARE(state->table()->data(state->table()->index(2, 10)).toString(), QStringLiteral("不可执行"));
        state->selectChild(2, 1);
        QTRY_COMPARE(state->table()->data(state->table()->index(2, 10)).toString(), QStringLiteral("待执行"));
        state->start();
        QTRY_VERIFY(state->running());
        emit transport.yxReceived(530, true, 0, {});
        emit transport.yxReceived(31, true, 0, {});
        emit transport.yxReceived(777, true, 0, {});
        QTRY_COMPARE(transport.writes, 3);
        QCOMPARE(transport.current, true);
        state->stop();
        QTRY_VERIFY(!state->busy());
        QCOMPARE(f.scalar("SELECT child_member_id FROM master_station_point_match_result "
                          "WHERE ioa=530").toInt(), secondMemberId);
        QCOMPARE(f.scalar("SELECT reference FROM master_station_point_match_result "
                          "WHERE ioa=530").toString(), secondReference);
        QCOMPARE(f.scalar("SELECT status FROM master_station_point_match_result "
                          "WHERE ioa=530").toString(), QStringLiteral("UPDATED"));
        QCOMPARE(f.scalar("SELECT status FROM master_station_point_match_result "
                          "WHERE ioa=31").toString(), QStringLiteral("UPDATED"));
        QCOMPARE(f.scalar("SELECT child_member_id FROM master_station_point_match_result "
                          "WHERE ioa=777").toInt(), memberId);
        state->reload();
        QTRY_VERIFY(state->ready());
        QCOMPARE(state->table()->data(state->table()->index(2, 4)).toString(),
                 QStringLiteral("第二分相动作 [%1]").arg(secondReference));
        state->selectChild(2, 0);
        QTRY_COMPARE(f.scalar("SELECT rcd_merged_member_id FROM master_station_child_binding "
                              "WHERE master_point_id=" + QString::number(outputId)).toInt(), memberId);
        QTRY_VERIFY(state->ready() && !state->busy());
        state->start();
        QTRY_VERIFY(state->running());
        emit transport.yxReceived(530, false, 0, {});
        QTRY_COMPARE(transport.writes, 4);
        state->stop();
        QTRY_VERIFY(!state->busy());
    }
    void masterDisconnectWaitsForReceiptAndPersistsInterrupted()
    {
        ProjectFixture f;
        QVERIFY(configure(f, "master_station_point_match"));
        ModeTransport transport;
        transport.autoReply = false;
        ImportPageState imports(nullptr, &transport);
        auto* state = qobject_cast<MasterStationPointMatchState*>(imports.masterPointMatch());
        const auto settleOnExit = qScopeGuard([&transport] { transport.reply(transport.pending); });
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        QTRY_VERIFY(state->canStart());
        state->start();
        QTRY_VERIFY(state->running());
        emit transport.yxReceived(500, true, 0, { });
        QTRY_COMPARE(transport.writes, 1);
        transport.connected = false;
        emit transport.channelStateChanged();
        QVERIFY(state->running());
        QVERIFY(state->stopping());
        QVERIFY(!state->canStop());
        state->pause();
        QVERIFY(!state->paused());
        QTest::qWait(20);
        QCOMPARE(f.scalar("SELECT state FROM master_station_point_match_run").toString(), QString("RUNNING"));
        QLockFile lock(f.directory.filePath(".qmlimport.lock"));
        QVERIFY(!lock.tryLock());
        imports.closeProject();
        QVERIFY(imports.hasProject());
        emit transport.yxReceived(500, false, 0, { });
        QCOMPARE(transport.writes, 1);
        transport.reply(transport.pending);
        QTRY_VERIFY(!state->busy());
        QCOMPARE(f.scalar("SELECT state FROM master_station_point_match_run").toString(), QString("INTERRUPTED"));
        QCOMPARE(f.scalar("SELECT status FROM master_station_point_match_result").toString(), QString("UPDATED"));
        QVERIFY(lock.tryLock());
    }
    void masterShutdownSettlesAtomicUpdateBeforeFinishing()
    {
        ProjectFixture f;
        QVERIFY(configure(f, "master_station_point_match"));
        ModeTransport transport;
        transport.autoReply = false;
        auto imports = std::make_unique<ImportPageState>(nullptr, &transport);
        auto* state = qobject_cast<MasterStationPointMatchState*>(imports->masterPointMatch());
        const auto settleOnExit = qScopeGuard([&transport] { transport.reply(transport.pending); });
        imports->openProject(QUrl::fromLocalFile(f.directory.path()));
        QTRY_VERIFY(state->canStart());
        state->start();
        QTRY_VERIFY(state->running());
        emit transport.yxReceived(500, true, 0, { });
        QTRY_COMPARE(transport.writes, 1);
        QTimer::singleShot(0, &transport, [&transport] { transport.reply(transport.pending); });
        imports.reset();
        QCOMPARE(f.scalar("SELECT state FROM master_station_point_match_run").toString(), QString("INTERRUPTED"));
        QCOMPARE(f.scalar("SELECT status FROM master_station_point_match_result").toString(), QString("UPDATED"));
    }
    void masterBeginFailureRequiresFreshStart()
    {
        ProjectFixture f;
        QVERIFY(configure(f, "master_station_point_match"));
        ModeTransport transport;
        ImportPageState imports(nullptr, &transport);
        auto* state = qobject_cast<MasterStationPointMatchState*>(imports.masterPointMatch());
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        QTRY_VERIFY(state->canStart());
        QSqlQuery query(f.db);
        QVERIFY(query.exec("CREATE TRIGGER reject_master_begin BEFORE INSERT ON master_station_point_match_run "
                           "BEGIN SELECT RAISE(ABORT,'injected');END"));
        state->start();
        QTRY_VERIFY(!state->busy());
        QVERIFY(state->persistenceFailed());
        QVERIFY(!state->canStop());
        QVERIFY(state->canStart());
        QCOMPARE(transport.writes, 0);
        QVERIFY(state->message().contains(QStringLiteral("重新开始")));
        QVERIFY(query.exec("DROP TRIGGER reject_master_begin"));
        state->start();
        QTRY_VERIFY(state->running());
        QVERIFY(!state->persistenceFailed());
        state->stop();
        QTRY_VERIFY(!state->busy());
        QCOMPARE(f.scalar("SELECT state FROM master_station_point_match_run").toString(), QString("INCOMPLETE"));
    }
    void masterOverflowWriteFailurePreservesEveryRecord()
    {
        ProjectFixture f;
        QVERIFY(configure(f, "master_station_point_match"));
        ModeTransport transport;
        ImportPageState imports(nullptr, &transport);
        auto* state = qobject_cast<MasterStationPointMatchState*>(imports.masterPointMatch());
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        QTRY_VERIFY(state->canStart());
        state->start();
        QTRY_VERIFY(state->running());
        QSqlQuery query(f.db);
        QVERIFY(query.exec("CREATE TRIGGER reject_master_overflow BEFORE INSERT ON master_station_point_match_result "
                           "BEGIN SELECT RAISE(ABORT,'injected');END"));
        for (int i = 0; i < 4097; ++i)
            emit transport.yxReceived(500, i % 2, 0, { });
        QTRY_VERIFY(state->persistenceFailed());
        QVERIFY(!state->running());
        QVERIFY(state->busy());
        QCOMPARE(transport.writes, 0);
        QCOMPARE(f.scalar("SELECT count(*) FROM master_station_point_match_result").toInt(), 0);
        QLockFile lock(f.directory.filePath(".qmlimport.lock"));
        QVERIFY(!lock.tryLock());
        QVERIFY(query.exec("DROP TRIGGER reject_master_overflow"));
        state->stop();
        QTRY_VERIFY(!state->busy());
        QCOMPARE(f.scalar("SELECT state FROM master_station_point_match_run").toString(), QString("PERSISTENCE_FAILED"));
        QCOMPARE(f.scalar("SELECT count(*) FROM master_station_point_match_result").toInt(), 4097);
        QCOMPARE(f.scalar("SELECT count(DISTINCT sequence) FROM master_station_point_match_result").toInt(), 4097);
        QCOMPARE(f.scalar("SELECT min(sequence) FROM master_station_point_match_result").toInt(), 1);
        QCOMPARE(f.scalar("SELECT max(sequence) FROM master_station_point_match_result").toInt(), 4097);
        QCOMPARE(f.scalar("SELECT count(*) FROM master_station_point_match_result WHERE status='CANCELLED'").toInt(), 4097);
        QVERIFY(lock.tryLock());
    }
    void sequenceNetworkAliasUsesAControl()
    {
        ProjectFixture f;
        QVERIFY(configure(f, "sequence_forwarding"));
        QSqlQuery q(f.db);
        QVERIFY(q.exec("UPDATE rcd_point SET reference='Gate.LD0.IED1.netErr' WHERE point_type=1"));
        QVERIFY(q.exec("UPDATE point_mapping SET scd_point_id=NULL WHERE rcd_point_id IN (SELECT id FROM rcd_point WHERE point_type=1)"));
        ModeTransport transport; transport.disconnectGateTarget = true;
        ImportPageState imports(nullptr, nullptr, &transport);
        auto *state = qobject_cast<SequenceManualState *>(imports.sequenceManual());
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        QTRY_VERIFY(state->canStart());
        QVERIFY(state->table()->data(state->table()->index(0, 9)).toString().contains("A网"));
        state->start();
        QTRY_VERIFY(state->active() && !state->sending());
        state->send(0, 1);
        QTRY_COMPARE(transport.writes, 1);
        QTRY_VERIFY(!state->sending());
        QVERIFY(state->active());
        QCOMPARE(transport.requestedReferences.last(), QString("Gate.LD0.IED1.netErr"));
        state->send(0, 1);
        QTRY_COMPARE(transport.writes, 2);
        QTRY_VERIFY(!state->sending());
        state->finish();
        if (!state->confirmation().isEmpty()) state->finish(true);
        QTRY_VERIFY(!state->busy());
    }
    void interruptedModesPreserveUnknownUntilLateReceipt_data()
    {
        QTest::addColumn<QString>("mode");
        QTest::newRow("master-104") << QString("master_station_point_match");
        QTest::newRow("sequence-61850") << QString("sequence_forwarding");
    }
    void interruptedModesPreserveUnknownUntilLateReceipt()
    {
        QFETCH(QString, mode);
        ProjectFixture f; QVERIFY(configure(f, mode)); ModeTransport transport; transport.autoReply = false;
        ImportPageState imports(nullptr, &transport, &transport);
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        auto *master = qobject_cast<MasterStationPointMatchState*>(imports.masterPointMatch());
        auto *sequence = qobject_cast<SequenceManualState*>(imports.sequenceManual());
        if (mode == "master_station_point_match") {
            QTRY_VERIFY(master->canStart()); master->start(); QTRY_VERIFY(master->running());
            emit transport.yxReceived(500, true, 0, {}); QTRY_COMPARE(transport.writes, 1);
            transport.connected = false; emit transport.channelStateChanged();
            QTRY_VERIFY(!master->running());
            QTRY_COMPARE(f.scalar("SELECT state FROM master_station_point_match_run").toString(), QString("INTERRUPTED"));
            QCOMPARE(f.scalar("SELECT status FROM master_station_point_match_result").toString(), QString("UNKNOWN"));
            QVERIFY(master->busy()); QVERIFY(!master->canStart()); QVERIFY(master->startHint().contains("尚未返回"));
        } else {
            QTRY_VERIFY(sequence->canStart()); sequence->start(); QTRY_VERIFY(sequence->active() && !sequence->sending());
            sequence->send(0, 1); QTRY_COMPARE(transport.writes, 1);
            transport.receiver = false; emit transport.channelStateChanged();
            QTRY_VERIFY(!sequence->active());
            QTRY_COMPARE(f.scalar("SELECT state FROM sequence_forwarding_run").toString(), QString("INTERRUPTED"));
            QCOMPARE(f.scalar("SELECT status FROM sequence_forwarding_result WHERE status='UNKNOWN'").toString(), QString("UNKNOWN"));
            QVERIFY(sequence->busy()); QVERIFY(!sequence->canStart()); QVERIFY(sequence->startHint().contains("尚未返回"));
        }
        QLockFile lock(f.directory.filePath(".qmlimport.lock")); lock.setStaleLockTime(0); QVERIFY(!lock.tryLock(0));
        transport.connected = transport.receiver = true; emit transport.channelStateChanged();
        transport.reply(transport.pending);
        if (mode == "master_station_point_match") {
            QTRY_VERIFY(!master->busy()); QTRY_VERIFY(master->canStart());
            QCOMPARE(f.scalar("SELECT status FROM master_station_point_match_result").toString(), QString("UNKNOWN"));
        } else {
            QTRY_VERIFY(!sequence->busy()); QTRY_VERIFY(sequence->canStart());
            QCOMPARE(f.scalar("SELECT status FROM sequence_forwarding_result WHERE status='UNKNOWN'").toString(), QString("UNKNOWN"));
        }
        QVERIFY(lock.tryLock(0)); lock.unlock();
    }
    void sequenceReceiverDisconnectEndsIdleBatch()
    {
        ProjectFixture f; QVERIFY(configure(f, "sequence_forwarding")); ModeTransport transport;
        ImportPageState imports(nullptr, nullptr, &transport); auto *state = qobject_cast<SequenceManualState*>(imports.sequenceManual());
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); QTRY_VERIFY(state->canStart());
        state->start(); QTRY_VERIFY(state->active() && !state->sending());
        transport.receiver = false; emit transport.channelStateChanged();
        QTRY_VERIFY(!state->busy());
        QCOMPARE(f.scalar("SELECT state FROM sequence_forwarding_run").toString(), QString("INTERRUPTED"));
        QVERIFY(state->message().contains("断开")); QCOMPARE(transport.writes, 0);
        transport.receiver = true; emit transport.channelStateChanged(); QTRY_VERIFY(state->canStart());
    }
    void sequenceTracksNewlyConnectedAndIndividualIed()
    {
        ProjectFixture f; QVERIFY(configure(f, "sequence_forwarding")); ModeTransport transport; transport.receiver = false;
        ImportPageState imports(nullptr, nullptr, &transport); auto *state = qobject_cast<SequenceManualState*>(imports.sequenceManual());
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); QTRY_VERIFY(state->canStart());
        state->start(); QTRY_VERIFY(state->active() && !state->sending());
        emit transport.channelStateChanged(); QVERIFY(state->active());
        transport.receiver = true; emit transport.channelStateChanged(); QVERIFY(state->active());
        state->filter(PointType::YC, "", false);
        const auto reference = state->table()->data(state->table()->index(0, 11)).toString(); QVERIFY(!reference.isEmpty());
        transport.unavailableChannels.insert(reference); emit transport.channelStateChanged();
        QTRY_VERIFY(!state->busy());
        QCOMPARE(f.scalar("SELECT state FROM sequence_forwarding_run").toString(), QString("INTERRUPTED"));
        QVERIFY(state->message().contains("IED")); QCOMPARE(transport.writes, 0);
    }
    void sequenceGateDoesNotMaskOtherIedDisconnect()
    {
        ProjectFixture f; QVERIFY(configure(f, "sequence_forwarding")); QSqlQuery q(f.db);
        QVERIFY(q.exec("UPDATE rcd_point SET reference='Gate.LD0.IED1.netErr' WHERE point_type=1"));
        QVERIFY(q.exec("UPDATE point_mapping SET scd_point_id=NULL WHERE rcd_point_id IN (SELECT id FROM rcd_point WHERE point_type=1)"));
        ModeTransport transport; transport.autoReply = false;
        ImportPageState imports(nullptr, nullptr, &transport); auto *state = qobject_cast<SequenceManualState*>(imports.sequenceManual());
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); QTRY_VERIFY(state->canStart());
        state->start(); QTRY_VERIFY(state->active() && !state->sending());
        state->send(0, 1); QTRY_COMPARE(transport.writes, 1);
        transport.disconnectedIeds.insert("IED2"); emit transport.channelStateChanged();
        transport.reply(transport.pending); QTRY_VERIFY(!state->busy());
        QCOMPARE(f.scalar("SELECT state FROM sequence_forwarding_run").toString(), QString("INTERRUPTED"));
        QCOMPARE(transport.writes, 1);
    }
    void sequenceOneOfTwoIedSessionsDisconnects()
    {
        ProjectFixture f; QVERIFY(configure(f, "sequence_forwarding")); ModeTransport transport;
        transport.sessions = {QVariantMap{{"id", "a"}, {"ied", "IED1"}, {"leg", "A"}},
                              QVariantMap{{"id", "b"}, {"ied", "IED1"}, {"leg", "B"}}};
        ImportPageState imports(nullptr, nullptr, &transport); auto *state = qobject_cast<SequenceManualState*>(imports.sequenceManual());
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); QTRY_VERIFY(state->canStart());
        state->start(); QTRY_VERIFY(state->active() && !state->sending());
        transport.sessions.removeFirst(); emit transport.channelStateChanged();
        QTRY_VERIFY(!state->busy());
        QCOMPARE(f.scalar("SELECT state FROM sequence_forwarding_run").toString(), QString("INTERRUPTED"));
        QVERIFY(state->message().contains("会话")); QCOMPARE(transport.writes, 0);
    }
    void sequenceGateExemptsOnlyItsNetworkLeg()
    {
        ProjectFixture f; QVERIFY(configure(f, "sequence_forwarding")); QSqlQuery q(f.db);
        QVERIFY(q.exec("UPDATE rcd_point SET reference='Gate.LD0.IED1.netErr' WHERE point_type=1"));
        QVERIFY(q.exec("UPDATE point_mapping SET scd_point_id=NULL WHERE rcd_point_id IN (SELECT id FROM rcd_point WHERE point_type=1)"));
        ModeTransport transport; transport.autoReply = false;
        transport.sessions = {QVariantMap{{"id", "a"}, {"ied", "IED1"}, {"leg", "A"}},
                              QVariantMap{{"id", "b"}, {"ied", "IED1"}, {"leg", "B"}}};
        ImportPageState imports(nullptr, nullptr, &transport); auto *state = qobject_cast<SequenceManualState*>(imports.sequenceManual());
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); QTRY_VERIFY(state->canStart());
        state->start(); QTRY_VERIFY(state->active() && !state->sending());
        state->send(0, 1); QTRY_COMPARE(transport.writes, 1);
        transport.reply(transport.pending); QTRY_VERIFY(!state->sending());
        transport.sessions.removeFirst(); emit transport.channelStateChanged(); QVERIFY(state->active());
        transport.sessions.clear(); emit transport.channelStateChanged();
        QTRY_VERIFY(!state->busy());
        QCOMPARE(f.scalar("SELECT state FROM sequence_forwarding_run").toString(), QString("INTERRUPTED"));
    }
    void manualMixedBatchValuesAndHistory()
    {
        ProjectFixture f;
        QVERIFY(configure(f, "sequence_forwarding"));
        ModeTransport transport;
        ImportPageState imports(nullptr, nullptr, &transport);
        auto* state = qobject_cast<SequenceManualState*>(imports.sequenceManual());
        auto* report = qobject_cast<ReportPageState*>(imports.report());
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        QTRY_VERIFY(state->canStart());
        QCOMPARE(state->table()->rowCount(), 1);
        state->start();
        QTRY_VERIFY(state->active());
        QTRY_VERIFY(!state->sending());
        QVERIFY(imports.pointMatchBusy());
        imports.closeProject();
        QVERIFY(imports.hasProject());
        state->send(0, 0);
        QCOMPARE(transport.writes, 0);
        state->send(0, 1);
        QTRY_COMPARE(transport.writes, 1);
        QTRY_VERIFY(!state->sending());
        QVERIFY(transport.current);
        state->send(0, 1);
        QTRY_COMPARE(transport.writes, 2);
        QTRY_VERIFY(!state->sending());
        QVERIFY(!transport.current);
        QVERIFY(state->table()->data(state->table()->index(0, 10)).toString().contains("已验收"));
        state->filter(2, "", false);
        QCOMPARE(state->table()->rowCount(), 1);
        state->send(0, 1);
        QTRY_COMPARE(transport.writes, 3);
        QTRY_VERIFY(!state->sending());
        QCOMPARE(transport.measurement, 8.1);
        QCOMPARE(state->table()->data(state->table()->index(0, 4)).toString(), QString("8.2"));
        state->finish();
        QTRY_VERIFY(!state->busy());
        QVERIFY(state->confirmation().isEmpty());
        QCOMPARE(f.scalar("SELECT count(*) FROM sequence_forwarding_run").toInt(), 1);
        QCOMPARE(f.scalar("SELECT count(*) FROM sequence_forwarding_attempt").toInt(), 3);
        QCOMPARE(f.scalar("SELECT state FROM sequence_forwarding_run").toString(), QString("COMPLETED"));
        report->setActive(true);
        QTRY_VERIFY(!report->busy());
        QCOMPARE(report->runs().size(), 1);
        report->exportReport(QUrl::fromLocalFile(f.directory.filePath("sequence.xlsx")));
        QTRY_VERIFY(!report->exporting());
        QVERIFY2(QFileInfo::exists(f.directory.filePath("sequence.xlsx")), qPrintable(report->message()));
        report->exportReport(QUrl::fromLocalFile(f.directory.filePath("sequence.pdf")));
        QTRY_VERIFY(!report->exporting());
        QVERIFY2(QFileInfo::exists(f.directory.filePath("sequence.pdf")), qPrintable(report->message()));
        state->filter(1, "", false);
        state->start();
        QTRY_VERIFY(state->active());
        QTRY_VERIFY(!state->sending());
        QVERIFY(!state->table()->data(state->table()->index(0, 10)).toString().contains("已验收"));
        state->send(0, 1);
        QTRY_COMPARE(transport.writes, 4);
        QTRY_VERIFY(!state->sending());
        QVERIFY(!state->table()->data(state->table()->index(0, 10)).toString().contains("已验收"));
        state->finish();
        QVERIFY(!state->confirmation().isEmpty());
        state->cancelConfirmation();
        QVERIFY(state->active());
        state->finish();
        state->finish(true);
        QTRY_VERIFY(!state->busy());
        report->refresh();
        QTRY_VERIFY(!report->busy());
        QCOMPARE(report->runs().size(), 2);
        report->selectRun(1);
        QTRY_VERIFY(!report->busy());
        QCOMPARE(report->summary().value("runId").toInt(), 1);
        imports.closeProject();
        QVERIFY(!imports.hasProject());
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        QTRY_VERIFY(state->canStart());
        QVERIFY(state->table()->data(state->table()->index(0, 10)).toString().contains("已验收"));
    }
    void sequenceCountsTrackLatestPointUpdate()
    {
        ProjectFixture f;
        QVERIFY(configure(f, "sequence_forwarding"));
        PointTableStore points;
        points.setDatabase(f.db);
        QVERIFY(points.saveMasterPoint(1, 103, "未关联主站点", "", PointType::YX, 502, 1, 3) > 0);
        ModeTransport transport;
        ImportPageState imports(nullptr, nullptr, &transport);
        auto* state = qobject_cast<SequenceManualState*>(imports.sequenceManual());
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        QTRY_VERIFY(state->canStart());
        QCOMPARE(state->pointCount(), 2);
        QCOMPARE(state->succeededCount(), 0);
        QCOMPARE(state->failedCount(), 0);
        QCOMPARE(state->exceptionCount(), 1);
        QCOMPARE(state->table()->rowCount(), 2);
        QCOMPARE(state->table()->columnCount(), 13);
        QCOMPARE(state->table()->headerData(9, Qt::Horizontal).toString(), QString("映射状态"));
        QCOMPARE(state->table()->headerData(10, Qt::Horizontal).toString(), QString("问题说明"));
        const QString yxMapping = state->table()->data(state->table()->index(0, 9)).toString();
        QCOMPARE(yxMapping, QString("RCD → SCD 已关联"));
        QVERIFY(yxMapping != state->table()->data(state->table()->index(0, 5)).toString());
        QCOMPARE(state->table()->data(state->table()->index(1, 5)).toString(), QString("不可执行"));
        QCOMPARE(state->table()->data(state->table()->index(1, 9)).toString(), QString("未关联 RCD"));
        state->filter(PointType::YX, "no matching point", true);
        QCOMPARE(state->table()->rowCount(), 0);
        QCOMPARE(state->pointCount(), 2);
        QCOMPARE(state->exceptionCount(), 1);
        QVERIFY(state->failuresOnly());
        state->start();
        QTRY_VERIFY(state->active() && !state->sending());
        QCOMPARE(f.scalar("SELECT count(*) FROM sequence_forwarding_result").toInt(), 2);
        QCOMPARE(state->table()->rowCount(), 0);
        state->filter(PointType::YX, "", false);
        QCOMPARE(state->table()->data(state->table()->index(0, 9)).toString(), yxMapping);
        // Only the master point name dispatches; reordered status/choice columns do not.
        for (int column : {0, 5, 7, 9})
            state->send(0, column);
        QCOMPARE(transport.writes, 0);
        state->send(0, 1);
        QTRY_COMPARE(transport.writes, 1);
        QTRY_VERIFY(!state->sending());
        QCOMPARE(state->succeededCount(), 1);
        QCOMPARE(state->failedCount(), 0);
        QCOMPARE(state->table()->data(state->table()->index(0, 9)).toString(), yxMapping);
        state->send(0, 1);
        QTRY_COMPARE(transport.writes, 2);
        QTRY_VERIFY(!state->sending());
        QCOMPARE(state->succeededCount(), 1);
        QCOMPARE(state->table()->data(state->table()->index(0, 6)).toString(), QString("分"));
        QCOMPARE(state->table()->data(state->table()->index(0, 9)).toString(), yxMapping);
        state->filter(PointType::YX, "no matching point", true);
        QCOMPARE(state->table()->rowCount(), 0);
        QCOMPARE(state->pointCount(), 2);
        QCOMPARE(state->succeededCount(), 1);
        QCOMPARE(state->failedCount(), 0);
        state->filter(PointType::YC, "", false);
        QCOMPARE(state->pointCount(), 1);
        QCOMPARE(state->succeededCount(), 0);
        QCOMPARE(state->failedCount(), 0);
        QCOMPARE(state->exceptionCount(), 0);
        const QString ycMapping = state->table()->data(state->table()->index(0, 9)).toString();
        QCOMPARE(ycMapping, QString("RCD → SCD 已关联"));
        transport.accept = false;
        state->send(0, 1);
        QTRY_COMPARE(transport.writes, 3);
        QTRY_VERIFY(!state->sending());
        QCOMPARE(state->succeededCount(), 0);
        QCOMPARE(state->failedCount(), 1);
        QCOMPARE(state->exceptionCount(), 1);
        QCOMPARE(state->table()->data(state->table()->index(0, 4)).toString(), QString("8.1"));
        QCOMPARE(state->table()->data(state->table()->index(0, 9)).toString(), ycMapping);
        state->filter(PointType::YC, "no matching point", true);
        QCOMPARE(state->table()->rowCount(), 0);
        QCOMPARE(state->pointCount(), 1);
        QCOMPARE(state->failedCount(), 1);
        QCOMPARE(state->exceptionCount(), 1);
        state->filter(PointType::YC, "", false);
        transport.accept = true;
        transport.autoReply = false;
        const auto settleOnExit = qScopeGuard([&transport] { transport.reply(transport.pending); });
        state->send(0, 1);
        QTRY_COMPARE(transport.writes, 4);
        QVERIFY(state->sending());
        QCOMPARE(state->table()->data(state->table()->index(0, 5)).toString(), QString("执行中"));
        QCOMPARE(state->table()->data(state->table()->index(0, 5), Qt::UserRole + 4).toString(), QString("SENDING"));
        QCOMPARE(state->table()->data(state->table()->index(0, 9)).toString(), ycMapping);
        QCOMPARE(state->failedCount(), 1);
        QCOMPARE(state->succeededCount(), 0);
        QCOMPARE(state->exceptionCount(), 1);
        transport.reply(transport.pending);
        QTRY_VERIFY(!state->sending());
        QCOMPARE(state->succeededCount(), 1);
        QCOMPARE(state->failedCount(), 0);
        QCOMPARE(state->exceptionCount(), 0);
        QCOMPARE(state->table()->data(state->table()->index(0, 4)).toString(), QString("8.2"));
        QCOMPARE(state->table()->data(state->table()->index(0, 6)).toString(), QString("8.1"));
        QCOMPARE(state->table()->data(state->table()->index(0, 9)).toString(), ycMapping);
        state->finish();
        QTRY_VERIFY(!state->busy());
        QCOMPARE(state->succeededCount(), 1);
        QCOMPARE(state->failedCount(), 0);
        QCOMPARE(state->table()->data(state->table()->index(0, 9)).toString(), ycMapping);
        state->filter(PointType::YX, "", false);
        QCOMPARE(state->pointCount(), 2);
        QCOMPARE(state->succeededCount(), 1);
        QCOMPARE(state->failedCount(), 0);
        QCOMPARE(state->table()->data(state->table()->index(0, 9)).toString(), yxMapping);
        QCOMPARE(f.scalar("SELECT count(*) FROM sequence_forwarding_attempt").toInt(), 4);
        state->start();
        QTRY_VERIFY(state->active() && !state->sending());
        QCOMPARE(state->pointCount(), 2);
        QCOMPARE(state->succeededCount(), 0);
        QCOMPARE(state->failedCount(), 0);
        state->finish();
        QVERIFY(!state->confirmation().isEmpty());
        state->finish(true);
        QTRY_VERIFY(!state->busy());
    }
    void sequenceClearDisplayPreservesHistory()
    {
        ProjectFixture f;
        QVERIFY(configure(f, "sequence_forwarding"));
        PointTableStore points;
        points.setDatabase(f.db);
        QVERIFY(points.saveMasterPoint(1, 103, "未关联主站点", "", PointType::YX, 502, 1, 3) > 0);
        ModeTransport transport;
        ImportPageState imports(nullptr, nullptr, &transport);
        auto* state = qobject_cast<SequenceManualState*>(imports.sequenceManual());
        auto* report = qobject_cast<ReportPageState*>(imports.report());
        state->clearDisplay();
        QCOMPARE(state->table()->rowCount(), 0);
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        QTRY_VERIFY(state->canStart());
        const QString unavailableReason = state->table()->data(state->table()->index(1, 10)).toString();
        QVERIFY(!unavailableReason.isEmpty());
        state->start();
        QTRY_VERIFY(state->active() && !state->sending());
        state->send(0, 1);
        QTRY_COMPARE(transport.writes, 1);
        QTRY_VERIFY(!state->sending());
        const QString activeStatus = state->table()->data(state->table()->index(0, 5)).toString();
        state->clearDisplay();
        QCOMPARE(state->succeededCount(), 1);
        QCOMPARE(state->table()->data(state->table()->index(0, 5)).toString(), activeStatus);
        state->send(0, 1);
        QTRY_COMPARE(transport.writes, 2);
        QTRY_VERIFY(!state->sending());
        QVERIFY(state->table()->data(state->table()->index(0, 10)).toString().contains("已验收"));
        state->filter(PointType::YC, "", false);
        state->send(0, 1);
        QTRY_COMPARE(transport.writes, 3);
        QTRY_VERIFY(!state->sending());
        QCOMPARE(state->table()->data(state->table()->index(0, 4)).toString(), QString("8.2"));
        transport.autoReply = false;
        transport.accept = false;
        const auto settleOnExit = qScopeGuard([&transport] { transport.reply(transport.pending); });
        state->send(0, 1);
        QTRY_COMPARE(transport.writes, 4);
        QVERIFY(state->sending());
        state->filter(PointType::YC, "", true);
        state->clearDisplay();
        QVERIFY(state->failuresOnly());
        QCOMPARE(state->table()->data(state->table()->index(0, 5), Qt::UserRole + 4).toString(), QString("SENDING"));
        transport.reply(transport.pending);
        QTRY_VERIFY(!state->sending());
        QCOMPARE(state->failedCount(), 1);
        state->finish();
        QTRY_VERIFY(!state->busy());
        report->setActive(true);
        QTRY_VERIFY(!report->busy());
        QCOMPARE(report->runs().size(), 1);
        auto savedSummary = report->summary();
        savedSummary.remove("generated");
        const int resultCount = f.scalar("SELECT count(*) FROM sequence_forwarding_result").toInt();
        QCOMPARE(f.scalar("SELECT count(*) FROM sequence_forwarding_attempt").toInt(), 4);
        state->filter(PointType::YX, "主站1", true);
        QCOMPARE(state->table()->rowCount(), 0);
        state->clearDisplay();
        QVERIFY(!state->failuresOnly());
        QCOMPARE(state->table()->rowCount(), 1);
        QCOMPARE(state->succeededCount(), 0);
        QCOMPARE(state->failedCount(), 0);
        QCOMPARE(state->table()->data(state->table()->index(0, 5)).toString(), QString("待执行"));
        for (int column : {6, 10, 12})
            QCOMPARE(state->table()->data(state->table()->index(0, column)).toString(), QString());
        state->filter(PointType::YX, "", false);
        QCOMPARE(state->table()->rowCount(), 2);
        QCOMPARE(state->pointCount(), 2);
        QCOMPARE(state->exceptionCount(), 1);
        QCOMPARE(state->table()->data(state->table()->index(1, 5)).toString(), QString("不可执行"));
        QCOMPARE(state->table()->data(state->table()->index(1, 10)).toString(), unavailableReason);
        state->filter(PointType::YC, "", false);
        QCOMPARE(state->succeededCount(), 0);
        QCOMPARE(state->failedCount(), 0);
        QCOMPARE(state->exceptionCount(), 0);
        QCOMPARE(state->table()->data(state->table()->index(0, 4)).toString(), QString("8.2"));
        QCOMPARE(state->table()->data(state->table()->index(0, 5)).toString(), QString("待执行"));
        for (int column : {6, 10, 12})
            QCOMPARE(state->table()->data(state->table()->index(0, column)).toString(), QString());
        QCOMPARE(transport.writes, 4);
        QCOMPARE(transport.measurement, 8.1);
        QCOMPARE(f.scalar("SELECT count(*) FROM sequence_forwarding_attempt").toInt(), 4);
        QCOMPARE(f.scalar("SELECT count(*) FROM sequence_forwarding_result").toInt(), resultCount);
        report->refresh();
        QTRY_VERIFY(!report->busy());
        auto refreshedSummary = report->summary();
        refreshedSummary.remove("generated");
        QCOMPARE(refreshedSummary, savedSummary);
        state->filter(PointType::YX, "", false);
        state->reload();
        QTRY_VERIFY(state->canStart());
        QVERIFY(state->table()->data(state->table()->index(0, 10)).toString().contains("已验收"));
        QCOMPARE(state->table()->data(state->table()->index(1, 10)).toString(), unavailableReason);
        state->clearDisplay();
        transport.accept = true;
        transport.autoReply = true;
        state->start();
        QTRY_VERIFY(state->active() && !state->sending());
        state->send(0, 1);
        QTRY_COMPARE(transport.writes, 5);
        QTRY_VERIFY(!state->sending());
        QCOMPARE(state->succeededCount(), 1);
        state->finish();
        QVERIFY(!state->confirmation().isEmpty());
        state->finish(true);
        QTRY_VERIFY(!state->busy());
    }
    void readinessFailedValueAndStopSettlement()
    {
        ProjectFixture f;
        QVERIFY(configure(f, "sequence_forwarding"));
        ModeTransport transport;
        ImportPageState imports(nullptr, nullptr, &transport);
        auto* state = qobject_cast<SequenceManualState*>(imports.sequenceManual());
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        QTRY_VERIFY(state->canStart());
        transport.server=false;QVERIFY(!state->canStart());state->start();QVERIFY(!state->active());
        transport.server=true;emit transport.channelStateChanged();
        state->start();
        QTRY_VERIFY(state->active());
        QTRY_VERIFY(!state->sending());
        transport.receiver = false;
        state->send(0, 1);
        QCOMPARE(transport.writes, 0);
        QVERIFY(state->message().contains("IED"));
        transport.receiver = true;
        emit transport.channelStateChanged();
        QTRY_VERIFY(state->table()->data(state->table()->index(0, 10)).toString().isEmpty());
        state->filter(2, "", false);
        transport.accept = false;
        state->send(0, 1);
        QTRY_COMPARE(transport.writes, 1);
        QTRY_VERIFY(!state->sending());
        QCOMPARE(state->table()->data(state->table()->index(0, 4)).toString(), QString("8.1"));
        transport.accept = true;
        transport.autoReply = false;
        state->send(0, 1);
        QTRY_COMPARE(transport.writes, 2);
        QVERIFY(state->sending());
        state->stopServices();
        QVERIFY(state->active());
        QVERIFY(state->sending());
        transport.reply(transport.pending);
        QTRY_VERIFY(!state->busy());
        QCOMPARE(f.scalar("SELECT state FROM sequence_forwarding_run").toString(), QString("INTERRUPTED"));
        QCOMPARE(f.scalar("SELECT count(*) FROM sequence_forwarding_attempt").toInt(), 2);
    }
    void persistenceFailurePreventsDispatchAndRecovers()
    {
        ProjectFixture f;
        QVERIFY(configure(f, "sequence_forwarding"));
        ModeTransport transport;
        ImportPageState imports(nullptr, nullptr, &transport);
        auto* state = qobject_cast<SequenceManualState*>(imports.sequenceManual());
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        QTRY_VERIFY(state->canStart());
        state->start();
        QTRY_VERIFY(state->active());
        QTRY_VERIFY(!state->sending());
        QSqlQuery query(f.db);
        QVERIFY(
            query.exec("CREATE TRIGGER reject_dispatch BEFORE UPDATE OF status ON sequence_forwarding_result "
                       "WHEN NEW.status='IN_PROGRESS' BEGIN SELECT RAISE(ABORT,'injected');END"));
        state->send(0, 1);
        QTRY_VERIFY(!state->busy());
        QCOMPARE(transport.writes, 0);
        QCOMPARE(
            f.scalar("SELECT state FROM sequence_forwarding_run").toString(), QString("PERSISTENCE_FAILED"));
        QVERIFY(query.exec("DROP TRIGGER reject_dispatch"));
        state->start();
        QTRY_VERIFY(state->active());
        QTRY_VERIFY(!state->sending());
        state->finish();
        QVERIFY(!state->confirmation().isEmpty());
        state->finish(true);
        QTRY_VERIFY(!state->busy());
        QCOMPARE(f.scalar("SELECT count(*) FROM sequence_forwarding_run").toInt(),
            1); // Empty second batch discarded.
    }
    void masterWriteFailureRetainsRunAndAllowsRetry_data()
    {
        QTest::addColumn<bool>("stopServices");
        QTest::newRow("retry-save") << false;
        QTest::newRow("stop-services-retry") << true;
    }
    void masterWriteFailureRetainsRunAndAllowsRetry()
    {
        QFETCH(bool, stopServices);
        ProjectFixture f;
        QVERIFY(configure(f, "master_station_point_match"));
        ModeTransport transport;
        ImportPageState imports(nullptr, &transport);
        auto* state = qobject_cast<MasterStationPointMatchState*>(imports.masterPointMatch());
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        QTRY_VERIFY(state->canStart());
        state->start();
        QTRY_VERIFY(state->running());
        QSqlQuery query(f.db);
        QVERIFY(query.exec("CREATE TRIGGER reject_master BEFORE INSERT ON master_station_point_match_result "
                           "BEGIN SELECT RAISE(ABORT,'injected');END"));
        emit transport.yxReceived(500, true, 0, { });
        QTRY_VERIFY(state->persistenceFailed());
        QVERIFY(state->busy());
        QVERIFY(!state->running());
        QVERIFY(state->canStop());
        emit transport.yxReceived(500, false, 0, { });
        QCOMPARE(transport.writes, 1);
        imports.closeProject();
        QVERIFY(imports.hasProject());
        QVERIFY(query.exec("DROP TRIGGER reject_master"));
        if (stopServices)
            state->stopServices();
        else
            state->stop();
        QTRY_VERIFY(!state->busy());
        QCOMPARE(f.scalar("SELECT state FROM master_station_point_match_run").toString(),
            QString("PERSISTENCE_FAILED"));
        QCOMPARE(f.scalar("SELECT count(*) FROM master_station_point_match_result").toInt(), 1);
    }
    void sequenceChildChoicesKeepPointOrderAndSelection()
    {
        ProjectFixture f;
        QVERIFY(configure(f, "sequence_forwarding"));
        PointTableStore points;
        points.setDatabase(f.db);
        const auto yx = points.loadRcdPointByPointNo(1, 7);
        const auto yc = points.loadRcdPointByPointNo(1, 8);
        ModeTransport transport;
        ImportPageState imports(nullptr, nullptr, &transport);
        auto* state = qobject_cast<SequenceManualState*>(imports.sequenceManual());
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        QTRY_VERIFY(state->ready());
        auto* table = state->table();
        QCOMPARE(table->rowCount(), 1);
        QCOMPARE(table->columnCount(), 13);
        QCOMPARE(table->data(table->index(0, 9)).toString(), QString("RCD → SCD 已关联"));
        QVERIFY(table->data(table->index(0, 7), Qt::UserRole + 1).toList().isEmpty());
        QCOMPARE(table->data(table->index(0, 7)).toString(), QStringLiteral("无子信号"));
        QCOMPARE(table->data(table->index(0, 7), Qt::UserRole + 2).toInt(), -1);

        QSqlQuery query(f.db);
        QVERIFY(query.exec("UPDATE rcd_point SET order_index=0 WHERE point_no=7"));
        state->reload();
        QTRY_VERIFY(state->ready());
        QCOMPARE(table->data(table->index(0, 5)).toString(), QString("不可执行"));
        QCOMPARE(table->data(table->index(0, 9)).toString(), QString("RCD → SCD 已关联"));
        QVERIFY(!table->data(table->index(0, 10)).toString().isEmpty());
        QVERIFY(query.exec(QString("UPDATE rcd_point SET order_index=%1 WHERE point_no=7").arg(yx.orderIndex)));
        QVERIFY(query.exec("UPDATE rcd_point SET reference='DST/synthetic'"));
        QVERIFY(points.saveRcdMergedMember(1, yc.id, 2, "missing-yc", false, "测量缺失") > 0);
        const int fallback = points.saveRcdMergedMember(1, yx.id, 3, "fallback-yx", false, "", " ");
        const int ycMember = points.saveRcdMergedMember(1, yc.id, 1, yc.reference, true);
        const int described = points.saveRcdMergedMember(1, yx.id, 2, "missing-yx", false, " 描述B ", "ignored");
        const int aliased = points.saveRcdMergedMember(1, yx.id, 1, yx.reference, true, "   ", " 别名A ");
        QVERIFY(fallback > 0 && ycMember > 0 && described > 0 && aliased > 0);
        QVERIFY(points.saveMasterPoint(1, 103, "未关联主站点", "", PointType::YX, 502, 1, 3) > 0);
        state->reload();
        QTRY_VERIFY(state->ready());
        QCOMPARE(table->rowCount(), 2);
        const auto choices = table->data(table->index(0, 7), Qt::UserRole + 1).toList();
        QCOMPARE(choices.size(), 3);
        QCOMPARE(choices[0].toMap().value("id").toInt(), aliased);
        QCOMPARE(choices[1].toMap().value("id").toInt(), described);
        QCOMPARE(choices[2].toMap().value("id").toInt(), fallback);
        QCOMPARE(choices[0].toMap().value("text").toString(), QString(" 别名A "));
        QCOMPARE(choices[1].toMap().value("text").toString(), QString(" 描述B "));
        QCOMPARE(choices[2].toMap().value("text").toString(), QString("fallback-yx"));
        QCOMPARE(table->data(table->index(0, 7), Qt::UserRole + 2).toInt(), 0);
        QCOMPARE(table->data(table->index(0, 11)).toString(), yx.reference);
        QCOMPARE(table->data(table->index(0, 9)).toString(), QString("合成信号 → 子信号"));
        QVERIFY(table->data(table->index(1, 7), Qt::UserRole + 1).toList().isEmpty());
        QCOMPARE(table->data(table->index(1, 5)).toString(), QString("不可执行"));
        QCOMPARE(table->data(table->index(1, 9)).toString(), QString("未关联 RCD"));
        state->selectChild(0, 1);
        QTRY_VERIFY(!state->busy());
        QCOMPARE(table->data(table->index(0, 7), Qt::UserRole + 2).toInt(), 1);
        QCOMPARE(table->data(table->index(0, 7)).toString(), QString(" 描述B "));
        QCOMPARE(table->data(table->index(0, 5)).toString(), QString("不可执行"));
        QCOMPARE(table->data(table->index(0, 9)).toString(), QString("未关联 SCD"));
        QVERIFY(!table->data(table->index(0, 10)).toString().isEmpty());
        QCOMPARE(table->data(table->index(0, 0), Qt::UserRole + 5).toString(), QString("BLOCKED"));
        QVERIFY(table->data(table->index(0, 7), Qt::UserRole + 3).toBool());
        QCOMPARE(table->data(table->index(0, 11)).toString(), QString());
        state->selectChild(0, 0);
        QTRY_VERIFY(!state->busy());
        QCOMPARE(table->data(table->index(0, 5)).toString(), QString("待执行"));
        QCOMPARE(table->data(table->index(0, 9)).toString(), QString("合成信号 → 子信号"));
        QCOMPARE(table->data(table->index(0, 10)).toString(), QString());
        QCOMPARE(table->data(table->index(0, 0), Qt::UserRole + 5).toString(), QString("READY"));
        QVERIFY(table->data(table->index(0, 0), Qt::UserRole + 6).toString().isEmpty());
        QCOMPARE(table->data(table->index(0, 11)).toString(), yx.reference);
        state->filter(PointType::YC, "", false);
        QCOMPARE(table->rowCount(), 1);
        const auto ycChoices = table->data(table->index(0, 7), Qt::UserRole + 1).toList();
        QCOMPARE(ycChoices.size(), 2);
        QCOMPARE(ycChoices[0].toMap().value("id").toInt(), ycMember);
        QCOMPARE(ycChoices[0].toMap().value("text").toString(), yc.reference);
        QCOMPARE(table->data(table->index(0, 7), Qt::UserRole + 2).toInt(), 0);
        QCOMPARE(table->data(table->index(0, 11)).toString(), yc.reference);
        QCOMPARE(table->data(table->index(0, 5)).toString(), QString("待执行"));
        QCOMPARE(table->data(table->index(0, 9)).toString(), QString("合成信号 → 子信号"));
        state->selectChild(0, 1);
        QTRY_VERIFY(!state->busy());
        QCOMPARE(table->data(table->index(0, 5)).toString(), QString("不可执行"));
        QCOMPARE(table->data(table->index(0, 9)).toString(), QString("未关联 SCD"));
        state->selectChild(0, 0);
        QTRY_VERIFY(!state->busy());
        QCOMPARE(table->data(table->index(0, 9)).toString(), QString("合成信号 → 子信号"));
    }
    void sequenceBatchFreezesChildAndSeparatesTargetCoverage()
    {
        ProjectFixture f;
        QVERIFY(configure(f, "sequence_forwarding"));
        PointTableStore points;
        points.setDatabase(f.db);
        const auto yx = points.loadRcdPointByPointNo(1, 7);
        const auto other = points.loadRcdPointByPointNo(1, 8);
        QSqlQuery query(f.db);
        QVERIFY(query.exec("UPDATE rcd_point SET reference='DST/synthetic' WHERE point_no=7"));
        query.prepare("UPDATE scd_point SET point_type=1 WHERE reference=?");
        query.addBindValue(other.reference);
        QVERIFY(query.exec());
        const int childA = points.saveRcdMergedMember(1, yx.id, 1, yx.reference, true, "子信号 A");
        const int childB = points.saveRcdMergedMember(1, yx.id, 2, other.reference, false, "子信号 B");
        QVERIFY(childA > 0 && childB > 0);
        ModeTransport transport;
        ImportPageState imports(nullptr, nullptr, &transport);
        auto* state = qobject_cast<SequenceManualState*>(imports.sequenceManual());
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        QTRY_VERIFY(state->canStart());
        auto* table = state->table();

        state->selectChild(0, 1);
        QTRY_VERIFY(!state->busy());
        QCOMPARE(points.loadRcdPointByPointNo(1, 7).selectedMergedReference, other.reference);
        state->selectChild(0, 0);
        QTRY_VERIFY(!state->busy());
        state->start();
        QTRY_VERIFY(state->active() && !state->sending());
        state->send(0, 1);
        QTRY_COMPARE(transport.writes, 1);
        QTRY_VERIFY(!state->sending());
        state->selectChild(0, 1);
        QCOMPARE(table->data(table->index(0, 7), Qt::UserRole + 2).toInt(), 0);
        QCOMPARE(points.loadRcdPointByPointNo(1, 7).selectedMergedReference, yx.reference);

        // Direct callers must observe the same batch guard as the page state.
        SequenceManualWrite selection;
        selection.kind = SequenceManualWrite::Select;
        selection.rcdPointId = yx.id;
        selection.memberId = childB;
        const auto rejected = SequenceManualRepository::write(f.directory.path(), selection);
        QVERIFY(!rejected.error.isEmpty());
        QCOMPARE(points.loadRcdPointByPointNo(1, 7).selectedMergedReference, yx.reference);
        state->send(0, 1);
        QTRY_COMPARE(transport.writes, 2);
        QTRY_VERIFY(!state->sending());
        QCOMPARE(transport.requestedReferences, (QStringList { yx.reference, yx.reference }));
        QCOMPARE(table->data(table->index(0, 5)).toString(), QString("模型已更新"));
        QCOMPARE(table->data(table->index(0, 0), Qt::UserRole + 4).toString(), QString("ACCEPTED"));
        state->finish();
        QTRY_VERIFY(!state->busy());

        state->selectChild(0, 1);
        QTRY_VERIFY(!state->busy());
        QCOMPARE(table->data(table->index(0, 5)).toString(), QString("待执行"));
        QCOMPARE(table->data(table->index(0, 6)).toString(), QString());
        QCOMPARE(state->succeededCount(), 0);
        state->reload();
        QTRY_VERIFY(state->canStart());
        QCOMPARE(table->data(table->index(0, 5)).toString(), QString("待执行"));
        state->start();
        QTRY_VERIFY(state->active() && !state->sending());
        transport.current = true;
        state->send(0, 1);
        QTRY_COMPARE(transport.writes, 3);
        QTRY_VERIFY(!state->sending());
        QCOMPARE(transport.requestedReferences.last(), other.reference);
        state->finish();
        QVERIFY(!state->confirmation().isEmpty());
        state->finish(true);
        QTRY_VERIFY(!state->busy());
        QVERIFY(table->data(table->index(0, 0), Qt::UserRole + 4).toString() != QString("ACCEPTED"));

        SequenceForwardingStore store;
        store.setDatabase(f.db);
        const auto runs = store.loadRuns(1);
        QCOMPARE(runs.size(), 2);
        QCOMPARE(store.loadResults(runs[1].id).first().scdReference, yx.reference);
        QCOMPARE(store.loadResults(runs[0].id).first().scdReference, other.reference);
        const auto progress = store.loadAcceptanceProgress(1).value(yx.id);
        QVERIFY(progress.value(yx.reference).isAccepted(PointType::YX));
        QVERIFY(!progress.value(other.reference).isAccepted(PointType::YX));
        state->selectChild(0, 0);
        QTRY_VERIFY(!state->busy());
        QCOMPARE(table->data(table->index(0, 5)).toString(), QString("模型已更新"));
        QCOMPARE(table->data(table->index(0, 0), Qt::UserRole + 4).toString(), QString("ACCEPTED"));
        state->selectChild(0, 1);
        QTRY_VERIFY(!state->busy());
        QCOMPARE(table->data(table->index(0, 5)).toString(), QString("待执行"));
        state->reload();
        QTRY_VERIFY(state->ready());
        QCOMPARE(table->data(table->index(0, 5)).toString(), QString("待执行"));
        QCOMPARE(f.scalar("SELECT count(*) FROM sequence_forwarding_attempt").toInt(), 3);
    }
    void mergedSelectionAndOffsetAreDurable()
    {
        ProjectFixture f;
        QVERIFY(configure(f, "sequence_forwarding"));
        PointTableStore points;
        points.setDatabase(f.db);
        auto rcd = points.loadRcdPointByPointNo(1, 7);
        const auto reference = rcd.reference;
        QSqlQuery query(f.db);
        QVERIFY(query.exec("UPDATE rcd_point SET reference='DST/synthetic' WHERE point_no=7"));
        const int good = points.saveRcdMergedMember(1, rcd.id, 1, reference, true, "子信号A");
        const int missing = points.saveRcdMergedMember(1, rcd.id, 2, "missing", false, "子信号B");
        QVERIFY(good > 0 && missing > 0);
        ModeTransport transport;
        ImportPageState imports(nullptr, nullptr, &transport);
        auto* state = qobject_cast<SequenceManualState*>(imports.sequenceManual());
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        QTRY_VERIFY(state->canStart());
        SequenceForwardingStore configStore;
        configStore.setDatabase(f.db);
        SequenceForwardingConfig config;
        config.sendIntervalMs = 1234;
        config.retryCount = 3;
        QVERIFY(configStore.saveConfig(1, config));
        state->reload();
        QTRY_VERIFY(state->ready());
        state->setOffset(0.25);
        QTRY_VERIFY(!state->busy());
        QCOMPARE(state->offset(), 0.25);
        QCOMPARE(configStore.loadConfig(1).sendIntervalMs, 1234);
        QCOMPARE(configStore.loadConfig(1).retryCount, 3);
        state->reload();
        QTRY_VERIFY(state->ready());
        QCOMPARE(state->offset(), 0.25);
        state->selectChild(0, 1);
        QTRY_VERIFY(!state->busy());
        QCOMPARE(points.loadRcdPointByPointNo(1, 7).selectedMergedReference, QString("missing"));
        QCOMPARE(state->table()->data(state->table()->index(0, 5)).toString(), QString("不可执行"));
        QCOMPARE(state->table()->data(state->table()->index(0, 9)).toString(), QString("未关联 SCD"));
        QVERIFY(query.exec("CREATE TRIGGER reject_child BEFORE UPDATE ON rcd_merged_member BEGIN SELECT "
                           "RAISE(ABORT,'injected');END"));
        state->selectChild(0, 0);
        QTRY_VERIFY(!state->busy());
        QCOMPARE(points.loadRcdPointByPointNo(1, 7).selectedMergedReference, QString("missing"));
        QVERIFY(query.exec("DROP TRIGGER reject_child"));
        state->selectChild(0, 0);
        QTRY_VERIFY(!state->busy());
        QCOMPARE(points.loadRcdPointByPointNo(1, 7).selectedMergedReference, reference);
        QCOMPARE(state->table()->data(state->table()->index(0, 9)).toString(), QString("合成信号 → 子信号"));
        state->start();
        QTRY_VERIFY(state->active());
        QTRY_VERIFY(!state->sending());
        state->selectChild(0, 1);
        QTRY_VERIFY(!state->sending());
        QCOMPARE(state->table()->data(state->table()->index(0, 9)).toString(), QString("合成信号 → 子信号"));
        QCOMPARE(points.loadRcdPointByPointNo(1, 7).selectedMergedReference, reference);
        QCOMPARE(transport.writes, 0);
        state->send(0, 1);
        QTRY_COMPARE(transport.writes, 1);
        QTRY_VERIFY(!state->sending());
        QCOMPARE(state->table()->data(state->table()->index(0, 9)).toString(), QString("合成信号 → 子信号"));
        QCOMPARE(
            f.scalar("SELECT scd_reference FROM sequence_forwarding_result WHERE queue_index=1").toString(),
            reference);
        state->stopServices();
        QTRY_VERIFY(!state->busy());
        QVERIFY(!state->table()->data(state->table()->index(0, 6)).toString().isEmpty());
        QVERIFY(!state->table()->data(state->table()->index(0, 12)).toString().isEmpty());
        state->selectChild(0, 1);
        QTRY_VERIFY(!state->busy());
        QCOMPARE(state->table()->data(state->table()->index(0, 5)).toString(), QString("不可执行"));
        const QString unavailableReason = state->table()->data(state->table()->index(0, 10)).toString();
        QVERIFY(!unavailableReason.isEmpty());
        QCOMPARE(state->table()->data(state->table()->index(0, 6)).toString(), QString());
        QCOMPARE(state->table()->data(state->table()->index(0, 12)).toString(), QString());
        state->clearDisplay();
        QCOMPARE(state->table()->data(state->table()->index(0, 5)).toString(), QString("不可执行"));
        QCOMPARE(state->table()->data(state->table()->index(0, 10)).toString(), unavailableReason);
        QCOMPARE(state->table()->data(state->table()->index(0, 6)).toString(), QString());
        QCOMPARE(state->table()->data(state->table()->index(0, 12)).toString(), QString());
        QCOMPARE(f.scalar("SELECT count(*) FROM sequence_forwarding_attempt").toInt(), 1);
    }
    void failedAuditKeepsUnknownAndReadIsNonMutating()
    {
        ProjectFixture f;
        QVERIFY(configure(f, "sequence_forwarding"));
        ModeTransport transport;
        ImportPageState imports(nullptr, nullptr, &transport);
        auto* state = qobject_cast<SequenceManualState*>(imports.sequenceManual());
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        QTRY_VERIFY(state->canStart());
        state->start();
        QTRY_VERIFY(state->active());
        QTRY_VERIFY(!state->sending());
        QSqlQuery query(f.db);
        QVERIFY(query.exec("CREATE TRIGGER reject_attempt BEFORE INSERT ON sequence_forwarding_attempt BEGIN "
                           "SELECT RAISE(ABORT,'injected');END"));
        state->send(0, 1);
        QTRY_VERIFY(!state->busy());
        QCOMPARE(transport.writes, 1);
        QCOMPARE(f.scalar("SELECT status FROM sequence_forwarding_result WHERE queue_index=1").toString(),
            QString("UNKNOWN"));
        QCOMPARE(f.scalar("SELECT count(*) FROM sequence_forwarding_attempt").toInt(), 0);
        QVERIFY(!state->table()->data(state->table()->index(0, 10)).toString().contains("已验收"));
        QCOMPARE(state->table()->data(state->table()->index(0, 9)).toString(), QString("RCD → SCD 已关联"));
        QCOMPARE(state->succeededCount(), 0);
        QCOMPARE(state->failedCount(), 0); // A missing durable receipt is explicitly unknown.
        QVERIFY(query.exec("DROP TRIGGER reject_attempt"));
        QVERIFY(query.exec("UPDATE sequence_forwarding_run SET state='RUNNING',finished_at=NULL"));
        state->reload();
        QTRY_VERIFY(state->ready());
        QCOMPARE(f.scalar("SELECT state FROM sequence_forwarding_run").toString(), QString("RUNNING"));
        state->start();
        QTRY_VERIFY(state->active());
        QTRY_VERIFY(!state->sending());
        QCOMPARE(f.scalar("SELECT state FROM sequence_forwarding_run WHERE id=1").toString(),
            QString("INTERRUPTED"));
        state->stopServices();
        QTRY_VERIFY(!state->busy());
        QVERIFY(query.exec("DROP TABLE master_point"));
        state->reload();
        QTRY_VERIFY(!state->busy());
        QVERIFY(!state->ready());
        QVERIFY(!state->message().isEmpty());
    }
    void duplicateAddressesAndLargeFilteredModel()
    {
        ProjectFixture f;
        QVERIFY(configure(f, "master_station_point_match"));
        PointTableStore points;
        points.setDatabase(f.db);
        MappingStore maps;
        maps.setDatabase(f.db);
        auto original = maps.loadPointMappings(1).last();
        const int duplicate
            = points.saveRcdPoint(1, 2, 0x4008, 2, "重复遥测", "", "", original.scdReference, 0, true, "");
        QVERIFY(duplicate > 0);
        QVERIFY(maps.savePointMapping(1, original.scdPointId, duplicate, original.masterPointId, 0, 1, "UNMAPPED")
            > 0);
        ModeTransport transport;
        ImportPageState imports(nullptr, &transport);
        auto* state = qobject_cast<MasterStationPointMatchState*>(imports.masterPointMatch());
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        QTRY_VERIFY(state->canStart());
        QCOMPARE(state->table()->rowCount(), 2);
        QCOMPARE(state->table()->data(state->table()->index(1, 11)).toString(),
                 QStringLiteral("同一主站点存在多个映射"));
        state->start();
        QTRY_VERIFY(state->running());
        emit transport.ycReceived(0x4000 + 501, 10, 0, { });
        QCOMPARE(transport.writes, 0);
        state->filter(2, "", false);
        QCOMPARE(state->table()->rowCount(), 1);
        for (int row = 0; row < 1; ++row)
            QTRY_COMPARE(state->table()->data(state->table()->index(row, 10)).toString(), QString("不可执行"));
        emit transport.ycReceived(99, 1, 0, { });
        emit transport.ycReceived(99, 2, 0, { });
        QCOMPARE(state->table()->rowCount(), 1);
        state->stop();
        QTRY_VERIFY(!state->busy());
        QCOMPARE(f.scalar("SELECT count(*) FROM master_station_point_match_result WHERE ioa=99").toInt(), 0);
        PointMatchTableModel model;
        PointMatchTableFilter proxy;
        proxy.setSourceModel(&model);
        QAbstractItemModelTester tester(&model, QAbstractItemModelTester::FailureReportingMode::QtTest);
        QVector<PointMatchTableRow> rows;
        for (int i = 0; i < 10000; ++i)
        {
            PointMatchTableRow row;
            row.key = QString::number(i);
            row.type = i % 2 + 1;
            row.status = "PENDING";
            row.cells = { "point" + row.key };
            rows.append(row);
        }
        model.load({ "点名" }, rows);
        QCOMPARE(proxy.rowCount(), 10000);
        auto failed = rows[5001];
        failed.status = "FAILED";
        failed.cells = { "failed target" };
        model.apply(failed);
        proxy.filter(2, "target", true);
        QCOMPARE(proxy.rowCount(), 1);
        QCOMPARE(proxy.keyAt(0), QString("5001"));
        QVERIFY(proxy.keyAt(-1).isEmpty());
        model.load({ "点名" }, { });
        QCOMPARE(proxy.rowCount(), 0);
    }
    void modeColumnVisibility_data()
    {
        QTest::addColumn<QString>("mode");
        QTest::newRow("master-point-match") << QString("master_station_point_match");
        QTest::newRow("sequence-forwarding") << QString("sequence_forwarding");
    }
    void exceptionCountersFilterDisplayOnly_data()
    {
        QTest::addColumn<QString>("mode");
        QTest::newRow("master-point-match") << QString("master_station_point_match");
        QTest::newRow("sequence-forwarding") << QString("sequence_forwarding");
    }
    void exceptionCountersFilterDisplayOnly()
    {
        QFETCH(QString, mode);
        const bool sequenceMode = mode == "sequence_forwarding";
        ProjectFixture f;
        QVERIFY(configure(f, mode));
        QSqlQuery query(f.db);
        QVERIFY(query.exec("UPDATE master_point SET master_point_no=987654 WHERE point_type=1"));
        QVERIFY(query.exec("UPDATE rcd_point SET point_no=987653 WHERE point_type=1"));
        ModeTransport transport;
        ImportPageState imports(nullptr, &transport, &transport);
        WorkflowState workflow;
        auto* master = qobject_cast<MasterStationPointMatchState*>(imports.masterPointMatch());
        auto* sequence = qobject_cast<SequenceManualState*>(imports.sequenceManual());
        auto* report = qobject_cast<ReportPageState*>(imports.report());
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        QTRY_VERIFY(sequenceMode ? sequence->canStart() : master->canStart());
        QQmlApplicationEngine engine;
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.setInitialProperties({{"imports", QVariant::fromValue(&imports)},
            {"workflow", QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        window->resize(1920, 1100);
        workflow.setCurrentPage(3);
        const QString prefix = sequenceMode ? "sequence" : "master_station";
        QTRY_VERIFY(findVisualItem(window->contentItem(), "btn_" + prefix + "_filter"));
        QTest::qWait(100);
        auto* counter = findVisualItem(window->contentItem(), "btn_" + prefix + "_filter");
        auto* search = findVisualItem(window->contentItem(), "le_" + prefix + "_search");
        auto* model = sequenceMode ? sequence->table() : master->table();
        const auto exceptionCount = [&] { return sequenceMode ? sequence->exceptionCount() : master->exceptionCount(); };
        const auto failuresOnly = [&] { return sequenceMode ? sequence->failuresOnly() : master->failuresOnly(); };
        const auto setSearch = [&](const QString& text) {
            return search->setProperty("text", text) && QMetaObject::invokeMethod(search, "textEdited");
        };
        QVERIFY(counter && search);
        const QString actionName = "act_" + prefix + "_filter_exceptions";
        auto* menu = window->findChild<QObject*>(counter->objectName() + "_menu");
        QVERIFY(menu);
        auto* category = qobject_cast<QQuickItem*>(menu->findChild<QObject*>(actionName));
        QVERIFY(category);
        QVERIFY(!hasText(window->contentItem(), "仅看异常"));
        QCOMPARE(exceptionCount(), 0);
        QVERIFY(counter->isEnabled());
        QVERIFY(toggleExceptionFilter(window, counter, actionName));
        QVERIFY(failuresOnly());
        QCOMPARE(model->rowCount(), 0);
        QVERIFY(toggleExceptionFilter(window, counter, actionName));
        QVERIFY(!failuresOnly());
        QCOMPARE(model->rowCount(), 1);
        QCOMPARE(model->data(model->index(0, 0)).toString(), QString("987654"));
        QCOMPARE(model->data(model->index(0, 2)).toString(), QString("987653"));
        for (const QString& number : {QString("987654"), QString("987653")}) {
            QVERIFY(setSearch(number));
            QCOMPARE(model->rowCount(), 0);
        }
        for (const QString& name : {QString("主站1"), QString("RCD1")}) {
            QVERIFY(setSearch(name));
            QCOMPARE(model->rowCount(), 1);
        }
        QVERIFY(setSearch("no matching point"));
        QCOMPARE(model->rowCount(), 0);
        auto* start = findVisualItem(window->contentItem(), sequenceMode
            ? "btn_sequence_manual_start" : "btn_master_station_start");
        QVERIFY(start);
        QSignalSpy started(start, SIGNAL(clicked()));
        QVERIFY(clickButton(window, start));
        QTRY_COMPARE(started.size(), 1);
        QTRY_VERIFY2(sequenceMode ? sequence->active() : master->running(),
            qPrintable(sequenceMode ? sequence->message() : master->message()));
        QCOMPARE(model->rowCount(), 0);
        if (sequenceMode)
            QCOMPARE(f.scalar("SELECT count(*) FROM sequence_forwarding_result").toInt(), 2);
        QVERIFY(setSearch(""));
        QVERIFY(clickButton(window, findVisualItem(window->contentItem(), "tab_" + prefix + "_type_1")));
        transport.accept = false;
        if (sequenceMode)
            sequence->send(0, 1);
        else
            emit transport.ycReceived(0x4000 + 501, 2.1f, 0, {});
        QTRY_COMPARE(transport.writes, 1);
        QTRY_VERIFY(!sequenceMode || !sequence->sending());
        QTRY_COMPARE(exceptionCount(), 1);
        QVERIFY(counter->isEnabled());
        QVERIFY(toggleExceptionFilter(window, counter, actionName));
        QTRY_VERIFY(failuresOnly());
        QVERIFY(category->property("checked").toBool());
        QVERIFY(counter->hasActiveFocus());
        QCOMPARE(model->rowCount(), 1);
        QVERIFY(clickButton(window, findVisualItem(window->contentItem(), "tab_" + prefix + "_type_0")));
        QTRY_VERIFY(!failuresOnly());
        QCOMPARE(exceptionCount(), 0);
        QVERIFY(counter->isEnabled());
        QCOMPARE(model->rowCount(), 1);
        QVERIFY(clickButton(window, findVisualItem(window->contentItem(), "tab_" + prefix + "_type_1")));
        QCOMPARE(exceptionCount(), 1);
        QVERIFY(toggleExceptionFilter(window, counter, actionName));
        QVERIFY(failuresOnly());
        QVERIFY(setSearch("no matching point"));
        QCOMPARE(model->rowCount(), 0);
        QCOMPARE(exceptionCount(), 1);
        QVERIFY(counter->isEnabled());
        QVERIFY(setSearch(""));
        QCOMPARE(model->rowCount(), 1);
        counter->forceActiveFocus();
        transport.accept = true;
        if (sequenceMode)
            sequence->send(0, 1);
        else
            emit transport.ycReceived(0x4000 + 501, 2.2f, 0, {});
        QTRY_COMPARE(transport.writes, 2);
        QTRY_VERIFY(!sequenceMode || !sequence->sending());
        QTRY_COMPARE(exceptionCount(), 0);
        QCOMPARE(model->rowCount(), 0);
        QVERIFY(failuresOnly());
        QVERIFY(counter->isEnabled());
        QVERIFY(counter->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_Space);
        QTRY_VERIFY(menu->property("opened").toBool());
        category->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_Space);
        QTRY_VERIFY(!failuresOnly());
        QTRY_VERIFY(!menu->property("visible").toBool());
        QVERIFY(counter->isEnabled());
        QTRY_VERIFY(counter->hasActiveFocus());
        QCOMPARE(model->rowCount(), 1);
        if (sequenceMode) {
            sequence->finish();
            QTRY_VERIFY(!sequence->confirmation().isEmpty());
            sequence->finish(true);
        } else {
            master->stop();
        }
        QTRY_VERIFY(sequenceMode ? !sequence->busy() : !master->busy());
        QCOMPARE(f.scalar(sequenceMode ? "SELECT count(*) FROM sequence_forwarding_attempt"
            : "SELECT count(*) FROM master_station_point_match_result").toInt(), 2);
        QVERIFY(setSearch("no matching point"));
        QCOMPARE(model->rowCount(), 0);
        report->setActive(true);
        QTRY_VERIFY(!report->busy());
        QCOMPARE(report->summary().value("total").toInt(), 2);
        if (!sequenceMode) {
            auto* clear = findVisualItem(window->contentItem(), "btn_master_station_clear");
            QVERIFY(clear && clear->isEnabled());
            QCOMPARE(clear->property("text").toString(), QString("清空显示"));
            QVERIFY(clickButton(window, clear));
            QCOMPARE(master->counts(), QString("已收到点数 0/2 · 点值接收 0 次"));
            QCOMPARE(f.scalar("SELECT count(*) FROM master_station_point_match_result").toInt(), 2);
        }
        QCOMPARE(warnings.size(), 0);
    }
    void masterExceptionCountsExcludePausedSamples()
    {
        ProjectFixture f;
        QVERIFY(configure(f, "master_station_point_match"));
        PointTableStore points;
        points.setDatabase(f.db);
        QVERIFY(points.saveMasterPoint(1, 103, "未关联遥信", "", PointType::YX, 502, 1) > 0);
        QVERIFY(points.saveMasterPoint(1, 104, "未关联遥测", "", PointType::YC, 503, 1) > 0);
        ModeTransport transport;
        ImportPageState imports(nullptr, &transport);
        auto* state = qobject_cast<MasterStationPointMatchState*>(imports.masterPointMatch());
        auto* report = qobject_cast<ReportPageState*>(imports.report());
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        QTRY_VERIFY(state->canStart());
        state->filter(PointType::YX, "no matching point", true);
        QCOMPARE(state->exceptionCount(), 1);
        QCOMPARE(state->table()->rowCount(), 0);
        state->start();
        QTRY_VERIFY(state->running());
        emit transport.yxReceived(500, true, 0, {});
        QTRY_COMPARE(transport.writes, 1);
        QTRY_COMPARE(state->counts(), QString("已收到点数 1/4 · 点值接收 1 次"));
        transport.accept = false;
        emit transport.yxReceived(500, false, 0, {});
        QTRY_COMPARE(transport.writes, 2);
        QTRY_COMPARE(state->exceptionCount(), 2);
        state->filter(PointType::YX, "", true);
        QCOMPARE(state->table()->rowCount(), 2);
        state->pause();
        QVERIFY(state->paused());
        emit transport.yxReceived(500, true, 0, {});
        QTRY_COMPARE(state->exceptionCount(), 1);
        QCOMPARE(state->table()->rowCount(), 1);
        QCOMPARE(transport.writes, 2);
        state->pause();
        state->filter(PointType::YC, "no matching point", true);
        QCOMPARE(state->exceptionCount(), 1);
        emit transport.ycReceived(0x4000 + 501, 2.1f, 0, {});
        QTRY_COMPARE(transport.writes, 3);
        QTRY_COMPARE(state->exceptionCount(), 2);
        QCOMPARE(state->table()->rowCount(), 0);
        state->stop();
        QTRY_VERIFY(!state->busy());
        QCOMPARE(f.scalar("SELECT count(*) FROM master_station_point_match_result").toInt(), 4);
        report->setActive(true);
        QTRY_VERIFY(!report->busy());
        QCOMPARE(report->summary().value("total").toInt(), 4);
        QCOMPARE(report->summary().value("pass").toInt(), 0);
        QCOMPARE(report->summary().value("fail").toInt(), 1);
        QCOMPARE(report->summary().value("unexecuted").toInt(), 3);
        QCOMPARE(PointMatchReportReader::read(f.directory.path()).data.auditRows.size(), 4);
    }
    void preAcceptanceExceptionsFilterDisplayOnly()
    {
        ProjectFixture f;
        QVERIFY(configure(f, "master_station_simulation"));
        ModeTransport transport;
        ImportPageState imports(nullptr, &transport, &transport, &transport);
        WorkflowState workflow;
        auto* state = qobject_cast<PreAcceptanceState*>(imports.preAcceptance());
        auto* report = qobject_cast<ReportPageState*>(imports.report());
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        QTRY_VERIFY(state->canStart());
        QQmlApplicationEngine engine;
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.setInitialProperties({{"imports", QVariant::fromValue(&imports)},
            {"workflow", QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        window->resize(1920, 1400);
        workflow.setCurrentPage(3);
        QTRY_VERIFY(findVisualItem(window->contentItem(), "btn_preacceptance_filter"));
        QTest::qWait(100);
        auto* counter = findVisualItem(window->contentItem(), "btn_preacceptance_filter");
        auto* search = findVisualItem(window->contentItem(), "le_preacceptance_search");
        auto* start = findVisualItem(window->contentItem(), "btn_preacceptance_start");
        auto* clear = findVisualItem(window->contentItem(), "btn_preacceptance_clear");
        auto* model = state->table();
        QVERIFY(counter && search && start && clear);
        auto* pointTable = findVisualItem(window->contentItem(), "tbv_preacceptance_points");
        QVERIFY(pointTable);
        QCOMPARE(pointTable->property("statusColumn").toInt(), 11);
        QVERIFY(pointTable->property("statusIcons").toBool());
        QVERIFY(!pointTable->property("availabilityIndicators").toBool());
        QCOMPARE(model->headerData(7, Qt::Horizontal).toString(), QString("人工结论"));
        QCOMPARE(model->headerData(11, Qt::Horizontal).toString(), QString("校核状态"));
        QCOMPARE(model->data(model->index(0, 11)).toString(), QString("待接收"));
        const QString actionName = "act_preacceptance_filter_exceptions";
        auto* menu = window->findChild<QObject*>(counter->objectName() + "_menu");
        QVERIFY(menu);
        auto* category = qobject_cast<QQuickItem*>(menu->findChild<QObject*>(actionName));
        QVERIFY(category);
        auto* statusBar = findVisualItem(window->contentItem(), "bar_workflow_status");
        QVERIFY(isInside(findVisualItem(window->contentItem(), "lbl_preacceptance_counts"), statusBar));
        QVERIFY(isInside(findVisualItem(window->contentItem(), "grp_preacceptance_connection_104"), statusBar));
        QVERIFY(!findVisualItem(window->contentItem(), "btn_preacceptance_pause"));
        QCOMPARE(clear->property("text").toString(), QString("清空显示"));
        QVERIFY(clear->isEnabled());
        const auto setSearch = [&](const QString& text) {
            return search->setProperty("text", text) && QMetaObject::invokeMethod(search, "textEdited");
        };
        QVERIFY(!hasText(window->contentItem(), "仅看异常"));
        QCOMPARE(state->exceptionCount(), 0);
        QVERIFY(counter->isEnabled());
        QVERIFY(toggleExceptionFilter(window, counter, actionName));
        QVERIFY(state->failuresOnly());
        QCOMPARE(model->rowCount(), 0);
        QVERIFY(toggleExceptionFilter(window, counter, actionName));
        QVERIFY(!state->failuresOnly());
        QCOMPARE(model->rowCount(), 1);
        QCOMPARE(model->data(model->index(0, 1)).toString(), QString("500"));
        QVERIFY(setSearch("500"));
        QCOMPARE(model->rowCount(), 0);
        QVERIFY(setSearch("主站1"));
        QCOMPARE(model->rowCount(), 1);
        QVERIFY(setSearch("no matching point"));
        QCOMPARE(model->rowCount(), 0);
        QSignalSpy started(start, SIGNAL(clicked()));
        QVERIFY(clickButton(window, start));
        QTRY_COMPARE(started.size(), 1);
        QTRY_VERIFY2(state->active(), qPrintable(state->message()));
        QVERIFY(!state->canClearDisplay());
        QVERIFY(!clear->isEnabled());
        QCOMPARE(model->rowCount(), 0);
        PreAcceptanceStore store;
        store.setDatabase(f.db);
        QString error;
        const auto run = store.run(1, &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(run.points.size(), 2);
        QVERIFY(setSearch(""));
        emit transport.yxReceived(500, true, 0x80, {});
        QTRY_COMPARE(state->exceptionCount(), 1);
        const auto activeCounts = state->counts();
        const auto activeValue = model->data(model->index(0, 3)).toString();
        state->clearDisplay();
        QCOMPARE(state->counts(), activeCounts);
        QCOMPARE(model->data(model->index(0, 3)).toString(), activeValue);
        QCOMPARE(state->exceptionCount(), 1);
        QVERIFY(counter->isEnabled());
        QVERIFY(toggleExceptionFilter(window, counter, actionName));
        QVERIFY(state->failuresOnly());
        QVERIFY(category->property("checked").toBool());
        QCOMPARE(model->rowCount(), 1);
        QVERIFY(clickButton(window, findVisualItem(window->contentItem(), "tab_preacceptance_type_1")));
        QVERIFY(!state->failuresOnly());
        QCOMPARE(state->exceptionCount(), 0);
        QVERIFY(counter->isEnabled());
        QVERIFY(clickButton(window, findVisualItem(window->contentItem(), "tab_preacceptance_type_0")));
        QCOMPARE(state->exceptionCount(), 1);
        QVERIFY(toggleExceptionFilter(window, counter, actionName));
        QVERIFY(state->failuresOnly());
        QVERIFY(setSearch("no matching point"));
        QCOMPARE(model->rowCount(), 0);
        QCOMPARE(state->exceptionCount(), 1);
        counter->forceActiveFocus();
        emit transport.yxReceived(500, false, 0, {});
        QTRY_COMPARE(state->exceptionCount(), 0);
        QCOMPARE(model->rowCount(), 0);
        QVERIFY(state->failuresOnly());
        QVERIFY(counter->isEnabled());
        QVERIFY(counter->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_Space);
        QTRY_VERIFY(menu->property("opened").toBool());
        category->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_Space);
        QTRY_VERIFY(!state->failuresOnly());
        QTRY_VERIFY(!menu->property("visible").toBool());
        QVERIFY(counter->isEnabled());
        QTRY_VERIFY(counter->hasActiveFocus());
        QVERIFY(setSearch("主站1"));
        QCOMPARE(model->rowCount(), 1);
        state->select(0);
        QTRY_VERIFY(state->canConfirm());
        state->confirm("FAIL", "现场核对异常");
        QTRY_COMPARE(f.scalar("SELECT count(*) FROM master_simulation_confirmation").toInt(), 1);
        QTRY_COMPARE(state->exceptionCount(), 1);
        const auto capture = qEnvironmentVariable("PMG_QML_MODES_CAPTURE_DIR");
        if (!capture.isEmpty()) {
            workflow.setTheme(1);
            window->resize(1440, 900);
            QTest::qWait(100);
            QVERIFY(window->grabWindow().save(QDir(capture).filePath("preacceptance.clear-display.png")));
        }
        for (const QString& text : {QString("现场核对异常"), QString("本地操作员")}) {
            QVERIFY(setSearch(text));
            QCOMPARE(model->rowCount(), 1);
        }
        emit transport.yxReceived(999999, true, 0, {});
        QTRY_COMPARE(state->exceptionCount(), 2);
        QVERIFY(setSearch("未知点上送"));
        QCOMPARE(model->rowCount(), 1);
        state->select(0);
        QVERIFY(!state->canConfirm());
        QVERIFY(clickButton(window, findVisualItem(window->contentItem(), "tab_preacceptance_type_1")));
        QCOMPARE(state->exceptionCount(), 0);
        QCOMPARE(model->rowCount(), 0);
        emit transport.ycReceived(0x4000 + 501, 2.1f, 0x01, {});
        QTRY_COMPARE(state->exceptionCount(), 1);
        QCOMPARE(model->rowCount(), 0);
        QVERIFY(counter->isEnabled());
        emit transport.ycReceived(0x4000 + 501, 2.2f, 0, {});
        QTRY_COMPARE(state->exceptionCount(), 0);
        QVERIFY(counter->isEnabled());
        QCOMPARE(model->rowCount(), 0);
        state->finish();
        QTRY_VERIFY(!state->executing());
        QCOMPARE(f.scalar("SELECT count(*) FROM master_simulation_event WHERE kind='RECEIVE'").toInt(), 5);
        report->setActive(true);
        QTRY_VERIFY(!report->busy());
        QCOMPARE(report->summary().value("total").toInt(), 2);
        QCOMPARE(report->summary().value("fail").toInt(), 1);
        QCOMPARE(report->summary().value("unexecuted").toInt(), 1);
        QVERIFY(clickButton(window, findVisualItem(window->contentItem(), "tab_preacceptance_type_0")));
        QVERIFY(setSearch("主站1"));
        QVERIFY(toggleExceptionFilter(window, counter, actionName));
        QVERIFY(state->failuresOnly());
        state->select(0);
        QVERIFY(state->selection().value("known").toBool());
        const auto savedEvents = f.scalar("SELECT count(*) FROM master_simulation_event").toInt();
        QVERIFY(state->canClearDisplay());
        QTRY_VERIFY(clear->isEnabled());
        QVERIFY(clickButton(window, clear));
        QVERIFY(!state->failuresOnly());
        QCOMPARE(search->property("text").toString(), QString("主站1"));
        QCOMPARE(state->exceptionCount(), 0);
        QVERIFY(!state->selection().value("known").toBool());
        QCOMPARE(model->rowCount(), 1);
        QCOMPARE(model->data(model->index(0, 3)).toString(), QString());
        QCOMPARE(model->data(model->index(0, 7)).toString(), QString("未测"));
        QCOMPARE(state->counts(), QString("主站点 2 · 人工通过 0 · 失败 0 · 未测 2 · 未知点 0 · 本轮事件 0"));
        QCOMPARE(f.scalar("SELECT count(*) FROM master_simulation_event").toInt(), savedEvents);
        QCOMPARE(f.scalar("SELECT count(*) FROM master_simulation_confirmation").toInt(), 1);
        report->setActive(false);
        report->setActive(true);
        QTRY_VERIFY(!report->busy());
        QCOMPARE(report->summary().value("fail").toInt(), 1);
        state->reload();
        QTRY_VERIFY(state->canStart());
        QVERIFY(!state->resumableRuns().isEmpty());
        QCOMPARE(model->rowCount(), 1);
        QCOMPARE(model->data(model->index(0, 2)).toString(), QString("主站1"));
        state->resume(1);
        QTRY_VERIFY(state->active());
        QCOMPARE(model->data(model->index(0, 7)).toString(), QString("人工确认失败"));
        QCOMPARE(model->data(model->index(0, 8)).toString(), QString("现场核对异常"));
        state->select(0);
        QTRY_VERIFY(state->canConfirm());
        state->confirm("PASS", "恢复后尚未重新发点");
        QCOMPARE(f.scalar("SELECT count(*) FROM master_simulation_confirmation").toInt(), 1);
        QCOMPARE(model->data(model->index(0, 7)).toString(), QString("人工确认失败"));
        state->finish();
        QTRY_VERIFY(!state->executing());
        QCOMPARE(warnings.size(), 0);
    }
    void preAcceptanceClearDisplayRejectsFailedSave()
    {
        ProjectFixture f;
        QVERIFY(configure(f, "master_station_simulation"));
        ModeTransport transport;
        ImportPageState imports(nullptr, &transport, &transport, &transport);
        auto* state = qobject_cast<PreAcceptanceState*>(imports.preAcceptance());
        state->clearDisplay();
        QVERIFY(!state->canClearDisplay());
        QCOMPARE(state->table()->rowCount(), 0);
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        QTRY_VERIFY(state->canStart());
        state->start();
        QTRY_VERIFY(state->active());
        emit transport.yxReceived(500, true, 0, {});
        QTRY_COMPARE(f.scalar("SELECT count(*) FROM master_simulation_event WHERE kind='RECEIVE'").toInt(), 1);
        state->select(0);
        QTRY_VERIFY(state->canConfirm());
        QSqlQuery query(f.db);
        QVERIFY(query.exec("CREATE TRIGGER reject_preacceptance_confirmation BEFORE INSERT ON master_simulation_confirmation BEGIN SELECT RAISE(ABORT,'test pending confirmation'); END"));
        state->confirm("FAIL", "待提交现场结论");
        QTRY_VERIFY(state->persistenceFailed());
        QVERIFY(!state->canClearDisplay());
        const auto counts = state->counts();
        const auto value = state->table()->data(state->table()->index(0, 3)).toString();
        state->clearDisplay();
        QCOMPARE(state->counts(), counts);
        QCOMPARE(state->table()->data(state->table()->index(0, 3)).toString(), value);
        QVERIFY(state->selection().value("known").toBool());
        QVERIFY(state->persistenceFailed());
        QCOMPARE(f.scalar("SELECT count(*) FROM master_simulation_confirmation").toInt(), 0);
        QVERIFY(query.exec("DROP TRIGGER reject_preacceptance_confirmation"));
        state->retrySave();
        QTRY_VERIFY(!state->executing());
        QVERIFY(!state->persistenceFailed());
        QCOMPARE(f.scalar("SELECT count(*) FROM master_simulation_confirmation").toInt(), 1);
        QCOMPARE(f.scalar("SELECT note FROM master_simulation_confirmation").toString(), QString("待提交现场结论"));
        QVERIFY(state->canClearDisplay());
        state->clearDisplay();
        QCOMPARE(state->table()->data(state->table()->index(0, 7)).toString(), QString("未测"));
        QCOMPARE(f.scalar("SELECT count(*) FROM master_simulation_confirmation").toInt(), 1);
    }
    void modeColumnVisibility()
    {
        QFETCH(QString, mode);
        ProjectFixture f;
        QVERIFY(configure(f, mode));
        if (mode == "master_station_point_match")
        {
            QSqlQuery query(f.db);
            QVERIFY(query.exec("UPDATE rcd_point SET reference='RCD.Hidden.Search' WHERE point_no=7"));
        }
        ModeTransport transport;
        ImportPageState imports(nullptr, &transport, &transport);
        WorkflowState workflow;
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        auto* master = qobject_cast<MasterStationPointMatchState*>(imports.masterPointMatch());
        auto* sequence = qobject_cast<SequenceManualState*>(imports.sequenceManual());
        QTRY_VERIFY(mode == "sequence_forwarding" ? sequence->ready() : master->ready());
        workflow.setNavigation(imports.workflowNavigation());
        QQmlApplicationEngine engine;
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.setInitialProperties({ { "imports", QVariant::fromValue(&imports) },
            { "workflow", QVariant::fromValue(&workflow) } });
        engine.load(QUrl("qrc:/qml/workflowshell.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        window->resize(1920, 1100);
        workflow.setCurrentPage(3);
        QTRY_VERIFY(findVisualItem(window->contentItem(), "header_mode_points"));
        auto* header = findVisualItem(window->contentItem(), "header_mode_points");
        auto* table = findVisualItem(window->contentItem(), "tbv_mode_points");
        QVERIFY(header && table);
        QTRY_VERIFY(window->property("workspaceReady").toBool());
        QTRY_VERIFY(header->isVisible() && table->isVisible());
        auto* panel = table->parentItem();
        while (panel && !panel->property("hiddenColumns").isValid())
            panel = panel->parentItem();
        QVERIFY(panel);
        auto* model = mode == "sequence_forwarding" ? sequence->table() : master->table();
        QVERIFY(panel->property("statusIcons").toBool());
        QVERIFY(!panel->property("availabilityIndicators").toBool());
        QCOMPARE(panel->property("availabilityMarkerColumn").toInt(), -1);
        const int pointNameColumn = mode == "sequence_forwarding" ? 3 : 1;
        const QString selectorName = mode == "sequence_forwarding"
            ? QString("tab_sequence_type") : QString("tab_master_station_type");
        auto* selector = findVisualItem(window->contentItem(), selectorName);
        QVERIFY(selector);
        QCOMPARE(selector->property("count").toInt(), 2);
        QCOMPARE(selector->property("currentIndex").toInt(), 0);
        QCOMPARE(model->rowCount(), 1);
        QCOMPARE(model->data(model->index(0, pointNameColumn)).toString(),
            mode == "sequence_forwarding" ? QString("RCD1") : QStringLiteral("主站1"));
        const auto clickType = [&](int index) {
            auto* button = findVisualItem(window->contentItem(), selectorName + "_" + QString::number(index));
            if (!button)
                return false;
            QTest::qWait(100);
            if (!QTest::qWaitFor([&] { return button->isVisible() && button->isEnabled() && button->width() > 0 && button->height() > 0; }))
                return false;
            QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                button->mapToScene(QPointF(button->width() / 2, button->height() / 2)).toPoint());
            return true;
        };
        QVERIFY(clickType(1));
        QTRY_COMPARE(selector->property("currentIndex").toInt(), 1);
        QCOMPARE(model->rowCount(), 1);
        QCOMPARE(model->data(model->index(0, pointNameColumn)).toString(),
            mode == "sequence_forwarding" ? QString("RCD2") : QStringLiteral("主站2"));
        auto* search = findVisualItem(window->contentItem(), mode == "sequence_forwarding"
            ? QString("le_sequence_search") : QString("le_master_station_search"));
        QVERIFY(search);
        QVERIFY(search->setProperty("text", QString("no matching point")));
        QVERIFY(QMetaObject::invokeMethod(search, "textEdited"));
        QCOMPARE(model->rowCount(), 0);
        QVERIFY(search->setProperty("text", QString()));
        QVERIFY(QMetaObject::invokeMethod(search, "textEdited"));
        QCOMPARE(search->property("text").toString(), QString());
        QCOMPARE(selector->property("currentIndex").toInt(), 1);
        QCOMPARE(model->rowCount(), 1);
        QCOMPARE(model->data(model->index(0, pointNameColumn)).toString(),
            mode == "sequence_forwarding" ? QString("RCD2") : QStringLiteral("主站2"));
        if (mode == "sequence_forwarding")
            sequence->reload();
        else
            master->reload();
        QTRY_VERIFY(mode == "sequence_forwarding" ? sequence->ready() : master->ready());
        QCOMPARE(selector->property("currentIndex").toInt(), 1);
        QCOMPARE(model->rowCount(), 1);
        QCOMPARE(model->data(model->index(0, pointNameColumn)).toString(),
            mode == "sequence_forwarding" ? QString("RCD2") : QStringLiteral("主站2"));
        workflow.setCurrentPage(3);
        QTRY_COMPARE(workflow.currentPage(), 3);
        QTRY_VERIFY(findVisualItem(window->contentItem(), selectorName));
        QCOMPARE(selector->property("currentIndex").toInt(), 1);
        QCOMPARE(model->data(model->index(0, pointNameColumn)).toString(),
            mode == "sequence_forwarding" ? QString("RCD2") : QStringLiteral("主站2"));
        QVERIFY(clickType(0));
        QTRY_COMPARE(selector->property("currentIndex").toInt(), 0);
        QCOMPARE(model->rowCount(), 1);
        QCOMPARE(model->data(model->index(0, pointNameColumn)).toString(),
            mode == "sequence_forwarding" ? QString("RCD1") : QStringLiteral("主站1"));
        const int rowCount = model->rowCount();
        const int columnCount = model->columnCount();
        QVERIFY(rowCount > 0 && columnCount > 3);
        const auto hidden = [&] { return panel->property("hiddenColumns").value<QJSValue>().toVariant().toMap(); };
        const auto cellAt = [&](QQuickItem* view, int column) {
            QQuickItem* cell = nullptr;
            QMetaObject::invokeMethod(view, "itemAtCell", Q_RETURN_ARG(QQuickItem*, cell), Q_ARG(QPoint, QPoint(column, 0)));
            return cell;
        };
        const QVariantMap defaults = mode == "master_station_point_match"
            ? QVariantMap{ { "7", true }, { "8", true } }
            : QVariantMap{ { "8", true }, { "11", true }, { "12", true } };
        QCOMPARE(hidden(), defaults);
        QCOMPARE(panel->property("visibleColumnCount").toInt(), columnCount - defaults.size());
        if (mode == "sequence_forwarding") {
            QCOMPARE(columnCount, 13);
            QCOMPARE(model->headerData(9, Qt::Horizontal).toString(), QString("映射状态"));
            QCOMPARE(model->headerData(10, Qt::Horizontal).toString(), QString("问题说明"));
            QTRY_VERIFY(cellAt(table, 9) && cellAt(table, 9)->isVisible());
        }
        const auto capture = [&](const QString& name) {
            const auto directory = qEnvironmentVariable("PMG_QML_MODES_CAPTURE_DIR");
            return directory.isEmpty() || window->grabWindow().save(QDir(directory).filePath(name));
        };
        if (mode == "master_station_point_match")
        {
            QCOMPARE(columnCount, 13);
            for (const int column : { 7, 8 })
                QTRY_VERIFY(!cellAt(table, column) || !cellAt(table, column)->isVisible());
            QVERIFY(search->setProperty("text", QString("RCD.Hidden.Search")));
            QVERIFY(QMetaObject::invokeMethod(search, "textEdited"));
            QCOMPARE(model->rowCount(), 1);
            const auto scdReference = model->data(model->index(0, 8)).toString();
            QVERIFY(!scdReference.isEmpty());
            QVERIFY(search->setProperty("text", scdReference));
            QVERIFY(QMetaObject::invokeMethod(search, "textEdited"));
            QCOMPARE(model->rowCount(), 1);
            QCOMPARE(hidden(), defaults);
            QVERIFY(search->setProperty("text", QString()));
            QVERIFY(QMetaObject::invokeMethod(search, "textEdited"));
            QVERIFY(capture("master_columns.default.png"));
        }
        const auto openColumnsMenu = [&] {
            QTest::mouseClick(window, Qt::RightButton, Qt::NoModifier,
                header->mapToScene(QPointF(20, header->height() / 2)).toPoint());
        };
        const auto clickMenuItem = [&](QObject* object) {
            auto* item = qobject_cast<QQuickItem*>(object);
            if (!item)
                return false;
            // Popup opening precedes delegate polish and reparenting into the menu view.
            QTest::qWait(100);
            if (!QTest::qWaitFor([&] {
                return item->isVisible() && item->isEnabled() && item->width() > 0 && item->height() > 0
                    && QRectF(QPointF(), QSizeF(window->size())).contains(
                        QRectF(item->mapToScene(QPointF()), QSizeF(item->width(), item->height())));
            }))
                return false;
            QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint());
            return true;
        };
        QTRY_VERIFY(cellAt(table, 3) && cellAt(header, 3));
        QTRY_VERIFY(cellAt(header, 3)->mapToItem(header,
            QPointF(cellAt(header, 3)->width(), 0)).x() < header->width());
        const qreal originalWidth = cellAt(table, 3)->width();
        auto* nameHeader = cellAt(header, 3);
        const QPoint resizeStart = nameHeader->mapToScene(QPointF(nameHeader->width() - 2, nameHeader->height() / 2)).toPoint();
        const QPoint dragThreshold(qApp->styleHints()->startDragDistance() + 1, 0);
        const QPoint resizeEnd = resizeStart + dragThreshold + QPoint(60, 0);
        QTest::mouseMove(window, resizeStart, 30);
        QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, resizeStart);
        // Qt starts measuring resize displacement after the drag threshold is crossed.
        QTest::mouseMove(window, resizeStart + dragThreshold, 30);
        QTest::mouseMove(window, resizeEnd, 30);
        QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, resizeEnd);
        QTRY_VERIFY(cellAt(table, 3) && cellAt(table, 3)->width() > originalWidth + 40);
        const qreal resizedWidth = cellAt(table, 3)->width();

        openColumnsMenu();
        auto* menu = panel->findChild<QObject*>("menu_mode_columns");
        QVERIFY(menu);
        QTRY_VERIFY(menu->property("opened").toBool());
        if (mode == "master_station_point_match")
        {
            for (const int column : { 7, 8 })
            {
                auto* referenceColumn = panel->findChild<QObject*>("menu_mode_column_" + QString::number(column));
                QVERIFY(referenceColumn);
                QCOMPARE(referenceColumn->property("text").toString(),
                    column == 7 ? QString("RCD Reference") : QString("SCD 61850 Reference"));
                QVERIFY(!referenceColumn->property("checked").toBool());
                QVERIFY(clickMenuItem(referenceColumn));
                QTRY_VERIFY(!menu->property("visible").toBool());
                QTRY_VERIFY(!hidden().value(QString::number(column)).toBool());
                QTRY_VERIFY(cellAt(table, column) && cellAt(table, column)->isVisible());
                openColumnsMenu();
                QTRY_VERIFY(menu->property("opened").toBool());
                QVERIFY(referenceColumn->property("checked").toBool());
            }
            QCOMPARE(panel->property("defaultHiddenColumns").value<QJSValue>().toVariant().toMap(), defaults);
        }
        auto* selectedColumn = panel->findChild<QObject*>("menu_mode_column_3");
        QVERIFY(selectedColumn);
        QCOMPARE(selectedColumn->property("text").toString(), model->headerData(3, Qt::Horizontal, Qt::DisplayRole).toString());
        QVERIFY(selectedColumn->property("checked").toBool());
        QVERIFY(clickMenuItem(selectedColumn));
        QTRY_VERIFY(!menu->property("visible").toBool());
        QVERIFY(hidden().value("3").toBool());
        QTRY_VERIFY(!cellAt(table, 3) || !cellAt(table, 3)->isVisible());
        QCOMPARE(model->columnCount(), columnCount);
        QCOMPARE(model->rowCount(), rowCount);

        if (mode == "sequence_forwarding")
            sequence->filter(1, "RCD1", false);
        else
            master->filter(1, "RCD1", false);
        QCOMPARE(model->rowCount(), 1);
        QVERIFY(hidden().value("3").toBool());
        const auto userVisibility = hidden();
        if (mode == "sequence_forwarding")
            sequence->reload();
        else
            master->reload();
        QTRY_VERIFY(mode == "sequence_forwarding" ? sequence->ready() : master->ready());
        QCOMPARE(hidden(), userVisibility);
        workflow.setCurrentPage(3);
        QTRY_COMPARE(workflow.currentPage(), 3);
        QTRY_VERIFY(header->isVisible() && table->isVisible());
        if (mode == "sequence_forwarding")
            sequence->filter(1, "no matching point", false);
        else
            master->filter(1, "no matching point", false);
        QCOMPARE(model->rowCount(), 0);
        openColumnsMenu();
        QTRY_VERIFY(menu->property("opened").toBool());
        QVERIFY(!selectedColumn->property("checked").toBool());
        QVERIFY(clickMenuItem(selectedColumn));
        QTRY_VERIFY(!menu->property("visible").toBool());
        QVERIFY(!hidden().value("3").toBool());
        if (mode == "sequence_forwarding")
            sequence->filter(1, "", false);
        else
            master->filter(1, "", false);
        QCOMPARE(model->rowCount(), rowCount);
        QTRY_VERIFY(cellAt(table, 3) && qAbs(cellAt(table, 3)->width() - resizedWidth) < 2);
        QTRY_VERIFY(cellAt(header, 3) && qAbs(cellAt(header, 3)->width() - resizedWidth) < 2);

        // Visibility changes presentation only; emitted columns retain model indices.
        for (const int column : { 0, 1 })
            if (!hidden().value(QString::number(column)).toBool())
                QVERIFY(QMetaObject::invokeMethod(panel, "toggleColumn", Q_ARG(QVariant, QVariant(column))));
        QTRY_VERIFY(!cellAt(table, 0) || !cellAt(table, 0)->isVisible());
        QTRY_VERIFY(!cellAt(table, 1) || !cellAt(table, 1)->isVisible());
        QTRY_VERIFY(cellAt(table, 2));
        QSignalSpy clicked(panel, SIGNAL(rowClicked(int,int)));
        QVERIFY(clicked.isValid());
        auto* pointCell = cellAt(table, 2);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
            pointCell->mapToScene(QPointF(pointCell->width() / 2, pointCell->height() / 2)).toPoint());
        QCOMPARE(clicked.size(), 1);
        QCOMPARE(clicked.first().at(0).toInt(), 0);
        QCOMPARE(clicked.first().at(1).toInt(), 2);

        openColumnsMenu();
        QTRY_VERIFY(menu->property("opened").toBool());
        auto* allColumns = panel->findChild<QObject*>("menu_mode_columns_all");
        QVERIFY(allColumns);
        QVERIFY(clickMenuItem(allColumns));
        QTRY_VERIFY(!menu->property("visible").toBool());
        QVERIFY(hidden().isEmpty());
        if (mode == "master_station_point_match")
        {
            QTRY_VERIFY(cellAt(header, 7) && cellAt(header, 8));
            QTRY_VERIFY(cellAt(header, 8)->mapToItem(header, QPointF()).x()
                > cellAt(header, 7)->mapToItem(header, QPointF()).x());
            QVERIFY(capture("master_columns.all.png"));
        }
        for (int column = 0; column < columnCount; ++column)
            if (column != 2)
                QVERIFY(QMetaObject::invokeMethod(panel, "toggleColumn", Q_ARG(QVariant, QVariant(column))));
        QTRY_COMPARE(panel->property("visibleColumnCount").toInt(), 1);
        QTRY_VERIFY(cellAt(header, 2));
        openColumnsMenu();
        QTRY_VERIFY(menu->property("opened").toBool());
        auto* remaining = panel->findChild<QObject*>("menu_mode_column_2");
        QVERIFY(remaining);
        QVERIFY(remaining->property("checked").toBool());
        QVERIFY(!remaining->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(panel, "toggleColumn", Q_ARG(QVariant, QVariant(2))));
        QVERIFY(!hidden().value("2").toBool());
        QCOMPARE(panel->property("visibleColumnCount").toInt(), 1);
        QVERIFY(clickMenuItem(allColumns));
        QTRY_VERIFY(!menu->property("visible").toBool());
        QVERIFY(hidden().isEmpty());
        QTRY_VERIFY(cellAt(table, 3) && qAbs(cellAt(table, 3)->width() - resizedWidth) < 2);
        QCOMPARE(model->columnCount(), columnCount);
        PointMatchTableModel replacement;
        QStringList replacementHeaders;
        for (int column = 0; column < columnCount; ++column)
            replacementHeaders.append(model->headerData(column, Qt::Horizontal, Qt::DisplayRole).toString());
        replacement.load(replacementHeaders, {});
        QVERIFY(panel->setProperty("tableModel", QVariant::fromValue(&replacement)));
        QTRY_COMPARE(hidden(), defaults);
        QVERIFY(QMetaObject::invokeMethod(panel, "toggleColumn", Q_ARG(QVariant, QVariant(3))));
        QVERIFY(hidden().value("3").toBool());
        QVERIFY(panel->setProperty("tableModel", QVariant::fromValue(model)));
        QTRY_COMPARE(hidden(), defaults);
        QCOMPARE(warnings.size(), 0);
    }
    void masterStatusCellFollowsForwardingResult()
    {
        ProjectFixture f;
        QVERIFY(configure(f, "master_station_point_match"));
        ModeTransport transport;
        ImportPageState imports(nullptr, &transport);
        WorkflowState workflow;
        auto* state = qobject_cast<MasterStationPointMatchState*>(imports.masterPointMatch());
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        QTRY_VERIFY(state->canStart());

        QQmlApplicationEngine engine;
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.setInitialProperties({ { "imports", QVariant::fromValue(&imports) },
            { "workflow", QVariant::fromValue(&workflow) } });
        engine.load(QUrl("qrc:/qml/workflowshell.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        window->resize(1920, 1100);
        workflow.setCurrentPage(3);
        QTRY_VERIFY(findVisualItem(window->contentItem(), "tbv_master_station_points"));
        auto* table = findVisualItem(window->contentItem(), "tbv_mode_points");
        QVERIFY(table);
        const auto statusCell = [&] { return findVisualItem(table, "cell_mode_status_0"); };
        QTRY_VERIFY(statusCell());
        QCOMPARE(statusCell()->property("pointStatus").toString(), QStringLiteral("UNTESTED"));
        QCOMPARE(statusCell()->property("color").value<QColor>(), QColor("#ffffff"));

        state->start();
        QTRY_VERIFY(state->running());
        emit transport.yxReceived(500, true, 0, { });
        QTRY_COMPARE(state->table()->data(state->table()->index(0, 10)).toString(),
            QStringLiteral("模型已更新"));
        QTRY_VERIFY(statusCell());
        QTRY_COMPARE(statusCell()->property("color").value<QColor>(), QColor("#e9f7ef"));

        transport.accept = false;
        emit transport.yxReceived(500, false, 0, { });
        QTRY_COMPARE(state->table()->data(state->table()->index(0, 10)).toString(),
            QStringLiteral("异常"));
        QTRY_COMPARE(statusCell()->property("color").value<QColor>(), QColor("#fdebec"));

        state->pause();
        emit transport.yxReceived(500, true, 0, { });
        QTRY_COMPARE(state->table()->data(state->table()->index(0, 10)).toString(),
            QStringLiteral("待执行"));
        QVERIFY(state->table()->data(state->table()->index(0, 11)).toString().contains("暂停未转发"));
        QTRY_COMPARE(statusCell()->property("tone").toString(), QString());
        state->stop();
        QTRY_VERIFY(!state->busy());
        QCOMPARE(warnings.size(), 0);
    }
    void masterFollowReceivedPoint()
    {
        ProjectFixture f;
        QVERIFY(configure(f, "master_station_point_match"));
        PointTableStore points;
        points.setDatabase(f.db);
        int lastPointId = 0;
        for (int index = 1; index <= 30; ++index)
        {
            lastPointId = points.saveMasterPoint(1, 200 + index,
                QStringLiteral("接收点 %1").arg(index), "", 1, 600 + index, 1);
            QVERIFY(lastPointId > 0);
        }
        ModeTransport transport;
        ImportPageState imports(nullptr, &transport);
        WorkflowState workflow;
        auto* state = qobject_cast<MasterStationPointMatchState*>(imports.masterPointMatch());
        QSignalSpy received(state, &MasterStationPointMatchState::pointReceived);
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        QTRY_VERIFY(state->canStart());

        QQmlApplicationEngine engine;
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.setInitialProperties({ { "imports", QVariant::fromValue(&imports) },
            { "workflow", QVariant::fromValue(&workflow) } });
        engine.load(QUrl("qrc:/qml/workflowshell.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        workflow.setCurrentPage(3);
        QTRY_VERIFY(findVisualItem(window->contentItem(), "chk_master_station_follow"));
        window->resize(1920, 1100);
        QTest::qWait(100);
        auto* follow = findVisualItem(window->contentItem(), "chk_master_station_follow");
        auto* panel = findVisualItem(window->contentItem(), "tbv_master_station_points");
        auto* table = findVisualItem(window->contentItem(), "tbv_mode_points");
        auto* search = findVisualItem(window->contentItem(), "le_master_station_search");
        QVERIFY(follow && panel && table && search);
        QTRY_COMPARE(state->visibleRowForPoint(lastPointId), 30);
        QVERIFY(follow->property("checked").toBool());
        auto* startButton = findVisualItem(window->contentItem(), "btn_master_station_start");
        QVERIFY(startButton);
        QSignalSpy clicked(startButton, SIGNAL(clicked()));
        QVERIFY(clickButton(window, startButton));
        QTRY_COMPARE(clicked.size(), 1);
        QTRY_VERIFY2(state->running(), qPrintable(state->message()));

        for (int index = 1; index <= 25; ++index)
        {
            emit transport.yxReceived(600 + index, true, 0, { });
            QTest::qWait(35);
        }
        QCOMPARE(received.size(), 25);
        QCOMPARE(panel->property("selectedRow").toInt(), 25);
        QVERIFY2(table->property("topRow").toInt() > 0,
            "连续收点期间应持续定位，而不是等待收点停止");

        emit transport.yxReceived(630, true, 0, { });
        QTRY_COMPARE(received.size(), 26);
        QTRY_COMPARE(panel->property("highlightedKey").toString(), QString::number(lastPointId));
        QTRY_COMPARE(panel->property("selectedRow").toInt(), 30);
        QTRY_VERIFY(table->property("bottomRow").toInt() >= 30);
        QQuickItem* cell = nullptr;
        QTRY_VERIFY(QMetaObject::invokeMethod(table, "itemAtCell", Q_RETURN_ARG(QQuickItem*, cell),
            Q_ARG(QPoint, QPoint(0, 30))) && cell);
        QVERIFY(cell->property("highlighted").toBool());
        QVERIFY(cell->property("selected").toBool());
        QCOMPARE(cell->property("color").value<QColor>(), QColor("#c8e0ff"));
        QTRY_VERIFY(findVisualItem(table, "cell_mode_status_30"));
        auto *unmappedStatus = findVisualItem(table, "cell_mode_status_30");
        QCOMPARE(unmappedStatus->property("pointStatus").toString(), QString("BLOCKED"));
        QCOMPARE(unmappedStatus->property("pointAvailability").toString(), QString("BLOCKED"));
        QCOMPARE(unmappedStatus->property("tone").toString(), QString("disabled"));
        QCOMPARE(unmappedStatus->property("color").value<QColor>(), QColor("#eef1f5"));

        QVERIFY(clickButton(window, follow));
        QTRY_VERIFY(!follow->property("checked").toBool());
        QTRY_VERIFY(panel->property("highlightedKey").toString().isEmpty());
        QCOMPARE(panel->property("selectedRow").toInt(), -1);
        emit transport.yxReceived(500, false, 0, { });
        QTRY_COMPARE(received.size(), 27);
        QTest::qWait(350);
        QVERIFY(table->property("topRow").toInt() > 0);

        QVERIFY(clickButton(window, follow));
        QTRY_VERIFY(follow->property("checked").toBool());
        QVERIFY(search->setProperty("text", QStringLiteral("no matching point")));
        QVERIFY(QMetaObject::invokeMethod(search, "textEdited"));
        QTRY_COMPARE(state->table()->rowCount(), 0);
        QCOMPARE(state->visibleRowForPoint(lastPointId), -1);
        emit transport.yxReceived(630, false, 0, { });
        QTRY_COMPARE(received.size(), 28);
        QTRY_COMPARE(table->property("rows").toInt(), 0);
        QCOMPARE(search->property("text").toString(), QStringLiteral("no matching point"));

        state->stop();
        QTRY_VERIFY(!state->busy());
        QCOMPARE(warnings.size(), 0);
    }
    void masterTableFollowsRowsWithinViewport()
    {
        ProjectFixture f;
        QVERIFY(configure(f, "master_station_point_match"));
        ModeTransport transport;
        ImportPageState imports(nullptr, &transport);
        WorkflowState workflow;
        auto* state = qobject_cast<MasterStationPointMatchState*>(imports.masterPointMatch());
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        QTRY_VERIFY(state->canStart());
        QQmlApplicationEngine engine;
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.setInitialProperties({ { "imports", QVariant::fromValue(&imports) },
            { "workflow", QVariant::fromValue(&workflow) } });
        engine.load(QUrl("qrc:/qml/workflowshell.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        workflow.setCurrentPage(3);
        QTRY_VERIFY(findVisualItem(window->contentItem(), "tbv_master_station_points"));
        auto* viewport = findVisualItem(window->contentItem(), "page_master_station_point_match");
        auto* panel = findVisualItem(window->contentItem(), "tbv_master_station_points");
        auto* table = findVisualItem(window->contentItem(), "tbv_mode_points");
        auto* header = findVisualItem(window->contentItem(), "header_mode_points");
        auto* taskStatus = window->findChild<QQuickItem*>("lbl_master_station_task_status");
        auto* search = findVisualItem(window->contentItem(), "le_master_station_search");
        QVERIFY(viewport && panel && table && header && taskStatus && search);
        QVERIFY(!window->findChild<QQuickItem*>("lbl_master_station_message"));
        QVERIFY(!window->findChild<QQuickItem*>("lbl_master_station_result_note"));
        auto* page = panel->parentItem();
        QVERIFY(page);
        const auto capture = [&](const QString& name) {
            const auto directory = qEnvironmentVariable("PMG_QML_MODES_CAPTURE_DIR");
            return directory.isEmpty() || window->grabWindow().save(QDir(directory).filePath(name));
        };
        const auto positionCell = [&](const QPoint& cell, Qt::Alignment alignment) {
            QQmlExpression expression(QQmlEngine::contextForObject(table), table,
                QStringLiteral("positionViewAtCell(Qt.point(%1, %2), %3)")
                    .arg(cell.x()).arg(cell.y()).arg(int(alignment)));
            expression.evaluate();
            if (expression.hasError())
                qWarning() << expression.error();
            return !expression.hasError();
        };
        const auto scrollDiagnostic = [&] {
            return QStringLiteral("columns=%1, visible=(%2,%3)-(%4,%5), content=(%6,%7)/(%8,%9), viewport=%10x%11")
                .arg(table->property("columns").toInt())
                .arg(table->property("leftColumn").toInt()).arg(table->property("topRow").toInt())
                .arg(table->property("rightColumn").toInt()).arg(table->property("bottomRow").toInt())
                .arg(table->property("contentX").toReal()).arg(table->property("contentY").toReal())
                .arg(table->property("contentWidth").toReal()).arg(table->property("contentHeight").toReal())
                .arg(table->width()).arg(table->height());
        };
        const auto contentFits = [&] {
            const qreal tableBottom = panel->mapToItem(viewport, QPointF(0, panel->height())).y();
            return tableBottom <= viewport->property("availableHeight").toReal() + 1
                && qAbs(page->height() - tableBottom) < 2;
        };
        qreal compactHeight = 0;
        for (const QSize size : { QSize(1920, 1100), QSize(820, 600) })
        {
            window->resize(size);
            QTest::qWait(100);
            QTRY_COMPARE(table->property("rows").toInt(), 1);
            QTRY_VERIFY(panel->height() <= panel->property("contentHeight").toReal() + 1);
            QTRY_VERIFY(viewport->property("contentHeight").toReal()
                <= viewport->property("availableHeight").toReal() + 1);
            QTRY_VERIFY(contentFits());
            QVERIFY(table->height() < viewport->height() / 2);
            if (compactHeight > 0)
                QVERIFY(qAbs(panel->height() - compactHeight) < 2);
            compactHeight = panel->height();
            QVERIFY(capture(size.width() == 820 ? "master_table_compact.narrow.png"
                                               : "master_table_compact.wide.png"));
        }

        QVERIFY(search->setProperty("text", QString("no matching point")));
        QVERIFY(QMetaObject::invokeMethod(search, "textEdited"));
        QTRY_COMPARE(state->table()->rowCount(), 0);
        QTRY_COMPARE(table->property("rows").toInt(), 0);
        QTRY_VERIFY(hasText(panel, "暂无符合条件的点位"));
        QTRY_VERIFY(findVisualItem(panel, "lbl_mode_empty"));
        auto* empty = findVisualItem(panel, "lbl_mode_empty");
        QVERIFY(empty);
        QTRY_VERIFY(empty->isVisible());
        QTRY_VERIFY(QRectF(0, 0, table->width(), table->height()).contains(
            QRectF(empty->mapToItem(table, QPointF()), QSizeF(empty->width(), empty->height()))));
        QTRY_VERIFY(contentFits());
        QTRY_VERIFY(panel->height() <= compactHeight + 1);
        QVERIFY(capture("master_table_compact.empty.png"));
        QVERIFY(search->setProperty("text", QString()));
        QVERIFY(QMetaObject::invokeMethod(search, "textEdited"));
        QTRY_COMPARE(state->table()->rowCount(), 1);
        QVERIFY(clickButton(window, findVisualItem(window->contentItem(), "btn_master_station_start")));
        QTRY_VERIFY(state->running());
        QTRY_COMPARE(taskStatus->property("text").toString(), state->message());
        QTRY_VERIFY(contentFits());
        QVERIFY(clickButton(window, findVisualItem(window->contentItem(), "btn_master_station_stop")));
        QTRY_VERIFY(!state->busy());

        IedStore ieds;
        ieds.setDatabase(f.db);
        const auto scd = ieds.loadAllScdPoints();
        int scdId = 0;
        QString reference;
        for (const auto& point : scd)
            if (point.pointType == 1)
            {
                scdId = point.id;
                reference = point.reference;
                break;
            }
        QVERIFY(scdId > 0);
        PointTableStore points;
        points.setDatabase(f.db);
        MappingStore mappings;
        mappings.setDatabase(f.db);
        QVERIFY(f.db.transaction());
        for (int index = 1; index <= 80; ++index)
        {
            const QString name = "RCD extra " + QString::number(index);
            const int rcdId = points.saveRcdPoint(1, index + 1, 100 + index, 1,
                name, "", "", reference, 0, true, "");
            const int masterId = points.saveMasterPoint(1, 200 + index, name, "", 1, 600 + index, 1);
            QVERIFY(rcdId > 0 && masterId > 0);
            QVERIFY(mappings.savePointMapping(1, scdId, rcdId, masterId, 0, 1, "AUTO") > 0);
        }
        QVERIFY(f.db.commit());
        state->reload();
        QTRY_VERIFY(state->canStart());
        QTRY_COMPARE(state->table()->rowCount(), 81);
        QCOMPARE(state->table()->data(state->table()->index(80, 1)).toString(), QString("RCD extra 80"));
        workflow.setCurrentPage(3);
        QTRY_COMPARE(workflow.currentPage(), 3);
        QTRY_VERIFY(viewport->isVisible() && panel->isVisible());
        qreal wideTableHeight = 0;
        for (const QSize size : { QSize(1920, 1100), QSize(820, 600) })
        {
            window->resize(size);
            QTest::qWait(100);
            QVERIFY(capture(size.width() == 820 ? "master_table_compact.many.narrow.png"
                                               : "master_table_compact.many.wide.png"));
            QTRY_COMPARE(table->property("rows").toInt(), 81);
            QTRY_VERIFY(table->property("contentHeight").toReal() > table->height() * 4);
            QTRY_VERIFY(page->height() <= viewport->property("availableHeight").toReal() + 1);
            QTRY_VERIFY(contentFits());
            if (wideTableHeight > 0)
                QVERIFY(panel->height() < wideTableHeight);
            wideTableHeight = panel->height();
            QVERIFY(positionCell(QPoint(3, 80), Qt::AlignBottom));
            QTRY_COMPARE(table->property("bottomRow").toInt(), 80);
            QTRY_VERIFY(hasText(table, "RCD extra 80"));
            QTRY_VERIFY(contentFits());
        }
        QVERIFY(capture("master_table_compact.many.png"));
        QTRY_VERIFY(table->property("contentWidth").toReal() > table->width());
        QVERIFY(positionCell(QPoint(12, 80), Qt::AlignRight | Qt::AlignBottom));
        QTest::qWait(100);
        qInfo() << "horizontal scroll" << scrollDiagnostic();
        QVERIFY(capture("master_table_compact.many.horizontal.png"));
        QTRY_VERIFY(table->property("contentX").toReal() > 0);
        QTRY_VERIFY(qAbs(header->property("contentX").toReal() - table->property("contentX").toReal()) < 2);
        QTRY_VERIFY2(table->property("rightColumn").toInt() == 12
            && table->property("bottomRow").toInt() == 80, qPrintable(scrollDiagnostic()));
        QQuickItem* lastCell = nullptr;
        QTRY_VERIFY2(QMetaObject::invokeMethod(table, "itemAtCell", Q_RETURN_ARG(QQuickItem*, lastCell),
            Q_ARG(QPoint, QPoint(12, 80))) && lastCell, qPrintable(scrollDiagnostic()));
        QTest::mouseClick(window, Qt::RightButton, Qt::NoModifier,
            header->mapToScene(QPointF(20, header->height() / 2)).toPoint());
        auto* menu = panel->findChild<QObject*>("menu_mode_columns");
        QVERIFY(menu);
        QTRY_VERIFY(menu->property("opened").toBool());
        QVERIFY(QMetaObject::invokeMethod(menu, "close"));
        QTRY_VERIFY(!menu->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(panel, "toggleColumn", Q_ARG(QVariant, QVariant(12))));
        QTRY_VERIFY(panel->property("hiddenColumns").value<QJSValue>().toVariant().toMap().value("12").toBool());
        QCOMPARE(state->table()->rowCount(), 81);
        QTRY_VERIFY(contentFits());
        QVERIFY(QMetaObject::invokeMethod(panel, "toggleColumn", Q_ARG(QVariant, QVariant(12))));
        QTRY_VERIFY(!panel->property("hiddenColumns").value<QJSValue>().toVariant().toMap().value("12").toBool());
        QCOMPARE(warnings.size(), 0);
    }
    void tableScrollBarsAcceptMouseInput_data()
    {
        QTest::addColumn<QString>("mode");
        QTest::addColumn<bool>("horizontal");
        QTest::newRow("sequence-horizontal") << QString("sequence_forwarding") << true;
        QTest::newRow("sequence-vertical") << QString("sequence_forwarding") << false;
        QTest::newRow("master-horizontal") << QString("master_station_point_match") << true;
        QTest::newRow("master-vertical") << QString("master_station_point_match") << false;
    }
    void tableScrollBarsAcceptMouseInput()
    {
        QFETCH(QString, mode);
        QFETCH(bool, horizontal);
        ProjectFixture f;
        QVERIFY(configure(f, mode));
        PointTableStore points;
        points.setDatabase(f.db);
        for (int i = 0; i < 80; ++i)
            QVERIFY(points.saveMasterPoint(1, 103 + i, QString("滚动测试主站点%1").arg(i), "",
                PointType::YX, 502 + i, 1, 3 + i) > 0);
        ModeTransport transport;
        ImportPageState imports(nullptr, &transport, &transport);
        WorkflowState workflow;
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        auto* sequence = qobject_cast<SequenceManualState*>(imports.sequenceManual());
        auto* master = qobject_cast<MasterStationPointMatchState*>(imports.masterPointMatch());
        QTRY_VERIFY(mode == "sequence_forwarding" ? sequence->ready() : master->ready());
        QQmlApplicationEngine engine;
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.setInitialProperties({ { "imports", QVariant::fromValue(&imports) },
            { "workflow", QVariant::fromValue(&workflow) } });
        engine.load(QUrl("qrc:/qml/workflowshell.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        window->resize(820, 600);
        workflow.setCurrentPage(3);
        QTRY_VERIFY(findVisualItem(window->contentItem(), "tbv_mode_points"));
        auto* table = findVisualItem(window->contentItem(), "tbv_mode_points");
        auto* header = findVisualItem(window->contentItem(), "header_mode_points");
        auto* frozen = findVisualItem(window->contentItem(), "tbv_mode_frozen_points");
        QVERIFY(table && header);
        QTRY_COMPARE(table->property("rows").toInt(), 81);
        QTRY_VERIFY(table->property("contentWidth").toReal() > table->width() * 2);
        QTRY_VERIFY(table->property("contentHeight").toReal() > table->height() * 4);
        QQmlExpression attachedBar(QQmlEngine::contextForObject(table), table,
            horizontal ? QStringLiteral("ScrollBar.horizontal") : QStringLiteral("ScrollBar.vertical"));
        auto* bar = qobject_cast<QQuickItem*>(attachedBar.evaluate().value<QObject*>());
        QVERIFY2(!attachedBar.hasError(), qPrintable(attachedBar.error().toString()));
        QVERIFY(bar);
        QTRY_VERIFY(bar->isVisible() && bar->isEnabled() && bar->width() > 0 && bar->height() > 0);
        QTRY_VERIFY(bar->property("size").toReal() < 0.5);
        QTest::qWait(100);
        const char* offset = horizontal ? "contentX" : "contentY";
        const auto itemBounds = [](QQuickItem* item) {
            return QRectF(item->mapToScene(QPointF()), QSizeF(item->width(), item->height()));
        };
        QVERIFY(QRectF(QPointF(), QSizeF(window->size())).contains(itemBounds(bar)));
        const auto cellAt = [](QQuickItem* view, int column, int row) {
            QQuickItem* cell = nullptr;
            QMetaObject::invokeMethod(view, "itemAtCell", Q_RETURN_ARG(QQuickItem*, cell),
                Q_ARG(QPoint, QPoint(column, row)));
            return cell;
        };
        QQuickItem* firstName = frozen ? cellAt(frozen, 1, 0) : nullptr;
        QVERIFY(mode != "sequence_forwarding" || firstName);
        const qreal firstNameX = firstName ? firstName->mapToScene(QPointF()).x() : 0;
        auto* thumb = qobject_cast<QQuickItem*>(bar->property("contentItem").value<QObject*>());
        QVERIFY(thumb);
        QTRY_VERIFY(thumb->width() > 0 && thumb->height() > 0);
        // The initial vertical thumb can overlap a transparent outer ScrollView bar,
        // even when a later track click moves it into an unobstructed part of the table.
        const qreal beforeInitialDrag = table->property(offset).toReal();
        const QPoint initialStart = thumb->mapToScene(QPointF(thumb->width() / 2, thumb->height() / 2)).toPoint();
        const int initialDistance = int((horizontal ? bar->width() : bar->height()) * 0.18);
        const QPoint initialEnd = initialStart + (horizontal ? QPoint(initialDistance, 0) : QPoint(0, initialDistance));
        QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, initialStart);
        QTest::qWait(30);
        const bool initialThumbPressed = bar->property("pressed").toBool();
        QTest::mouseMove(window, initialStart + (initialEnd - initialStart) / 2, 30);
        QTest::mouseMove(window, initialEnd, 30);
        QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, initialEnd);
        QTest::qWait(50);
        const qreal initialDragChange = qAbs(table->property(offset).toReal() - beforeInitialDrag);
        qInfo() << "scrollbar initial thumb" << mode << horizontal << "bounds" << itemBounds(thumb)
            << "pressed" << initialThumbPressed << "content before/after" << beforeInitialDrag << table->property(offset);
        const qreal beforeTrack = table->property(offset).toReal();
        const QPoint track = bar->mapToScene(horizontal ? QPointF(bar->width() * 0.75, bar->height() / 2)
            : QPointF(bar->width() / 2, bar->height() * 0.75)).toPoint();
        QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, track);
        QTest::qWait(50);
        const bool trackPressed = bar->property("pressed").toBool();
        QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, track);
        qInfo() << "scrollbar track" << mode << horizontal << "bounds" << itemBounds(bar)
            << "pressed" << trackPressed << "content before/after" << beforeTrack << table->property(offset);
        QVERIFY2(trackPressed, "The visible scrollbar track must receive the real mouse press");
        QTRY_VERIFY(table->property(offset).toReal() > beforeTrack + 20);
        QVERIFY2(initialThumbPressed, "The initial scrollbar thumb must receive the real mouse press");
        QVERIFY(initialDragChange > 20);
        QTRY_VERIFY(qAbs(header->property("contentX").toReal() - table->property("contentX").toReal()) < 1);
        if (frozen) {
            QTRY_COMPARE(frozen->property("contentX").toReal(), qreal(0));
            QTRY_COMPARE(frozen->property("contentY").toReal(), table->property("contentY").toReal());
        }
        const qreal beforeDrag = table->property(offset).toReal();
        const QPoint dragStart = thumb->mapToScene(QPointF(thumb->width() / 2, thumb->height() / 2)).toPoint();
        const int distance = int((horizontal ? bar->width() : bar->height()) * 0.2)
            * (bar->property("position").toReal() > 0.3 ? -1 : 1);
        const QPoint dragEnd = dragStart + (horizontal ? QPoint(distance, 0) : QPoint(0, distance));
        QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, dragStart);
        QTest::qWait(30);
        const bool thumbPressed = bar->property("pressed").toBool();
        QTest::mouseMove(window, dragStart + (dragEnd - dragStart) / 2, 30);
        QTest::mouseMove(window, dragEnd, 30);
        QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, dragEnd);
        qInfo() << "scrollbar thumb" << mode << horizontal << "pressed" << thumbPressed
            << "content before/after" << beforeDrag << table->property(offset);
        QVERIFY2(thumbPressed, "The visible scrollbar thumb must receive the real mouse press");
        QTRY_VERIFY(qAbs(table->property(offset).toReal() - beforeDrag) > 20);
        QTRY_VERIFY(qAbs(header->property("contentX").toReal() - table->property("contentX").toReal()) < 1);
        if (frozen) {
            QTRY_COMPARE(frozen->property("contentX").toReal(), qreal(0));
            QTRY_COMPARE(frozen->property("contentY").toReal(), table->property("contentY").toReal());
            if (horizontal) {
                QTRY_VERIFY(cellAt(frozen, 1, 0));
                QCOMPARE(cellAt(frozen, 1, 0)->mapToScene(QPointF()).x(), firstNameX);
            } else {
                const int row = table->property("topRow").toInt();
                QTRY_VERIFY(cellAt(frozen, 1, row) && cellAt(table, 3, row));
                QVERIFY(qAbs(cellAt(frozen, 1, row)->mapToScene(QPointF()).y()
                    - cellAt(table, 3, row)->mapToScene(QPointF()).y()) < 1);
            }
        }
        QCOMPARE(warnings.size(), 0);
    }
    void sequenceWorkbenchLayoutAndActions()
    {
        ProjectFixture f;
        QVERIFY(configure(f, "sequence_forwarding"));
        PointTableStore points;
        points.setDatabase(f.db);
        for (int i = 0; i < 80; ++i)
            QVERIFY(points.saveMasterPoint(1, 103 + i, QString("未关联主站点%1").arg(i), "",
                PointType::YX, 502 + i, 1, 3 + i) > 0);
        ModeTransport transport;
        ImportPageState imports(nullptr, nullptr, &transport);
        WorkflowState workflow;
        const int originalTheme = workflow.theme();
        const auto restoreTheme = qScopeGuard([&] { workflow.setTheme(originalTheme); });
        auto* state = qobject_cast<SequenceManualState*>(imports.sequenceManual());
        auto* network = qobject_cast<NetworkPageState*>(imports.network());
        auto* report = qobject_cast<ReportPageState*>(imports.report());
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        QTRY_VERIFY(state->canStart() && network->ready());
        QQmlApplicationEngine engine;
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.setInitialProperties({ { "imports", QVariant::fromValue(&imports) },
            { "workflow", QVariant::fromValue(&workflow) } });
        engine.load(QUrl("qrc:/qml/workflowshell.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        workflow.setCurrentPage(3);
        QTRY_VERIFY(findVisualItem(window->contentItem(), "tbv_sequence_points"));
        auto* page = findVisualItem(window->contentItem(), "page_sequence_manual");
        auto* counts = findVisualItem(window->contentItem(), "lbl_sequence_manual_counts");
        auto* actions = findVisualItem(page, "bar_sequence_actions");
        auto* start = findVisualItem(page, "btn_sequence_manual_start");
        auto* finish = findVisualItem(page, "btn_sequence_manual_finish");
        auto* clearDisplay = findVisualItem(page, "btn_sequence_cleardisplay");
        auto* panel = findVisualItem(page, "tbv_sequence_points");
        auto* table = findVisualItem(panel, "tbv_mode_points");
        auto* frozen = findVisualItem(panel, "tbv_mode_frozen_points");
        auto* frozenHeader = findVisualItem(panel, "header_mode_frozen_points");
        QVERIFY(page && counts && actions && start && finish && clearDisplay && panel && table && frozen && frozenHeader);
        QCOMPARE(start->property("text").toString(), QString("▷ 开始"));
        QCOMPARE(finish->property("text").toString(), QString("□ 结束"));
        QCOMPARE(clearDisplay->property("text").toString(), QString("清空显示"));
        QVERIFY(clearDisplay->isEnabled());
        QVERIFY(!page->findChild<QObject*>("btn_sequence_clearfilter"));
        QVERIFY(!hasText(page, "清除筛选"));
        QVERIFY(!page->findChild<QObject*>("chk_sequence_failures"));
        QVERIFY(!hasText(page, "仅看异常"));
        QVERIFY(!page->findChild<QObject*>("btn_sequence_manual_session"));
        QVERIFY(!page->findChild<QObject*>("btn_sequence_manual_stop_services"));
        QVERIFY(!page->findChild<QObject*>("btn_sequence_more"));
        QVERIFY(!page->findChild<QObject*>("menu_sequence_operations"));
        QVERIFY(!page->findChild<QObject*>("lbl_connstatus_104"));
        auto* statusBar = findVisualItem(window->contentItem(), "bar_workflow_status");
        QVERIFY(statusBar);
        QVERIFY(isInside(counts, statusBar));
        QVERIFY(isInside(findVisualItem(window->contentItem(), "grp_sequence_connection_61850"), statusBar));
        QVERIFY(!findVisualItem(page, "grp_sequence_connection_61850"));
        QVERIFY(!findVisualItem(page, "btn_sequence_exceptions"));
        QVERIFY(!hasText(page, "刷新点表"));
        QCOMPARE(panel->property("choiceColumn").toInt(), 7);
        QCOMPARE(panel->property("statusColumn").toInt(), 5);
        QCOMPARE(state->table()->columnCount(), 13);
        QCOMPARE(state->table()->headerData(9, Qt::Horizontal).toString(), QString("映射状态"));
        QCOMPARE(state->table()->headerData(10, Qt::Horizontal).toString(), QString("问题说明"));
        QCOMPARE(panel->property("hiddenColumns").value<QJSValue>().toVariant().toMap(),
            (QVariantMap{{"8", true}, {"11", true}, {"12", true}}));
        QCOMPARE(panel->findChildren<QObject*>("menu_mode_columns").size(), 1);
        QCOMPARE(panel->findChildren<QObject*>("lbl_mode_empty").size(), 1);
        QCOMPARE(state->pointCount(), 81);
        QVERIFY(!findVisualItem(page, "le_sequence_offset"));
        const auto capture = [&](const QString& name) {
            const auto directory = qEnvironmentVariable("PMG_QML_MODES_CAPTURE_DIR");
            QTest::mouseMove(window, QPoint(1, 1));
            QTest::qWait(250);
            return directory.isEmpty() || window->grabWindow().save(QDir(directory).filePath(name));
        };
        const auto cellAt = [](QQuickItem* view, int column, int row) {
            QQuickItem* cell = nullptr;
            QMetaObject::invokeMethod(view, "itemAtCell", Q_RETURN_ARG(QQuickItem*, cell),
                Q_ARG(QPoint, QPoint(column, row)));
            return cell;
        };
        for (const QSize size : {QSize(1920, 1100), QSize(820, 600)}) {
            window->resize(size);
            QTest::qWait(100);
            const QRectF bounds(QPointF(), QSizeF(window->size()));
            const QRectF countBounds(counts->mapToScene(QPointF()), QSizeF(counts->width(), counts->height()));
            const QRectF actionBounds(actions->mapToScene(QPointF()), QSizeF(actions->width(), actions->height()));
            QVERIFY(bounds.contains(countBounds) && bounds.contains(actionBounds));
            QVERIFY(!countBounds.intersects(actionBounds));
            QVERIFY(countBounds.top() > actionBounds.bottom());
            if (size.width() >= 1440)
                QVERIFY(counts->property("contentWidth").toReal() <= counts->width() + 1);
            for (auto* control : {start, finish, panel})
                QVERIFY(bounds.contains(QRectF(control->mapToScene(QPointF()), QSizeF(control->width(), control->height()))));
            QTRY_VERIFY(cellAt(frozen, 1, 0) && cellAt(frozenHeader, 1, 0));
            QVERIFY(capture(size.width() == 820 ? "sequence_forwarding.table.many.narrow.png"
                                              : "sequence_forwarding.table.many.wide.png"));
        }
        QTRY_VERIFY(table->property("contentWidth").toReal() > table->width());
        const qreal masterNameX = cellAt(frozen, 1, 0)->mapToScene(QPointF()).x();
        QVERIFY(table->setProperty("contentX", 300));
        QTRY_COMPARE(table->property("contentX").toReal(), qreal(300));
        QCOMPARE(frozen->property("contentX").toReal(), qreal(0));
        QCOMPARE(cellAt(frozen, 1, 0)->mapToScene(QPointF()).x(), masterNameX);
        workflow.setTheme(2);
        QTest::qWait(100);
        QVERIFY(capture("sequence_forwarding.table.dark.png"));
        workflow.setTheme(originalTheme);
        QVERIFY(table->setProperty("contentY", 44 * 30));
        QTRY_COMPARE(frozen->property("contentY").toReal(), table->property("contentY").toReal());
        QTRY_VERIFY(cellAt(frozen, 1, 30) && cellAt(table, 4, 30));
        QVERIFY(qAbs(cellAt(frozen, 1, 30)->mapToScene(QPointF()).y()
            - cellAt(table, 4, 30)->mapToScene(QPointF()).y()) < 1);
        QVERIFY(capture("sequence_forwarding.table.many.horizontal.png"));
        QVERIFY(table->setProperty("contentX", 0));
        QVERIFY(table->setProperty("contentY", 0));
        QTRY_VERIFY(cellAt(frozen, 1, 0));
        const auto openColumnsMenu = [&] {
            QTest::mouseClick(window, Qt::RightButton, Qt::NoModifier,
                frozenHeader->mapToScene(QPointF(20, frozenHeader->height() / 2)).toPoint());
        };
        openColumnsMenu();
        auto* columnsMenu = panel->findChild<QObject*>("menu_mode_columns");
        QVERIFY(columnsMenu);
        QTRY_VERIFY(columnsMenu->property("opened").toBool());
        auto* iedColumn = panel->findChild<QQuickItem*>("menu_mode_column_8");
        QVERIFY(iedColumn);
        auto* menuView = qobject_cast<QQuickItem*>(columnsMenu->property("contentItem").value<QObject*>());
        QVERIFY(menuView);
        const auto iedCanBeClicked = [&] {
            const QRectF entry(iedColumn->mapToScene(QPointF()), QSizeF(iedColumn->width(), iedColumn->height()));
            const QRectF menuBounds(menuView->mapToScene(QPointF()), QSizeF(menuView->width(), menuView->height()));
            return menuBounds.contains(entry) && QRectF(QPointF(), QSizeF(window->size())).contains(entry);
        };
        const auto activateIedWithKeyboard = [&] {
            // Opening precedes popup reparenting/polish. Keyboard navigation also
            // brings the highlighted item into this scrollable menu's viewport.
            QTest::mouseMove(window, QPoint(1, 1));
            QTest::qWait(100);
            const int limit = columnsMenu->property("count").toInt() + 2;
            for (int step = 0; step < limit; ++step) {
                const int current = columnsMenu->property("currentIndex").toInt();
                if (current == 8 && step > 0) break;
                QTest::keyClick(window, current < 8 ? Qt::Key_Down : Qt::Key_Up);
                QTest::qWait(20);
            }
            if (!QTest::qWaitFor([&] {
                return columnsMenu->property("currentIndex").toInt() == 8
                    && iedColumn->isVisible() && iedColumn->isEnabled()
                    && iedColumn->width() > 0 && iedColumn->height() > 0 && iedCanBeClicked();
            })) {
                qWarning() << "IED menu item not reachable" << "currentIndex"
                    << columnsMenu->property("currentIndex") << "entry"
                    << QRectF(iedColumn->mapToScene(QPointF()), QSizeF(iedColumn->width(), iedColumn->height()))
                    << "viewport" << QRectF(menuView->mapToScene(QPointF()), QSizeF(menuView->width(), menuView->height()));
                return false;
            }
            QTest::keyClick(window, Qt::Key_Return);
            return true;
        };
        QCOMPARE(iedColumn->property("text").toString(), QString("IED"));
        QVERIFY(!iedColumn->property("checked").toBool());
        QVERIFY(activateIedWithKeyboard());
        QTRY_VERIFY(!columnsMenu->property("visible").toBool());
        QTRY_VERIFY(!panel->property("hiddenColumns").value<QJSValue>().toVariant().toMap().value("8").toBool());
        QQmlExpression revealIed(QQmlEngine::contextForObject(table), table,
            QStringLiteral("positionViewAtCell(Qt.point(8, 0), %1)").arg(int(Qt::AlignRight)));
        revealIed.evaluate();
        QVERIFY2(!revealIed.hasError(), qPrintable(revealIed.error().toString()));
        QTRY_VERIFY(cellAt(table, 8, 0) && cellAt(table, 8, 0)->isVisible());
        openColumnsMenu();
        QTRY_VERIFY(columnsMenu->property("opened").toBool());
        QVERIFY(iedColumn->property("checked").toBool());
        QVERIFY(activateIedWithKeyboard());
        QTRY_VERIFY(!columnsMenu->property("visible").toBool());
        QCOMPARE(panel->property("hiddenColumns").value<QJSValue>().toVariant().toMap(),
            (QVariantMap{{"8", true}, {"11", true}, {"12", true}}));
        QTRY_VERIFY(!cellAt(table, 8, 0) || !cellAt(table, 8, 0)->isVisible());
        QVERIFY(table->setProperty("contentX", 0));
        for (int column : {2, 3, 4, 5, 6, 7, 9, 10})
            QVERIFY(QMetaObject::invokeMethod(panel, "toggleColumn", Q_ARG(QVariant, QVariant(column))));
        QTRY_COMPARE(panel->property("visibleColumnCount").toInt(), 2);
        QTRY_COMPARE(table->property("contentHeight").toReal(), qreal(81 * 44));
        QVERIFY(table->setProperty("contentY", table->property("contentHeight").toReal() - table->height()));
        QTRY_COMPARE(frozen->property("contentY").toReal(), table->property("contentY").toReal());
        QTRY_VERIFY(cellAt(frozen, 1, 80));
        const QRectF frozenBounds(frozen->mapToScene(QPointF()), QSizeF(frozen->width(), frozen->height()));
        const auto* lastFrozen = cellAt(frozen, 1, 80);
        QVERIFY(frozenBounds.contains(QRectF(lastFrozen->mapToScene(QPointF()),
            QSizeF(lastFrozen->width(), lastFrozen->height()))));
        QVERIFY(capture("sequence_forwarding.table.frozen-only.png"));
        for (int column : {2, 3, 4, 5, 6, 7, 9, 10})
            QVERIFY(QMetaObject::invokeMethod(panel, "toggleColumn", Q_ARG(QVariant, QVariant(column))));
        QCOMPARE(panel->property("hiddenColumns").value<QJSValue>().toVariant().toMap(),
            (QVariantMap{{"8", true}, {"11", true}, {"12", true}}));
        QVERIFY(table->setProperty("contentY", 0));
        // No peer yet: creating the manual batch is still allowed.
        transport.receiver = false; emit transport.channelStateChanged();
        QVERIFY(clickButton(window, start));
        QTRY_VERIFY(state->active() && !state->sending());
        QVERIFY(!panel->property("editable").toBool());
        QVERIFY(!clearDisplay->isEnabled());
        QVERIFY(network->parametersFrozen());
        QVERIFY(network->canStopServices());
        const auto sendName = [&] {
            if (!QTest::qWaitFor([&] { return cellAt(frozen, 1, 0) != nullptr; })) return false;
            auto* cell = cellAt(frozen, 1, 0);
            QTest::mouseDClick(window, Qt::LeftButton, Qt::NoModifier,
                cell->mapToScene(QPointF(cell->width() / 2, cell->height() / 2)).toPoint());
            return true;
        };
        QVERIFY(sendName());
        const auto targetIed = state->table()->data(state->table()->index(0, 8)).toString();
        QVERIFY(!targetIed.isEmpty());
        QTRY_VERIFY(state->message().contains("当前没有 61850 客户端接入"));
        QVERIFY(state->message().contains(targetIed));
        QCOMPARE(transport.writes, 0);
        transport.receiver = true; emit transport.channelStateChanged();
        QVERIFY(sendName());
        QTRY_COMPARE(transport.writes, 1);
        QTRY_VERIFY(!state->sending());
        QCOMPARE(state->succeededCount(), 1);
        QVERIFY(clickButton(window, finish));
        QTRY_VERIFY(!state->confirmation().isEmpty());
        auto* confirmation = page->findChild<QObject*>("dlg_sequence_finish");
        QVERIFY(confirmation);
        QTRY_VERIFY(confirmation->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(confirmation, "reject"));
        QTRY_VERIFY(state->confirmation().isEmpty());
        QVERIFY(state->active());
        QVERIFY(clickButton(window, findVisualItem(page, "tab_sequence_type_1")));
        auto* offset = findVisualItem(page, "le_sequence_offset");
        QVERIFY(offset && !offset->isEnabled());
        for (const QString& name : {QString("tab_sequence_type"), QString("le_sequence_search"),
                 QString("btn_sequence_filter"), QString("le_sequence_offset"), QString("btn_sequence_cleardisplay")}) {
            auto* control = findVisualItem(page, name);
            QVERIFY(control);
            QVERIFY(QRectF(QPointF(), QSizeF(window->size())).contains(
                QRectF(control->mapToScene(QPointF()), QSizeF(control->width(), control->height()))));
        }
        const double originalOffset = state->offset();
        state->setOffset(0.75);
        QCOMPARE(state->offset(), originalOffset);
        QVERIFY(sendName());
        QTRY_COMPARE(transport.writes, 2);
        QTRY_VERIFY(!state->sending());
        QCOMPARE(transport.measurement, 8.1);
        QVERIFY(capture("sequence_forwarding.actions.yc.narrow.png"));
        QVERIFY(clickButton(window, findVisualItem(page, "tab_sequence_type_0")));
        QVERIFY(!findVisualItem(page, "le_sequence_offset"));
        QVERIFY(clickButton(window, finish));
        QTRY_VERIFY(confirmation->property("visible").toBool());
        auto* footer = qobject_cast<QQuickItem*>(confirmation->property("footer").value<QObject*>());
        QVERIFY(footer);
        QQuickItem* confirmFinish = nullptr;
        for (auto* child : footer->childItems())
            if (child->property("text").toString() == QString("确认结束")) confirmFinish = child;
        QVERIFY(confirmFinish);
        QVERIFY(clickButton(window, confirmFinish));
        QTRY_VERIFY(!state->busy());
        QTest::qWait(100);
        QVERIFY(!confirmation->property("visible").toBool());
        QVERIFY(!network->parametersFrozen());
        QVERIFY(network->canStopServices());
        QVERIFY(clearDisplay->isEnabled());
        QVERIFY(panel->property("editable").toBool());
        QCOMPARE(state->succeededCount(), 1);
        QTRY_VERIFY(report->hasData() && !report->busy());
        auto* reportButton = findVisualItem(window->contentItem(), "btn_workflow_report");
        QVERIFY(reportButton && reportButton->isEnabled());
        QVERIFY(clickButton(window, findVisualItem(page, "tab_sequence_type_1")));
        QTRY_VERIFY(offset->isEnabled());
        auto* search = findVisualItem(page, "le_sequence_search");
        QVERIFY(search->setProperty("text", QString("no matching point")));
        QVERIFY(QMetaObject::invokeMethod(search, "textEdited"));
        QCOMPARE(state->table()->rowCount(), 0);
        QCOMPARE(state->pointCount(), 1);
        QCOMPARE(state->succeededCount(), 1);
        QVERIFY(capture("sequence_forwarding.table.empty.png"));
        QVERIFY(clickButton(window, clearDisplay));
        QCOMPARE(search->property("text").toString(), QString("no matching point"));
        QCOMPARE(state->table()->rowCount(), 0);
        QCOMPARE(state->succeededCount(), 0);
        QVERIFY(search->setProperty("text", QString()));
        QVERIFY(QMetaObject::invokeMethod(search, "textEdited"));
        QCOMPARE(state->table()->rowCount(), 1);
        QCOMPARE(state->table()->data(state->table()->index(0, 5)).toString(), QString("待执行"));
        QVERIFY(clickButton(window, reportButton));
        QTRY_COMPARE(workflow.currentPage(), 4);
        QCOMPARE(warnings.size(), 0);
    }
    void masterActionLayoutAndSavedReport()
    {
        ProjectFixture f;
        QVERIFY(configure(f, "master_station_point_match"));
        ModeTransport transport;
        ImportPageState imports(nullptr, &transport);
        WorkflowState workflow;
        auto* state = qobject_cast<MasterStationPointMatchState*>(imports.masterPointMatch());
        auto* report = qobject_cast<ReportPageState*>(imports.report());
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        QTRY_VERIFY(state->canStart());
        QTRY_VERIFY(!report->busy());
        QQmlApplicationEngine engine;
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.setInitialProperties({ { "imports", QVariant::fromValue(&imports) },
            { "workflow", QVariant::fromValue(&workflow) } });
        engine.load(QUrl("qrc:/qml/workflowshell.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        workflow.setCurrentPage(3);
        QTRY_VERIFY(findVisualItem(window->contentItem(), "bar_master_station_actions"));
        auto* actions = findVisualItem(window->contentItem(), "bar_master_station_actions");
        auto* toolbar = findVisualItem(window->contentItem(), "grp_master_station_toolbar"); QVERIFY(toolbar);
        auto* page = findVisualItem(window->contentItem(), "page_master_station_point_match");
        QVERIFY(page);
        QVERIFY(!hasText(page, "主厂站自动对点"));
        QVERIFY(!hasText(page, "通道配置"));
        QVERIFY(!hasText(page, "刷新点表"));
        QVERIFY(!hasText(page, "查看执行报告"));
        QVERIFY(!hasText(page, "主站侧 104 Server → 本工具 104 Client → 三表映射 → 61850 模型。开始后逐条转发收到的初始化和测试点值，本工具不发送总召。"));
        const QStringList names{ "chk_master_station_follow", "sep_master_station_follow",
            "btn_master_station_start", "btn_master_station_pause",
            "btn_master_station_stop" };
        auto* counts = findVisualItem(window->contentItem(), "lbl_master_station_counts");
        auto* connection104 = findVisualItem(window->contentItem(), "grp_master_station_connection_104");
        auto* connection61850 = findVisualItem(window->contentItem(), "grp_master_station_connection_61850");
        QVERIFY(counts && connection104 && connection61850);
        QCOMPARE(counts->property("text").toString(), state->counts());
        QVERIFY(findVisualItem(page, "btn_master_station_filter"));
        QVERIFY(!findVisualItem(page, "btn_master_station_exceptions"));
        auto* statusBar = findVisualItem(window->contentItem(), "bar_workflow_status");
        QVERIFY(statusBar);
        QVERIFY(isInside(counts, statusBar));
        QVERIFY(isInside(connection104, statusBar));
        QVERIFY(isInside(connection61850, statusBar));
        QVERIFY(!findVisualItem(page, "grp_master_station_connections"));
        QVERIFY(findVisualItem(window->contentItem(), "btn_master_station_clear"));
        QVERIFY(!hasText(window->contentItem(), "仅看异常"));
        QVERIFY(!page->findChild<QObject*>("btn_master_station_stop_services"));
        QCOMPARE(findVisualItem(page, "btn_master_station_start")->property("text").toString(), QString("▷ 开始"));
        QCOMPARE(findVisualItem(page, "btn_master_station_pause")->property("text").toString(), QString("Ⅱ 暂停"));
        QCOMPARE(findVisualItem(page, "btn_master_station_stop")->property("text").toString(), QString("□ 结束"));
        QCOMPARE(findVisualItem(window->contentItem(), "grp_master_station_connections")->height(), qreal(32));
        const QStringList displayNames{ "le_master_station_search", "btn_master_station_clear",
            "btn_master_station_filter" };
        for (const QSize size : { QSize(1920, 1100), QSize(1423, 900), QSize(1280, 800), QSize(820, 600) })
        {
            window->resize(size);
            QTest::qWait(100);
            const QRectF viewportBounds(QPointF(), QSizeF(window->size()));
            const QRectF countsBounds(counts->mapToScene(QPointF()), QSizeF(counts->width(), counts->height()));
            QVERIFY(viewportBounds.contains(countsBounds));
            qreal previousRight = -1;
            qreal centerY = -1;
            for (const auto& name : names)
            {
                auto* control = findVisualItem(window->contentItem(), name);
                QVERIFY2(control, qPrintable(name));
                const QPointF topLeft = control->mapToScene(QPointF());
                const qreal right = topLeft.x() + control->width();
                const qreal center = topLeft.y() + control->height() / 2;
                QVERIFY(topLeft.x() >= previousRight);
                const QRectF bounds(topLeft, QSizeF(control->width(), control->height()));
                QVERIFY(viewportBounds.contains(bounds));
                QVERIFY(!countsBounds.intersects(bounds));
                if (centerY >= 0)
                    QVERIFY(qAbs(centerY - center) < 1);
                centerY = center;
                previousRight = right;
            }
            for (auto* badge : { connection104, connection61850 }) {
                QVERIFY(badge->width() >= 105); QCOMPARE(badge->height(), qreal(28));
            }
            QVERIFY(qAbs(previousRight + 6 - actions->mapToScene(QPointF(actions->width(), 0)).x()) < 1);
            const QRectF actionBounds(actions->mapToScene(QPointF()), QSizeF(actions->width(), actions->height()));
            qreal displayCenterY = -1;
            qreal displayPreviousRight = -1;
            for (const auto& name : displayNames)
            {
                auto* control = findVisualItem(page, name);
                QVERIFY2(control, qPrintable(name));
                const QRectF bounds(control->mapToScene(QPointF()), QSizeF(control->width(), control->height()));
                QVERIFY(viewportBounds.contains(bounds));
                QVERIFY(!actionBounds.intersects(bounds));
                QVERIFY(bounds.left() >= displayPreviousRight);
                if (displayCenterY >= 0)
                    QVERIFY(qAbs(displayCenterY - bounds.center().y()) < 1);
                displayCenterY = bounds.center().y();
                displayPreviousRight = bounds.right();
            }
            const auto searchWidth = findVisualItem(page, "le_master_station_search")->width();
            if (size.width() == 820)
                QVERIFY(searchWidth > 0 && searchWidth <= 240);
            else
                QCOMPARE(searchWidth, qreal(240));
            if (toolbar->property("stacked").toBool()) QVERIFY(displayCenterY > centerY);
            else QVERIFY(qAbs(displayCenterY - centerY) < 1);
            const auto capture = qEnvironmentVariable("PMG_QML_MODES_CAPTURE_DIR");
            if (!capture.isEmpty())
                QVERIFY(window->grabWindow().save(QDir(capture).filePath(
                    size.width() == 820 ? "master_station_point_match.actions.narrow.png"
                    : size.width() == 1920 ? "master_station_point_match.actions.wide.png"
                    : QString("master_station_point_match.actions.%1.png").arg(size.width()))));
        }
        auto* reportButton = findVisualItem(window->contentItem(), "btn_workflow_report");
        QVERIFY(reportButton);
        QCOMPARE(reportButton->property("text").toString(), QString("查看执行报告"));
        QVERIFY(!report->hasData());
        QVERIFY(!reportButton->isEnabled());
        QVERIFY(clickButton(window, findVisualItem(window->contentItem(), "btn_master_station_start")));
        QTRY_VERIFY(state->running());
        QVERIFY(clickButton(window, findVisualItem(page, "btn_master_station_pause")));
        QTRY_VERIFY(state->paused());
        QCOMPARE(findVisualItem(page, "btn_master_station_pause")->property("text").toString(), QString("▷ 继续"));
        QVERIFY(clickButton(window, findVisualItem(page, "btn_master_station_pause")));
        QTRY_VERIFY(!state->paused());
        QCOMPARE(findVisualItem(page, "btn_master_station_pause")->property("text").toString(), QString("Ⅱ 暂停"));
        QVERIFY(reportButton->isVisible());
        QVERIFY(!reportButton->isEnabled());
        emit transport.yxReceived(500, true, 0, { });
        QTRY_COMPARE(transport.writes, 1);
        QVERIFY(!reportButton->isEnabled());
        QVERIFY(clickButton(window, findVisualItem(window->contentItem(), "btn_master_station_stop")));
        QTRY_VERIFY(!state->busy());
        QTRY_VERIFY(report->hasData() && !report->busy());
        QCOMPARE(f.scalar("SELECT state FROM master_station_point_match_run").toString(), QString("INCOMPLETE"));
        QCOMPARE(f.scalar("SELECT status FROM master_station_point_match_result").toString(), QString("UPDATED"));
        QTRY_VERIFY(workflow.navigationHint().isEmpty());
        QVERIFY(reportButton->isVisible());
        QTRY_VERIFY(reportButton->isEnabled());
        QVERIFY(clickButton(window, reportButton));
        QTRY_COMPARE(workflow.currentPage(), 4);
        QVERIFY(!reportButton->isVisible());
        for (int pageIndex = 0; pageIndex < 5; ++pageIndex)
        {
            workflow.setCurrentPage(pageIndex);
            QTRY_COMPARE(workflow.currentPage(), pageIndex);
            QTRY_COMPARE(reportButton->isVisible(), pageIndex == 3);
        }
        QCOMPARE(warnings.size(), 0);
    }
    void masterStatisticsAndConnectionBadge()
    {
        ProjectFixture f;
        QVERIFY(configure(f, "master_station_point_match"));
        ModeTransport transport;
        ImportPageState imports(nullptr, &transport);
        WorkflowState workflow;
        const int originalTheme = workflow.theme();
        const auto restoreTheme = qScopeGuard([&] { workflow.setTheme(originalTheme); });
        auto* state = qobject_cast<MasterStationPointMatchState*>(imports.masterPointMatch());
        auto* network = qobject_cast<NetworkPageState*>(imports.network());
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        QTRY_VERIFY(state->canStart() && network->ready());
        std::unique_ptr<QObject> mockImports;
        QQmlApplicationEngine engine;
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.rootContext()->setContextProperty("testImports", &imports);
        engine.setInitialProperties({ { "imports", QVariant::fromValue(&imports) },
            { "workflow", QVariant::fromValue(&workflow) } });
        engine.load(QUrl("qrc:/qml/workflowshell.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        workflow.setCurrentPage(3);
        QTRY_VERIFY(findVisualItem(window->contentItem(), "grp_master_station_connection_104"));
        auto* viewport = findVisualItem(window->contentItem(), "page_master_station_point_match");
        auto* actions = findVisualItem(window->contentItem(), "bar_master_station_actions");
        auto* counts = findVisualItem(window->contentItem(), "lbl_master_station_counts");
        const auto connection104 = [&] { return findVisualItem(window->contentItem(), "grp_master_station_connection_104"); };
        const auto connection61850 = [&] { return findVisualItem(window->contentItem(), "grp_master_station_connection_61850"); };
        const auto status104 = [&] { return findVisualItem(window->contentItem(), "lbl_connstatus_104"); };
        const auto status61850 = [&] { return findVisualItem(window->contentItem(), "lbl_connstatus_61850"); };
        QVERIFY(viewport && actions && counts && connection104() && connection61850() && status104() && status61850());
        QVERIFY(transport.connected && state->canStart());
        QVERIFY(!network->channels().first().toMap().value("connected").toBool());
        QVERIFY(!network->activeServer());
        QVERIFY(!connection104()->property("connected").toBool());
        QVERIFY(!connection61850()->property("connected").toBool());
        QCOMPARE(connection104()->property("tone").toString(), QString("neutral"));
        QCOMPARE(connection61850()->property("tone").toString(), QString("neutral"));
        QCOMPARE(status104()->property("text").toString(), QString("未连接"));
        QCOMPARE(status61850()->property("text").toString(), QString("未启动"));

        // Property notifications exercise presentation; protocol state lifecycles are covered by qmlnetwork.
        QQmlComponent component(&engine);
        component.setData(R"QML(
import QtQuick
QtObject {
    property QtObject accounts: testImports.accounts
    property QtObject network: QtObject {
        property var channels: []
        property string serverStatus: "服务端未启动"
        property bool activeServer: false
        property var sessions: []
        property string serverConnectionStatus: "未启动"
        property string serverConnectionPhase: "neutral"
    }
    property QtObject masterPointMatch: QtObject {
        readonly property QtObject live: testImports.masterPointMatch
        property string counts: live.counts
        readonly property bool canStart: live.canStart
        readonly property string startHint: live.startHint
        readonly property bool canResume: live.canResume
        readonly property var resumableRuns: live.resumableRuns
        readonly property string taskSummary: live.taskSummary
        readonly property int taskType: live.taskType
        readonly property int firstIoa: live.firstIoa
        readonly property int lastIoa: live.lastIoa
        function canRetryPoint(row) { return live.canRetryPoint(row) }
        function masterPointIdAtRow(row) { return live.masterPointIdAtRow(row) }
        function canRetryMasterPoint(id) { return live.canRetryMasterPoint(id) }
        function retryMasterPoint(id) { live.retryMasterPoint(id) }
        function canResumeTask(runId) { return live.canResumeTask(runId) }
        function configureTask(type, first, last) { live.configureTask(type, first, last) }
        function resumeTask(runId) { live.resumeTask(runId) }
        function retryPoint(row) { live.retryPoint(row) }
        readonly property bool paused: live.paused
        readonly property bool running: live.running
        readonly property bool stopping: live.stopping
        readonly property bool persistenceFailed: live.persistenceFailed
        readonly property bool canStop: live.canStop
        readonly property bool busy: live.busy
        readonly property var table: live.table
        readonly property string message: live.message
        readonly property int exceptionCount: live.exceptionCount
        readonly property bool failuresOnly: live.failuresOnly
        readonly property var bayOptions: live.bayOptions
        readonly property int selectedBay: live.selectedBay
        function setBayFilter(id) { live.setBayFilter(id) }
        function filter(type, search, failures) { live.filter(type, search, failures) }
        function start() { live.start() }
        function pause() { live.pause() }
        function stop() { live.stop() }
        function stopServices() { live.stopServices() }
        function clear() { live.clear() }
    }
}
)QML", QUrl("qrc:/qml/testmasterstatus.qml"));
        mockImports.reset(component.create());
        QVERIFY2(mockImports, qPrintable(component.errorString()));
        auto* mockNetwork = mockImports->property("network").value<QObject*>();
        auto* mockState = mockImports->property("masterPointMatch").value<QObject*>();
        QVERIFY(mockNetwork && mockState);
        QVERIFY(viewport->setProperty("imports", QVariant::fromValue(mockImports.get())));
        QTRY_COMPARE(status104()->property("text").toString(), QString("未连接"));
        QTRY_COMPARE(status61850()->property("text").toString(), QString("未启动"));
        const auto setChannel = [&](const QString& channelStatus, bool connected, const QString& connectedAt) {
            return mockNetwork->setProperty("channels", QVariantList{ QVariantMap{
                { "status", channelStatus }, { "connected", connected }, { "connectedAt", connectedAt },
                { "ip", "127.0.0.1" } } });
        };
        const auto setServer = [&](const QString& serverStatus, const QString& phase) {
            return mockNetwork->setProperty("serverConnectionStatus", serverStatus)
                && mockNetwork->setProperty("serverConnectionPhase", phase);
        };
        QVERIFY(setChannel("连接中", false, {}));
        QTRY_COMPARE(connection104()->property("tone").toString(), QString("pending"));
        QVERIFY(!connection104()->property("connected").toBool());
        QCOMPARE(status104()->property("text").toString(), QString("连接中"));
        QCOMPARE(status61850()->property("text").toString(), QString("未启动"));
        QVERIFY(setChannel("已连接", true, "12:34:56"));
        QTRY_VERIFY(connection104()->property("connected").toBool());
        QCOMPARE(connection104()->property("tone").toString(), QString("connected"));
        QCOMPARE(status104()->property("text").toString(), QString("已连接"));
        QVERIFY(!connection61850()->property("connected").toBool());
        QVERIFY(mockNetwork->setProperty("activeServer", true));
        QVERIFY(mockNetwork->setProperty("serverStatus", QString("服务端运行中")));
        QCOMPARE(status61850()->property("text").toString(), QString("未启动"));
        QVERIFY(!connection61850()->property("connected").toBool());
        QVERIFY(setServer("未连接", "neutral"));
        QTRY_COMPARE(status61850()->property("text").toString(), QString("未连接"));
        QVERIFY(!connection61850()->property("connected").toBool());
        QVERIFY(mockNetwork->setProperty("sessions", QVariantList{QVariantMap{{"id", "1"}, {"ied", "IED1"}}}));
        QVERIFY(setServer("已连接", "connected"));
        QTRY_VERIFY(connection61850()->property("connected").toBool());
        QCOMPARE(status61850()->property("text").toString(), QString("已连接"));
        QVERIFY(setChannel("未连接", false, {}));
        QTRY_VERIFY(!connection104()->property("connected").toBool());
        QCOMPARE(status104()->property("text").toString(), QString("未连接"));
        QVERIFY(connection61850()->property("connected").toBool());
        QVERIFY(mockNetwork->setProperty("sessions", QVariantList{}));
        QVERIFY(setServer("未连接", "neutral"));
        QTRY_VERIFY(!connection61850()->property("connected").toBool());
        QCOMPARE(status104()->property("text").toString(), QString("未连接"));
        for (const auto& serverState : {QString("启动中"), QString("停止中")}) {
            QVERIFY(setServer(serverState, "pending"));
            QTRY_COMPARE(status61850()->property("text").toString(), serverState);
            QCOMPARE(connection61850()->property("tone").toString(), QString("pending"));
            QVERIFY(!connection61850()->property("connected").toBool());
            QCOMPARE(status104()->property("text").toString(), QString("未连接"));
        }
        QVERIFY(setServer("启动失败", "failed"));
        QTRY_COMPARE(connection61850()->property("tone").toString(), QString("failed"));
        QCOMPARE(status61850()->property("text").toString(), QString("启动失败"));
        QVERIFY(!connection61850()->property("connected").toBool());
        QCOMPARE(status104()->property("text").toString(), QString("未连接"));
        QVERIFY(setChannel("已连接", true, "13:45:00"));
        QTRY_COMPARE(status104()->property("text").toString(), QString("已连接"));
        QVERIFY(mockNetwork->setProperty("sessions", QVariantList{QVariantMap{{"id", "2"}, {"ied", "IED1"}}}));
        QVERIFY(setServer("已连接", "connected"));

        const auto capture = [&](const QString& name) {
            const auto directory = qEnvironmentVariable("PMG_QML_MODES_CAPTURE_DIR");
            return directory.isEmpty() || window->grabWindow().save(QDir(directory).filePath(name));
        };
        QVERIFY(mockState->setProperty("counts", QString(
            "已收到点数 1/2 · 点值接收 3 次")));
        workflow.setTheme(0);
        const QStringList controls{ "btn_master_station_start", "btn_master_station_pause",
            "btn_master_station_stop" };
        const auto badgeFits = [](QQuickItem* badge, QQuickItem* label) {
            if (!badge || !label) return false;
            const QRectF badgeBounds(badge->mapToScene(QPointF()), QSizeF(badge->width(), badge->height()));
            const QRectF labelBounds(label->mapToScene(QPointF()), QSizeF(label->width(), label->height()));
            return badge->width() >= 105 && badge->height() == 28
                && badgeBounds.contains(labelBounds)
                && label->property("contentWidth").toReal() <= label->width() + 1
                && label->property("contentHeight").toReal() <= label->height() + 1;
        };
        for (const QSize size : { QSize(1920, 1100), QSize(820, 600) })
        {
            window->resize(size);
            QTest::qWait(100);
            QTRY_VERIFY(counts->width() > 0 && counts->height() > 0);
            if (size.width() >= 1440)
                QTRY_VERIFY(counts->property("contentWidth").toReal() <= counts->width() + 1);
            QTRY_VERIFY(counts->property("contentHeight").toReal() <= counts->height() + 1);
            if (size.width() == 820)
                QCOMPARE(counts->property("lineCount").toInt(), 1);
            const QRectF countsBounds(counts->mapToScene(QPointF()), QSizeF(counts->width(), counts->height()));
            QVERIFY(QRectF(QPointF(), QSizeF(window->size())).contains(countsBounds));
            qreal previousRight = -1;
            qreal centerY = -1;
            for (const auto& name : controls)
            {
                auto* control = findVisualItem(window->contentItem(), name);
                QVERIFY2(control, qPrintable(name));
                const QPointF position = control->mapToScene(QPointF());
                QVERIFY(position.x() >= previousRight);
                const QRectF bounds(position, QSizeF(control->width(), control->height()));
                QVERIFY(QRectF(QPointF(), QSizeF(window->size())).contains(bounds));
                QVERIFY(!countsBounds.intersects(bounds));
                QVERIFY(QRectF(QPointF(), QSizeF(actions->width(), actions->height())).contains(
                    QRectF(control->mapToItem(actions, QPointF()), QSizeF(control->width(), control->height()))));
                const qreal center = bounds.center().y();
                if (centerY >= 0) QVERIFY(qAbs(centerY - center) < 1);
                centerY = center;
                if (name.startsWith("btn_")) {
                    auto* content = qobject_cast<QQuickItem*>(control->property("contentItem").value<QObject*>());
                    QVERIFY(content); QVERIFY(content->implicitWidth() <= content->width() + 1);
                }
                previousRight = bounds.right();
            }
            QTRY_VERIFY(badgeFits(connection104(), status104()) && badgeFits(connection61850(), status61850()));
            QVERIFY(capture(size.width() == 820 ? "master_station_point_match.stats.narrow.png"
                                               : "master_station_point_match.stats.wide.png"));
        }
        QList<QVector<QRgb>> themePalettes;
        for (int theme : {0, 1, 2}) {
            workflow.setTheme(theme);
            QVector<QRgb> serverPalette;
            const QVector<QPair<QString, QString>> states{{"未连接", "neutral"}, {"启动中", "pending"},
                {"已连接", "connected"}, {"启动失败", "failed"}};
            for (const auto& item : states) {
                QVERIFY(setServer(item.first, item.second));
                QTRY_COMPARE(connection61850()->property("tone").toString(), item.second);
                QCOMPARE(status61850()->property("text").toString(), item.first);
                QCOMPARE(connection61850()->property("connected").toBool(), item.second == "connected");
                const auto background = status61850()->property("color").value<QColor>();
                QVERIFY(background.isValid() && background.alpha() > 0);
                serverPalette.append(background.rgba());
                if (!badgeFits(connection61850(), status61850())) {
                    QTest::qWait(100);
                    QVERIFY(capture(QString("master_station_point_match.failed-fit.%1.png").arg(theme)));
                }
                QTRY_VERIFY2(badgeFits(connection61850(), status61850()), qPrintable(
                    QString("theme=%1, status=%2, badge=%3x%4 radius=%5, label=(%6,%7) %8x%9, content=%10x%11")
                        .arg(theme).arg(item.first).arg(connection61850()->width()).arg(connection61850()->height())
                        .arg(connection61850()->property("radius").toReal())
                        .arg(status61850()->mapToItem(connection61850(), QPointF()).x())
                        .arg(status61850()->mapToItem(connection61850(), QPointF()).y())
                        .arg(status61850()->width()).arg(status61850()->height())
                        .arg(status61850()->property("contentWidth").toReal())
                        .arg(status61850()->property("contentHeight").toReal())));
            }
            QSet<QRgb> distinctServerColors;
            for (const auto color : serverPalette) distinctServerColors.insert(color);
            QCOMPARE(distinctServerColors.size(), qsizetype(4));
            themePalettes.append(serverPalette);
            QSet<QRgb> clientColors;
            for (const auto& channelStatus : {QString("未连接"), QString("连接中"), QString("已连接")}) {
                const bool connected = channelStatus == "已连接";
                QVERIFY(setChannel(channelStatus, connected, "12:34:56"));
                QTRY_COMPARE(status104()->property("text").toString(), channelStatus);
                QCOMPARE(connection104()->property("tone").toString(), connected ? QString("connected")
                    : channelStatus == "连接中" ? QString("pending") : QString("neutral"));
                const auto background = status104()->property("color").value<QColor>();
                QVERIFY(background.isValid() && background.alpha() > 0);
                clientColors.insert(background.rgba());
                QTRY_VERIFY(badgeFits(connection104(), status104()));
            }
            QCOMPARE(clientColors.size(), qsizetype(3));
            QVERIFY(setChannel("连接中", false, {}));
            QTest::qWait(100);
            const QString themeName = theme == 0 ? "standard" : theme == 1 ? "light" : "dark";
            QVERIFY(capture("master_station_point_match.states." + themeName + ".png"));
        }
        QVERIFY(themePalettes[0] != themePalettes[1]); QVERIFY(themePalettes[1] != themePalettes[2]);
        workflow.setTheme(1);
        QVERIFY(setChannel("已连接", true, "13:45:00")); QVERIFY(setServer("已连接", "connected"));
        QTest::qWait(100);
        QVERIFY(capture("master_station_point_match.stats.light.png"));
        QVERIFY(mockState->setProperty("counts", state->counts()));
        QTest::qWait(100);
        QVERIFY(capture("master_station_point_match.connection.png"));
        QVERIFY(mockNetwork->setProperty("channels", QVariantList{}));
        QTRY_COMPARE(status104()->property("text").toString(), QString("未连接"));
        QVERIFY(!connection104()->property("connected").toBool());
        QVERIFY(connection61850()->property("connected").toBool());
        QVERIFY(viewport->setProperty("imports", QVariant::fromValue(&imports)));
        QTRY_COMPARE(counts->property("text").toString(), state->counts());
        QCOMPARE(status104()->property("text").toString(), QString("未连接"));
        QCOMPARE(status61850()->property("text").toString(), QString("未启动"));
        QCOMPARE(warnings.size(), 0);
    }
    void masterChannelStopServicesWaitsForReceipt()
    {
        ProjectFixture f;
        QVERIFY(configure(f, "master_station_point_match"));
        ModeTransport transport;
        transport.autoReply = false;
        ImportPageState imports(nullptr, &transport);
        WorkflowState workflow;
        auto* state = qobject_cast<MasterStationPointMatchState*>(imports.masterPointMatch());
        auto* network = qobject_cast<NetworkPageState*>(imports.network());
        const auto settleOnExit = qScopeGuard([&transport] { transport.reply(transport.pending); });
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        QTRY_VERIFY(state->canStart() && network->ready());
        std::unique_ptr<QObject> networkPresentation;
        QQmlApplicationEngine engine;
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.rootContext()->setContextProperty("testNetwork", network);
        engine.setInitialProperties({ { "imports", QVariant::fromValue(&imports) },
            { "workflow", QVariant::fromValue(&workflow) } });
        engine.load(QUrl("qrc:/qml/workflowshell.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        window->resize(820, 600);
        workflow.setCurrentPage(3);
        QTRY_VERIFY(findVisualItem(window->contentItem(), "btn_master_station_start"));
        QTest::qWait(100);
        QVERIFY(clickButton(window, findVisualItem(window->contentItem(), "btn_master_station_start")));
        QTRY_VERIFY(state->running());
        emit transport.yxReceived(500, true, 0, { });
        QTRY_COMPARE(transport.writes, 1);
        QVERIFY(network->parametersFrozen());
        QVERIFY(network->canStopServices());
        workflow.setCurrentPage(2);
        QTRY_VERIFY(window->findChild<QQuickItem*>("btn_network_establish"));
        QVERIFY(!window->findChild<QQuickItem*>("btn_network_more"));
        auto* networkPage = window->findChild<QQuickItem*>("btn_network_establish");
        while (networkPage && networkPage->property("network").value<QObject*>() != network)
            networkPage = networkPage->parentItem();
        QVERIFY(networkPage);
        // The fake point transport owns no real sockets. Present a running service,
        // while every parameter, operation and stop gate stays bound to the live state.
        QByteArray proxy = "import QtQuick\nQtObject {\n"
            "id: presentation\n"
            "signal changed()\n"
            "signal configurationInvalid(bool serverSection)\n"
            "signal networkOperationFailed(string title, string message)\n"
            "signal settingsSaveFinished(string error, bool projectChanged)\n"
            "property Connections networkNotifications: Connections {\n"
            "    target: testNetwork\n"
            "    function onChanged() { presentation.changed() }\n"
            "    function onConfigurationInvalid(serverSection) { presentation.configurationInvalid(serverSection) }\n"
            "    function onNetworkOperationFailed(title, message) { presentation.networkOperationFailed(title, message) }\n"
            "    function onSettingsSaveFinished(error, projectChanged) { presentation.settingsSaveFinished(error, projectChanged) }\n"
            "}\n";
        const auto* meta = network->metaObject();
        for (int i = meta->propertyOffset(); i < meta->propertyCount(); ++i) {
            const QByteArray name = meta->property(i).name();
            proxy += "readonly property var " + name + ": ";
            proxy += name == "active104" || name == "activeServer" ? "true\n" : "testNetwork." + name + "\n";
        }
        for (int i = meta->methodOffset(); i < meta->methodCount(); ++i) {
            const auto method = meta->method(i);
            if (method.methodType() == QMetaMethod::Signal || method.access() != QMetaMethod::Public)
                continue;
            QByteArrayList args;
            for (int j = 0; j < method.parameterCount(); ++j)
                args.append("arg" + QByteArray::number(j));
            proxy += "function " + method.name() + "(" + args.join(',') + ") { return testNetwork."
                + method.name() + "(" + args.join(',') + ") }\n";
        }
        proxy += "}\n";
        QQmlComponent component(&engine);
        component.setData(proxy, QUrl("qrc:/qml/testnetworkpresentation.qml"));
        networkPresentation.reset(component.create());
        QVERIFY2(networkPresentation, qPrintable(component.errorString()));
        QVERIFY(networkPage->setProperty("network", QVariant::fromValue(networkPresentation.get())));
        auto* stopServices = window->findChild<QQuickItem*>("btn_network_establish");
        QVERIFY(stopServices);
        QTRY_VERIFY(stopServices->isVisible() && stopServices->isEnabled());
        QCOMPARE(stopServices->property("text").toString(), QString("断开全部通道"));
        QSignalSpy networkChanges(network, &NetworkPageState::changed);
        bool allNotificationsAfterCommit = true;
        QObject serviceStopObserver;
        connect(network, &NetworkPageState::changed, &serviceStopObserver, [&] {
            // Service shutdown and parameter unfreeze share this notification.
            if (network->stoppingServices()) return;
            allNotificationsAfterCommit &= !state->busy()
                && f.scalar("SELECT state FROM master_station_point_match_run").toString() == "INTERRUPTED"
                && f.scalar("SELECT status FROM master_station_point_match_result").toString() == "UPDATED";
        });
        QVERIFY(clickButton(window, stopServices));
        auto* confirmation = window->findChild<QObject*>("dlg_network_stop_confirmation"); QVERIFY(confirmation);
        QTRY_VERIFY(confirmation->property("opened").toBool());
        QVERIFY(!state->stopping());
        QVERIFY(QMetaObject::invokeMethod(confirmation, "accept"));
        QVERIFY(state->stopping());
        QVERIFY(state->busy());
        QVERIFY(network->stoppingServices());
        QCOMPARE(stopServices->property("text").toString(), QString("正在断开…"));
        QVERIFY(!stopServices->isEnabled());
        QCOMPARE(f.scalar("SELECT state FROM master_station_point_match_run").toString(), QString("RUNNING"));
        emit transport.yxReceived(500, false, 0, { });
        QCOMPARE(transport.writes, 1);
        transport.reply(transport.pending);
        QTRY_VERIFY(!state->busy());
        QTRY_VERIFY(!networkChanges.isEmpty());
        QTRY_VERIFY(!network->stoppingServices());
        QVERIFY(allNotificationsAfterCommit);
        QVERIFY(!network->parametersFrozen());
        QVERIFY(network->canStopServices());
        QCOMPARE(f.scalar("SELECT count(*) FROM master_station_point_match_result").toInt(), 1);
        QCOMPARE(warnings.size(), 0);
    }
    void reportEntryFollowsMode_data()
    {
        QTest::addColumn<QString>("mode");
        QTest::newRow("station-remote-check") << QString("station_remote_check");
        QTest::newRow("master-station-simulation") << QString("master_station_simulation");
        QTest::newRow("sequence-forwarding") << QString("sequence_forwarding");
    }
    void reportEntryFollowsMode()
    {
        QFETCH(QString, mode);
        ProjectFixture f;
        QVERIFY(configure(f, mode));
        ModeTransport transport;
        ImportPageState imports(nullptr, &transport, &transport);
        WorkflowState workflow;
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        QTRY_VERIFY(imports.hasProject() && !imports.pointMatchBusy());
        if (mode == "master_station_simulation")
        {
            auto* acceptance = qobject_cast<PreAcceptanceState*>(imports.preAcceptance());
            QVERIFY(acceptance);
            QTRY_VERIFY2(acceptance->ready(), qPrintable(acceptance->message()));
            QVERIFY(acceptance->hasData());
        }
        QQmlApplicationEngine engine;
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.setInitialProperties({ { "imports", QVariant::fromValue(&imports) },
            { "workflow", QVariant::fromValue(&workflow) } });
        engine.load(QUrl("qrc:/qml/workflowshell.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        QTRY_VERIFY(workflow.canEnter(3));
        workflow.setCurrentPage(3);
        QTRY_COMPARE(workflow.currentPage(), 3);
        QVERIFY(findVisualItem(window->contentItem(), "btn_workflow_report"));
        QVERIFY(!findVisualItem(window->contentItem(), "btn_simulation_backend"));
        QCOMPARE(findVisualItem(window->contentItem(), "btn_backend_import") != nullptr,
            mode == "station_remote_check");
        QCOMPARE(warnings.size(), 0);
    }
    void pagesAndModeChannels()
    {
        for (const QString& mode : { QString("master_station_point_match"), QString("sequence_forwarding") })
        {
            ProjectFixture f;
            QVERIFY(configure(f, mode));
            ModeTransport transport;
            ImportPageState imports(nullptr, &transport, &transport);
            WorkflowState workflow;
            imports.openProject(QUrl::fromLocalFile(f.directory.path()));
            QTRY_VERIFY(imports.hasProject());
            QTRY_VERIFY(!imports.pointMatchBusy());
            QTRY_VERIFY(mode == "sequence_forwarding"
                    ? qobject_cast<SequenceManualState*>(imports.sequenceManual())->ready()
                    : qobject_cast<MasterStationPointMatchState*>(imports.masterPointMatch())->ready());
            auto* network = qobject_cast<NetworkPageState*>(imports.network());
            QTRY_VERIFY(network->ready());
            QCOMPARE(network->channel104Supported(), mode == "master_station_point_match");
            QVERIFY(network->serverSupported());
            QQmlApplicationEngine engine;
            QList<QQmlError> warnings;
            connect(&engine, &QQmlApplicationEngine::warnings, &engine,
                [&](const QList<QQmlError>& items) { warnings += items; });
            engine.setInitialProperties({ { "imports", QVariant::fromValue(&imports) },
                { "workflow", QVariant::fromValue(&workflow) } });
            engine.load(QUrl("qrc:/qml/workflowshell.qml"));
            QVERIFY(!engine.rootObjects().isEmpty());
            auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
            QVERIFY(window);
            workflow.setCurrentPage(3);
            QTest::qWait(30);
            QVERIFY(window->findChild<QObject*>(
                mode == "sequence_forwarding" ? "btn_sequence_manual_start" : "btn_master_station_start"));
            window->resize(820, 600);
            QTest::qWait(30);
            auto* start = qobject_cast<QQuickItem*>(window->findChild<QObject*>(
                mode == "sequence_forwarding" ? "btn_sequence_manual_start" : "btn_master_station_start"));
            QVERIFY(start);
            const auto position = start->mapToItem(window->contentItem(), QPointF());
            QVERIFY(position.x() >= 0);
            QVERIFY(position.x() + start->width() <= window->width());
            QTRY_VERIFY(hasText(
                window->contentItem(), mode == "sequence_forwarding" ? QString("主站1") : QString("RCD1")));
            const auto capture = qEnvironmentVariable("PMG_QML_MODES_CAPTURE_DIR");
            if (!capture.isEmpty())
                QVERIFY(window->grabWindow().save(QDir(capture).filePath(mode + ".png")));
            workflow.setCurrentPage(2);
            QTest::qWait(30);
            QVERIFY(!window->findChild<QObject*>("btn_network_start_server"));
            auto* stopServices = window->findChild<QObject*>("btn_network_establish");
            QVERIFY(stopServices);
            QCOMPARE(stopServices->property("text").toString(), QString("建立通道"));
            QVERIFY2(warnings.isEmpty(), warnings.isEmpty() ? "" : qPrintable(warnings.first().toString()));
        }
    }
};
QTEST_MAIN(QmlPointMatchModesTest)
#include "qmlpointmatchmodestest.moc"
