#include "test/projectdata/qmlimportfixture.h"
#include "pointmatch/stationremotecheck/store/stationremotecheckrepository.h"
#include "pointmatch/stationremotecheck/store/backendverificationrepository.h"
#include "ui/qml/states/importpagestate.h"
#include "ui/qml/states/simulationpagestate.h"
#include "ui/qml/states/stationremoteautostate.h"
#include "ui/qml/states/backendverificationstate.h"
#include "ui/qml/states/workflowstate.h"
#include "store/configuration/pointmatchconfigstore.h"
#include "store/configuration/channelconfigstore.h"
#include <QStandardPaths>
#include <QSettings>
#include <QLockFile>
#include <QDir>
#include <QJsonDocument>
#include <QSignalSpy>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>

class AutoTransport final : public PointMatchTransport {
public:
    bool online=true,feedback=true,ack=true,gi=true,giSuccess=true,delayCancel=false;
    bool connected104=true,server=true,receiver=true;
    QSet<int> disconnectedChannels;
    QSet<QString> inverted;
    QSet<QString> blockedOutputs;
    bool requireRegisteredReferences=false;
    QSet<QString> registeredReferences;
    QVector<int> participating{0};
    int giCount=0,omitGiIoa=0,giDelayMs=0,sourceSkewMs=0;
    bool sourceTimestamp=true;
    QSet<quint64> released;
    QString failReference;
    QHash<QString,int> addresses;
    QHash<QString,bool> values;
    QVector<QDateTime> sends;
    QVector<QString> sentReferences;
    QVector<bool> sentValues;
    QVector<quint64> requests;
    QVector<PointMatchSoeSample> samples;
    int updates=0;
    bool is104Connected()const override{return online && connected104;}
    QVariantList acceptanceChannels()const override{QVariantList result;for(int channel:participating)
        result.append(QVariantMap{{"channel",channel},{"connected",online && connected104 && !disconnectedChannels.contains(channel)},{"endpoint",QString::number(channel)}});return result;}
    quint64 requestInterrogation(int channel)override{
        if(!is104Connected() || disconnectedChannels.contains(channel))return 0;
        const auto id=quint64(100000+(++giCount));
        if(gi)QTimer::singleShot(giDelayMs,this,[this,channel,id]{
            if(released.contains(id))return;
            for(auto it=addresses.cbegin();it!=addresses.cend();++it)if(it.value()!=omitGiIoa)
                emit interrogationYxReceived(channel,id,quint32(it.value()),values.value(it.key())!=inverted.contains(it.key()),0,{});
            emit interrogationFinished(channel,id,giSuccess,{});
        });return id;
    }
    void releaseInterrogation(int,quint64 id)override{released.insert(id);}
    int commonAddress()const override{return 1;}
    bool is61850ServerRunning()const override{return online && server;}
    int clientCount()const override{return 2;}
    bool hasRequiredReportReceivers()const override{return online && receiver;}
    bool is61850PointReady(const QString &ref,int)const override{return online && (!requireRegisteredReferences || registeredReferences.contains(ref));}
    bool readYXValue(const QString &ref,bool &value)const override{value=values.value(ref);return is61850PointReady(ref,1);}
    bool simulateYX(const QString &,bool,quint8,const QDateTime &)override{return false;}
    bool simulateYC(const QString &,double,quint8,const QDateTime &)override{return false;}
    bool sendRemoteControl(int,bool)override{return false;}
    bool sendSetpoint(int,double)override{return false;}
    quint64 requestUpdate(const QString &ref,int,const QVariant &value,const QDateTime &time,quint8)override{
        const auto id=quint64(++updates);requests.append(id);sends.append(QDateTime::currentDateTimeUtc());sentReferences.append(ref);sentValues.append(value.toBool());
        if(ack)QTimer::singleShot(0,this,[this,id,ref,value,time]{
            const bool success=ref!=failReference;
            const bool changed=values.value(ref)!=value.toBool();
            if(success)values[ref]=value.toBool();
            emit updateFinished(id,success?UpdateResult::Updated:UpdateResult::Rejected);
            if(success && feedback && changed)for(int channel:participating){PointMatchSoeSample sample;sample.channel=channel;sample.ioa=addresses.value(ref);
                sample.value=blockedOutputs.contains(ref)?false:value.toBool()!=inverted.contains(ref);
                sample.sourceTime=sourceTimestamp?time.addMSecs(sourceSkewMs):QDateTime();sample.receivedTime=QDateTime::currentDateTimeUtc();
                sample.typeId=sourceTimestamp?30:1;sample.cause=3;sample.hasFullTimestamp=sourceTimestamp;samples.append(sample);emit soeSampleReceived(sample);}
        });
        return id;
    }
    void cancelUpdate(quint64 id)override{if(!delayCancel)QTimer::singleShot(0,this,[this,id]{emit updateFinished(id,UpdateResult::Cancelled);});}
};
class StationAutoPersistenceTest final : public QObject {
    Q_OBJECT
    static QQuickItem *find(QQuickItem *root,const QString &name){
        if(root->objectName()==name)return root;
        for(auto *child:root->childItems())if(auto *item=find(child,name))return item;
        return nullptr;
    }
    static bool configure(ProjectFixture &fixture){
        if(!fixture.init() || !fixture.importScd()){qWarning()<<"fixture/SCD";return false;}
        BackendVerificationStore backend;backend.setDatabase(fixture.db);QString error;if(!backend.createTables(&error)){qWarning()<<error;return false;}
        PointMatchConfigStore config;config.setDatabase(fixture.db);config.createTables();
        PointMatchConfig settings;settings.timeoutMs=500;if(!config.save(1,settings)){qWarning()<<"config save";return false;}
        ChannelConfigStore channels;channels.setDatabase(fixture.db);if(!channels.createTables(&error)){qWarning()<<error;return false;}
        auto preview=EngineeringImportTask::prepare(fixture.directory.path(),fixture.rcd(),2);
        if(!preview.isValid()){qWarning()<<preview.error;return false;}
        auto committed=EngineeringImportTask::commit(preview.prepared,{}, {0,0,0,0});if(!committed.committed){qWarning()<<committed.error;return false;}
        QXlsx::Document book;book.addSheet("遥信");book.write(1,1,"点号");book.write(1,2,"实际信号");
        book.write(2,1,3);book.write(2,2,"信号B");book.write(3,1,7);book.write(3,2,"信号A");
        book.write(4,1,99);book.write(4,2,"未关联主站点");
        const auto path=fixture.source.filePath("auto-master.xlsx");if(!book.saveAs(path))return false;
        preview=EngineeringImportTask::prepare(fixture.directory.path(),path,4);
        if(!preview.isValid()){qWarning()<<preview.error;return false;}
        committed=EngineeringImportTask::commit(preview.prepared,{}, {0,0,0});if(!committed.committed){qWarning()<<committed.error;return false;}
        QSqlQuery query(fixture.db);
        const bool updated=query.exec("UPDATE point_match_config SET timeout_ms=500")
            && query.exec("UPDATE master_point SET name='主站-'||name");
        if(!updated)qWarning()<<query.lastError();return updated;
    }
    static void bind(AutoTransport &transport,const StationRemoteCheckSnapshot &snapshot){
        for(const auto &p:snapshot.masterRows)if(p.scdPointId>0){transport.addresses[p.scdReference]=p.masterIoa;
            if(p.rcdNegative==1 && !snapshot.selectedChildren.value(p.masterPointId))transport.inverted.insert(p.scdReference);}
    }

private slots:
    void initTestCase(){
        QStandardPaths::setTestModeEnabled(true);QQuickStyle::setStyle("Basic");
        QCoreApplication::setOrganizationName(QStringLiteral("PointMatchGuideTests"));
        static QTemporaryDir settingsDirectory;QVERIFY(settingsDirectory.isValid());
        QSettings::setPath(QSettings::NativeFormat,QSettings::UserScope,settingsDirectory.path());
    }
    void captureFailureWaitsForUpdateAndResultsBeforeFinishing(){
        ProjectFixture fixture;QVERIFY(configure(fixture));AutoTransport transport;transport.ack=false;transport.delayCancel=true;
        bind(transport,StationRemoteCheckRepository::read(fixture.directory.path()));
        QSqlQuery query(fixture.db);QVERIFY(query.exec("CREATE TRIGGER reject_capture BEFORE INSERT ON backend_master_yx_event BEGIN SELECT RAISE(ABORT,'evidence disk failure'); END"));
        ImportPageState imports(nullptr,nullptr,nullptr,nullptr,&transport);imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        auto *simulation=qobject_cast<SimulationPageState*>(imports.simulation());auto *automatic=simulation->automaticState();
        auto *backend=qobject_cast<BackendVerificationState*>(simulation->backend());QTRY_VERIFY(automatic->canStart());
        WorkflowState workflow;workflow.setNavigation(imports.workflowNavigation());workflow.setCurrentPage(3);
        QQmlApplicationEngine qml;qml.setInitialProperties({{"imports",QVariant::fromValue(&imports)},{"workflow",QVariant::fromValue(&workflow)}});
        qml.load(QUrl("qrc:/qml/workflowshell.qml"));QVERIFY(!qml.rootObjects().isEmpty());
        auto *window=qobject_cast<QQuickWindow*>(qml.rootObjects().first());QVERIFY(window);
        auto *status=find(window->contentItem(),"lbl_simulation_status");QVERIFY(status);
        auto *logImport=find(window->contentItem(),"btn_backend_import");QVERIFY(logImport);
        automatic->start(1000);QTRY_COMPARE(transport.updates,1);QVERIFY(automatic->running());
        PointMatchSoeSample sample;sample.channel=0;sample.ioa=3;sample.cause=3;sample.typeId=1;sample.receivedTime=QDateTime::currentDateTimeUtc();
        emit transport.soeSampleReceived(sample);QTRY_VERIFY(backend->persistenceFailed());
        QVERIFY2(backend->message().contains("evidence disk failure"),qPrintable(backend->message()));
        QTRY_VERIFY(status->property("text").toString().contains("evidence disk failure"));
        QVERIFY(status->property("details").toString().contains("evidence disk failure"));
        QVERIFY(!logImport->isEnabled());
        QVERIFY(automatic->running());const int runId=backend->snapshot().runId;
        QVERIFY(query.exec("DROP TRIGGER reject_capture"));backend->retryCaptureSave();
        QTRY_COMPARE(fixture.scalar("SELECT COUNT(*) FROM backend_master_yx_event").toInt(),1);
        QCOMPARE(backend->snapshot().state,QString("RUNNING"));
        QCOMPARE(fixture.scalar("SELECT state FROM backend_verify_run WHERE id="+QString::number(runId)).toString(),QString("RUNNING"));
        QVERIFY(automatic->running());QVERIFY(imports.pointMatchBusy());
        emit transport.updateFinished(transport.requests.first(),PointMatchTransport::UpdateResult::Cancelled);
        QTRY_VERIFY(!automatic->busy());QTRY_VERIFY(!backend->executing());
        QVERIFY(!automatic->saveFailed());QVERIFY(!backend->persistenceFailed());QCOMPARE(transport.updates,1);
        const auto saved=BackendVerificationRepository::read(fixture.directory.path(),runId);
        QVERIFY2(saved.error.isEmpty(),qPrintable(saved.error));QCOMPARE(saved.state,QString("INTERRUPTED"));
        int cycles=0;for(const auto &event:saved.lifecycle)if(event.action=="AUTO_RESULT"){
            const auto result=QJsonDocument::fromJson(event.reason.toUtf8()).object();
            if(result.value("stage").toString()=="CYCLE")++cycles;
        }
        QCOMPARE(cycles,3);QCOMPARE(saved.master.size(),1);
        const auto reason=fixture.scalar("SELECT finish_reason FROM backend_verify_run WHERE id="+QString::number(runId)).toString();
        QVERIFY2(reason.contains("evidence disk failure"),qPrintable(reason));
        QVERIFY(!reason.contains(QStringLiteral("操作员中断")));
        QLockFile lock(QDir(fixture.directory.path()).filePath(".qmlimport.lock"));lock.setStaleLockTime(0);
        QVERIFY(lock.tryLock(0));lock.unlock();
    }
    void resultFailureRetainsSqlCauseAcrossRetry(){
        ProjectFixture fixture;QVERIFY(configure(fixture));AutoTransport transport;
        bind(transport,StationRemoteCheckRepository::read(fixture.directory.path()));
        QSqlQuery query(fixture.db);QVERIFY(query.exec("CREATE TRIGGER reject_result BEFORE INSERT ON backend_lifecycle_event WHEN NEW.action='AUTO_RESULT' BEGIN SELECT RAISE(ABORT,'result disk failure'); END"));
        ImportPageState imports(nullptr,nullptr,nullptr,nullptr,&transport);imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        auto *simulation=qobject_cast<SimulationPageState*>(imports.simulation());auto *automatic=simulation->automaticState();
        auto *backend=qobject_cast<BackendVerificationState*>(simulation->backend());QTRY_VERIFY(automatic->canStart());
        automatic->start(40);QTRY_VERIFY(automatic->saveFailed());
        QVERIFY2(automatic->message().contains("result disk failure"),qPrintable(automatic->message()));
        const int runId=backend->snapshot().runId;const int sent=transport.updates;
        QVERIFY(query.exec("DROP TRIGGER reject_result"));automatic->retrySave();
        QTRY_VERIFY(!automatic->busy());QTRY_VERIFY(!backend->executing());QVERIFY(!automatic->saveFailed());
        QCOMPARE(transport.updates,sent);QCOMPARE(backend->snapshot().state,QString("INTERRUPTED"));
        const auto reason=fixture.scalar("SELECT finish_reason FROM backend_verify_run WHERE id="+QString::number(runId)).toString();
        QVERIFY2(reason.contains("result disk failure"),qPrintable(reason));
        QVERIFY(!reason.contains(QStringLiteral("操作员中断")));
    }
    void transientWriteLockDoesNotInterruptAutomaticCapture(){
        ProjectFixture fixture;QVERIFY(configure(fixture));AutoTransport transport;transport.ack=false;
        bind(transport,StationRemoteCheckRepository::read(fixture.directory.path()));
        ImportPageState imports(nullptr,nullptr,nullptr,nullptr,&transport);imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        auto *simulation=qobject_cast<SimulationPageState*>(imports.simulation());auto *automatic=simulation->automaticState();
        auto *backend=qobject_cast<BackendVerificationState*>(simulation->backend());QTRY_VERIFY(automatic->canStart());
        automatic->start(40);QTRY_COMPARE(transport.updates,1);
        QSqlQuery lock(fixture.db);QVERIFY(lock.exec("BEGIN IMMEDIATE"));
        PointMatchSoeSample sample;sample.channel=0;sample.ioa=transport.addresses.value(transport.sentReferences.first());
        sample.cause=3;sample.typeId=1;sample.quality=0x40;sample.receivedTime=QDateTime::currentDateTimeUtc();
        backend->acceptAutomaticSample(sample,QStringLiteral("INIT"));
        transport.ack=true;
        emit transport.updateFinished(transport.requests.first(),PointMatchTransport::UpdateResult::Updated);
        QTest::qWait(1400);
        QVERIFY(!automatic->saveFailed());QVERIFY(!backend->persistenceFailed());
        QVERIFY(lock.exec("ROLLBACK"));
        QTRY_COMPARE_WITH_TIMEOUT(fixture.scalar("SELECT COUNT(*) FROM backend_master_yx_event WHERE quality=64 AND ioa="+QString::number(sample.ioa)).toInt(),1,10000);
        QTRY_VERIFY_WITH_TIMEOUT(fixture.scalar("SELECT COUNT(*) FROM backend_lifecycle_event WHERE action='AUTO_RESULT' AND json_extract(reason,'$.stage')='INIT'").toInt()>=1,10000);
        QTRY_VERIFY_WITH_TIMEOUT(transport.updates>1,10000);
        QVERIFY(!automatic->saveFailed());QVERIFY(!backend->persistenceFailed());
        automatic->stop();QTRY_VERIFY_WITH_TIMEOUT(!automatic->busy(),10000);
    }
    void persistentWriteLockPreservesResultsForRetry(){
        ProjectFixture fixture;QVERIFY(configure(fixture));AutoTransport transport;transport.ack=false;
        bind(transport,StationRemoteCheckRepository::read(fixture.directory.path()));
        ImportPageState imports(nullptr,nullptr,nullptr,nullptr,&transport);imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        auto *simulation=qobject_cast<SimulationPageState*>(imports.simulation());auto *automatic=simulation->automaticState();
        auto *backend=qobject_cast<BackendVerificationState*>(simulation->backend());QTRY_VERIFY(automatic->canStart());
        automatic->start(40);QTRY_COMPARE(transport.updates,1);
        QSqlQuery lock(fixture.db);QVERIFY(lock.exec("BEGIN IMMEDIATE"));
        emit transport.updateFinished(transport.requests.first(),PointMatchTransport::UpdateResult::Updated);
        QTRY_VERIFY_WITH_TIMEOUT(automatic->saveFailed(),8000);
        QVERIFY(automatic->message().contains(QStringLiteral("database is locked")));
        QVERIFY(imports.pointMatchBusy());
        QVERIFY(lock.exec("ROLLBACK"));
        const int sent=transport.updates;automatic->retrySave();
        QTRY_VERIFY_WITH_TIMEOUT(!automatic->busy(),10000);QTRY_VERIFY(!backend->executing());
        QCOMPARE(transport.updates,sent);QCOMPARE(backend->snapshot().state,QStringLiteral("INTERRUPTED"));
        QVERIFY(fixture.scalar("SELECT COUNT(*) FROM backend_lifecycle_event WHERE action='AUTO_RESULT' AND json_extract(reason,'$.stage')='INIT'").toInt()>=1);
    }
    void closeDuringAutomaticCapture_data(){
        QTest::addColumn<QString>("failure");
        QTest::newRow("normal")<<QString();
        QTest::newRow("in-flight")<<QStringLiteral("in-flight");
        QTest::newRow("result-save")<<QStringLiteral("result");
        QTest::newRow("result-save-during-exit")<<QStringLiteral("result-during-exit");
        QTest::newRow("capture-save")<<QStringLiteral("capture");
    }
    void closeDuringAutomaticCapture(){
        QFETCH(QString,failure);
        ProjectFixture fixture;QVERIFY(configure(fixture));AutoTransport transport;
        transport.ack=failure!="capture" && failure!="result-during-exit" && failure!="in-flight";
        transport.delayCancel=failure=="in-flight";
        bind(transport,StationRemoteCheckRepository::read(fixture.directory.path()));
        QSqlQuery query(fixture.db);
        if(failure=="result")QVERIFY(query.exec("CREATE TRIGGER reject_exit_save BEFORE INSERT ON backend_lifecycle_event WHEN NEW.action='AUTO_RESULT' BEGIN SELECT RAISE(ABORT,'result disk failure'); END"));
        if(failure=="capture")QVERIFY(query.exec("CREATE TRIGGER reject_exit_save BEFORE INSERT ON backend_master_yx_event BEGIN SELECT RAISE(ABORT,'capture disk failure'); END"));
        ImportPageState imports(nullptr,nullptr,nullptr,nullptr,&transport);imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        auto *simulation=qobject_cast<SimulationPageState*>(imports.simulation());auto *automatic=simulation->automaticState();
        auto *backend=qobject_cast<BackendVerificationState*>(simulation->backend());QTRY_VERIFY(automatic->canStart());
        WorkflowState workflow;workflow.setNavigation(imports.workflowNavigation());workflow.setCurrentPage(3);
        QQmlApplicationEngine qml;qml.setInitialProperties({{"imports",QVariant::fromValue(&imports)},{"workflow",QVariant::fromValue(&workflow)}});
        qml.load(QUrl("qrc:/qml/workflowshell.qml"));QVERIFY(!qml.rootObjects().isEmpty());
        auto *window=qobject_cast<QQuickWindow*>(qml.rootObjects().first());QVERIFY(window);
        automatic->start(1000);QTRY_VERIFY(simulation->running());
        if(failure=="result")QTRY_VERIFY(automatic->saveFailed());
        if(failure=="capture"){
            QTRY_COMPARE(transport.updates,1);
            PointMatchSoeSample sample;sample.channel=0;sample.ioa=transport.addresses.value(transport.sentReferences.first());
            sample.cause=3;sample.typeId=1;sample.receivedTime=QDateTime::currentDateTimeUtc();
            emit transport.soeSampleReceived(sample);QTRY_VERIFY(backend->persistenceFailed());
            QTRY_VERIFY(!simulation->running());
            QVERIFY(simulation->busy());
        }
        if(failure=="result-during-exit"){
            QTRY_COMPARE(transport.updates,1);
            QVERIFY(query.exec("CREATE TRIGGER reject_exit_save BEFORE INSERT ON backend_lifecycle_event WHEN NEW.action='AUTO_RESULT' BEGIN SELECT RAISE(ABORT,'result disk failure'); END"));
        }
        if(failure=="in-flight")QTRY_COMPARE(transport.updates,1);
        QVERIFY(!window->close());
        auto *confirmation=window->findChild<QObject*>("dlg_exit_point_match");QVERIFY(confirmation);
        QTRY_VERIFY(confirmation->property("visible").toBool());QVERIFY(QMetaObject::invokeMethod(confirmation,"accept"));
        if(failure=="in-flight"){
            QVERIFY(window->isVisible());QVERIFY(automatic->running());
            emit transport.updateFinished(transport.requests.first(),PointMatchTransport::UpdateResult::Cancelled);
        } else if(!failure.isEmpty()){
            auto *failed=window->findChild<QObject*>("dlg_exit_save_failed");QVERIFY(failed);
            QTRY_VERIFY(failed->property("visible").toBool());QVERIFY(window->isVisible());
            QVERIFY(QMetaObject::invokeMethod(failed,"reject"));
            QTRY_VERIFY(!failed->property("visible").toBool());QVERIFY(!window->property("exitAfterPointMatch").toBool());
            QVERIFY(!window->close());QTRY_VERIFY(confirmation->property("visible").toBool());
            QVERIFY(QMetaObject::invokeMethod(confirmation,"accept"));QTRY_VERIFY(failed->property("visible").toBool());
            QVERIFY(query.exec("DROP TRIGGER reject_exit_save"));QVERIFY(QMetaObject::invokeMethod(failed,"accept"));
        }
        QTRY_VERIFY_WITH_TIMEOUT(!window->isVisible(),10000);
        QCOMPARE(backend->snapshot().state,QStringLiteral("INTERRUPTED"));
    }
};
QTEST_MAIN(StationAutoPersistenceTest)
#include "stationautopersistencetest.moc"
