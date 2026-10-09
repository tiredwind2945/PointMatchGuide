#include "test/projectdata/qmlimportfixture.h"
#include "ui/qml/importpagestate.h"
#include "ui/qml/masterstationpointmatchstate.h"
#include "ui/qml/sequencemanualstate.h"
#include "ui/qml/reportpagestate.h"
#include "ui/qml/networkpagestate.h"
#include "ui/qml/workflowstate.h"
#include "pointmatch/common/core/pointmatchtransport.h"
#include "pointmatch/common/models/pointmatchtablemodel.h"
#include "pointmatch/masterstationpointmatch/store/masterstationpointmatchstore.h"
#include "pointmatch/sequenceforwarding/store/sequenceforwardingstore.h"
#include "pointmatch/stationremotecheck/store/backendverificationstore.h"
#include "store/configuration/channelconfigstore.h"
#include "store/configuration/pointmatchconfigstore.h"
#include "pointmatch/report/pointmatchreportreader.h"
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QQuickItem>
#include <QQuickStyle>
#include <QAbstractItemModelTester>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include <QSignalSpy>
#include <QScopeGuard>

class ModeTransport final : public PointMatchTransport
{
public:
    ModeTransport()
        : PointMatchTransport(nullptr)
    {
    }
    bool server = true, connected = true, receiver = true, current = false, accept = true, autoReply = true;
    int writes = 0;
    double measurement = 0;
    quint64 next = 1, pending = 0;
    QVariant pendingValue;
    bool is104Connected() const override { return connected; }
    int commonAddress() const override { return 1; }
    bool is61850ServerRunning() const override { return server; }
    int clientCount() const override { return receiver ? 1 : 0; }
    bool hasRequiredReportReceivers() const override { return receiver; }
    bool is61850PointReady(const QString&, int) const override { return server && receiver; }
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
        return receiver ? PointMatchReadiness::Ready : PointMatchReadiness::IedDisconnected;
    }
    quint64 requestUpdate(const QString&, int, const QVariant& v, const QDateTime&, quint8 = 0) override
    {
        ++writes;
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
    void masterInitializationPersistenceAndReport()
    {
        ProjectFixture f;
        QVERIFY(configure(f, "master_station_point_match"));
        QSqlQuery names(f.db);
        QVERIFY(names.exec("UPDATE rcd_point SET description='RCD description distinct from name'"));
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
        state->start();
        QTRY_VERIFY(state->waiting());
        emit transport.yxReceived(7, true, 0, { });
        emit transport.ycReceived(0x4008, 20, 0, { });
        QCOMPARE(transport.writes, 0);
        state->pause();
        QVERIFY(!state->paused());
        emit transport.initializationComplete();
        QVERIFY(!state->waiting());
        emit transport.yxReceived(7, true, 0, QDateTime::currentDateTime());
        emit transport.ycReceived(0x4008, 20, 0, QDateTime::currentDateTime());
        QTRY_COMPARE(transport.writes, 2);
        QTRY_COMPARE(state->table()->data(state->table()->index(1, 9)).toString(), QStringLiteral("模型已更新"));
        QCOMPARE(transport.measurement, 10.0);
        state->pause();
        emit transport.yxReceived(7, false, 0, { });
        QCOMPARE(transport.writes, 2);
        state->pause();
        QVERIFY(!state->paused());
        state->stop();
        QTRY_VERIFY(!state->busy());
        QCOMPARE(f.scalar("SELECT count(*) FROM master_station_point_match_result").toInt(), 3);
        report->setActive(true);
        QTRY_VERIFY(!report->busy());
        QCOMPARE(report->summary().value("pass").toInt(), 2);
        report->exportReport(QUrl::fromLocalFile(f.directory.filePath("master.xlsx")));
        QTRY_VERIFY(!report->exporting());
        QVERIFY2(QFileInfo::exists(f.directory.filePath("master.xlsx")), qPrintable(report->message()));
        QXlsx::Document book(f.directory.filePath("master.xlsx"));
        QVERIFY(book.selectSheet("主厂站执行明细"));
        QCOMPARE(book.read(1, 2).toString(), QStringLiteral("RCD点名"));
        QCOMPARE(book.read(2, 2).toString(), QStringLiteral("RCD1"));
        QCOMPARE(book.read(1, 6).toString(), QStringLiteral("转换值"));
        transport.connected = false;
        emit transport.channelStateChanged();
        QVERIFY(!state->canStart());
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
        QTRY_VERIFY(state->waiting());
        emit transport.initializationComplete();
        emit transport.yxReceived(7, true, 0, { });
        emit transport.yxReceived(99, true, 0, { });
        QTRY_VERIFY(state->counts().contains(QStringLiteral("模型更新 1")));
        QTRY_COMPARE(state->table()->rowCount(), 3);
        state->stop();
        QTRY_VERIFY(!state->busy());
        state->reload();
        QTRY_VERIFY(!state->busy());
        QVERIFY(state->counts().contains(QStringLiteral("正式接收 2")));
        QVERIFY(state->counts().contains(QStringLiteral("异常 1")));
        state->start();
        QTRY_VERIFY(state->waiting());
        QCOMPARE(state->table()->rowCount(), 2);
        QVERIFY(state->counts().contains(QStringLiteral("正式接收 0")));
        for (int row = 0; row < state->table()->rowCount(); ++row)
        {
            QCOMPARE(state->table()->data(state->table()->index(row, 9)).toString(), QStringLiteral("待接收"));
            for (const int column : { 4, 5, 8, 11 })
                QVERIFY(state->table()->data(state->table()->index(row, column)).toString().isEmpty());
        }
        state->stop();
        QTRY_VERIFY(!state->busy());
        imports.closeProject();
        QTRY_VERIFY(!imports.hasProject());
        QVERIFY(state->counts().contains(QStringLiteral("正式接收 0")));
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
        QTRY_VERIFY(state->waiting());
        emit transport.initializationComplete();
        emit transport.yxReceived(7, true, 0, { });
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
        emit transport.yxReceived(7, false, 0, { });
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
        QTRY_VERIFY(state->waiting());
        emit transport.initializationComplete();
        emit transport.yxReceived(7, true, 0, { });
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
        QTRY_VERIFY(state->waiting());
        QVERIFY(!state->persistenceFailed());
        state->stop();
        QTRY_VERIFY(!state->busy());
        QCOMPARE(f.scalar("SELECT state FROM master_station_point_match_run").toString(), QString("STOPPED"));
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
        QTRY_VERIFY(state->waiting());
        emit transport.initializationComplete();
        QSqlQuery query(f.db);
        QVERIFY(query.exec("CREATE TRIGGER reject_master_overflow BEFORE INSERT ON master_station_point_match_result "
                           "BEGIN SELECT RAISE(ABORT,'injected');END"));
        for (int i = 0; i < 4097; ++i)
            emit transport.yxReceived(7, i % 2, 0, { });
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
        QVERIFY(state->table()->data(state->table()->index(0, 8)).toString().contains("已验收"));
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
        QVERIFY(!state->table()->data(state->table()->index(0, 8)).toString().contains("已验收"));
        state->send(0, 1);
        QTRY_COMPARE(transport.writes, 4);
        QTRY_VERIFY(!state->sending());
        QVERIFY(!state->table()->data(state->table()->index(0, 8)).toString().contains("已验收"));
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
        QVERIFY(state->table()->data(state->table()->index(0, 8)).toString().contains("已验收"));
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
        QTRY_VERIFY(state->waiting());
        emit transport.initializationComplete();
        QSqlQuery query(f.db);
        QVERIFY(query.exec("CREATE TRIGGER reject_master BEFORE INSERT ON master_station_point_match_result "
                           "BEGIN SELECT RAISE(ABORT,'injected');END"));
        emit transport.yxReceived(7, true, 0, { });
        QTRY_VERIFY(state->persistenceFailed());
        QVERIFY(state->busy());
        QVERIFY(!state->running());
        QVERIFY(state->canStop());
        emit transport.yxReceived(7, false, 0, { });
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
        QCOMPARE(state->table()->data(state->table()->index(0, 8)).toString(), QString("不可执行"));
        QVERIFY(query.exec("CREATE TRIGGER reject_child BEFORE UPDATE ON rcd_merged_member BEGIN SELECT "
                           "RAISE(ABORT,'injected');END"));
        state->selectChild(0, 0);
        QTRY_VERIFY(!state->busy());
        QCOMPARE(points.loadRcdPointByPointNo(1, 7).selectedMergedReference, QString("missing"));
        QVERIFY(query.exec("DROP TRIGGER reject_child"));
        state->selectChild(0, 0);
        QTRY_VERIFY(!state->busy());
        QCOMPARE(points.loadRcdPointByPointNo(1, 7).selectedMergedReference, reference);
        state->start();
        QTRY_VERIFY(state->active());
        QTRY_VERIFY(!state->sending());
        state->selectChild(0, 1);
        QTRY_VERIFY(!state->sending());
        state->send(0, 1);
        QCOMPARE(transport.writes, 0);
        state->selectChild(0, 0);
        QTRY_VERIFY(!state->sending());
        state->send(0, 1);
        QTRY_COMPARE(transport.writes, 1);
        QTRY_VERIFY(!state->sending());
        QCOMPARE(
            f.scalar("SELECT scd_reference FROM sequence_forwarding_result WHERE queue_index=1").toString(),
            reference);
        state->stopServices();
        QTRY_VERIFY(!state->busy());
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
        QVERIFY(!state->table()->data(state->table()->index(0, 8)).toString().contains("已验收"));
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
        QVERIFY(maps.savePointMapping(1, original.scdPointId, duplicate, original.masterPointId, 0, 1, "AUTO")
            > 0);
        ModeTransport transport;
        ImportPageState imports(nullptr, &transport);
        auto* state = qobject_cast<MasterStationPointMatchState*>(imports.masterPointMatch());
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        QTRY_VERIFY(state->canStart());
        QCOMPARE(state->table()->rowCount(), 3);
        state->start();
        QTRY_VERIFY(state->waiting());
        emit transport.initializationComplete();
        emit transport.ycReceived(0x4008, 10, 0, { });
        QCOMPARE(transport.writes, 0);
        state->filter(2, "", false);
        QCOMPARE(state->table()->rowCount(), 2);
        for (int row = 0; row < 2; ++row)
            QTRY_COMPARE(state->table()->data(state->table()->index(row, 9)).toString(), QString("AMBIGUOUS"));
        emit transport.ycReceived(99, 1, 0, { });
        emit transport.ycReceived(99, 2, 0, { });
        QTRY_COMPARE(state->table()->rowCount(), 3);
        state->stop();
        QTRY_VERIFY(!state->busy());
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
                mode == "sequence_forwarding" ? "btn_sequence_manual_session" : "btn_master_station_start"));
            window->resize(820, 600);
            QTest::qWait(30);
            auto* start = qobject_cast<QQuickItem*>(window->findChild<QObject*>(
                mode == "sequence_forwarding" ? "btn_sequence_manual_session" : "btn_master_station_start"));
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
            QVERIFY(window->findChild<QObject*>("btn_network_start_server"));
            QVERIFY2(warnings.isEmpty(), warnings.isEmpty() ? "" : qPrintable(warnings.first().toString()));
        }
    }
};
QTEST_MAIN(QmlPointMatchModesTest)
#include "qmlpointmatchmodestest.moc"
