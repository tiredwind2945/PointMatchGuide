#include "test/projectdata/qmlimportfixture.h"
#include "pointmatch/stationremotecheck/core/stationautoyx.h"
#include "pointmatch/stationremotecheck/core/backendverifier.h"
#include "pointmatch/stationremotecheck/store/stationautorepository.h"
#include "pointmatch/stationremotecheck/store/backendverificationrepository.h"
#include "pointmatch/report/pointmatchreportreader.h"
#include "ui/qml/states/importpagestate.h"
#include "ui/qml/states/simulationpagestate.h"
#include "ui/qml/states/stationremoteautostate.h"
#include "ui/qml/states/backendverificationstate.h"
#include "ui/qml/states/workflowstate.h"
#include "ui/qml/states/reportpagestate.h"
#include "report/reportexcelwriter.h"
#include "report/reportpdfwriter.h"
#include "store/configuration/pointmatchconfigstore.h"
#include "store/configuration/channelconfigstore.h"
#include <QStandardPaths>
#include <QQuickStyle>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QQuickItem>
#include <QSignalSpy>
#include <QAbstractItemModelTester>

class AutoTransport final : public PointMatchTransport {
public:
    bool online=true,feedback=true,ack=true;
    QString failReference;
    QHash<QString,int> addresses;
    QHash<QString,bool> values;
    QVector<QDateTime> sends;
    QVector<quint64> requests;
    QVector<PointMatchSoeSample> samples;
    int updates=0;
    bool is104Connected()const override{return online;}
    int commonAddress()const override{return 1;}
    bool is61850ServerRunning()const override{return online;}
    int clientCount()const override{return 2;}
    bool hasRequiredReportReceivers()const override{return online;}
    bool is61850PointReady(const QString &,int)const override{return online;}
    bool readYXValue(const QString &ref,bool &value)const override{value=values.value(ref);return online;}
    bool simulateYX(const QString &,bool,quint8,const QDateTime &)override{return false;}
    bool simulateYC(const QString &,double,quint8,const QDateTime &)override{return false;}
    bool sendRemoteControl(int,bool)override{return false;}
    bool sendSetpoint(int,double)override{return false;}
    quint64 requestUpdate(const QString &ref,int,const QVariant &value,const QDateTime &time,quint8)override{
        const auto id=quint64(++updates);requests.append(id);sends.append(QDateTime::currentDateTimeUtc());
        if(ack)QTimer::singleShot(0,this,[this,id,ref,value,time]{
            const bool success=ref!=failReference;
            if(success)values[ref]=value.toBool();
            emit updateFinished(id,success?UpdateResult::Updated:UpdateResult::Rejected);
            if(success && feedback){PointMatchSoeSample sample;sample.channel=0;sample.ioa=addresses.value(ref);
                sample.value=value.toBool();sample.sourceTime=time;sample.receivedTime=QDateTime::currentDateTimeUtc();
                sample.typeId=30;sample.cause=3;sample.hasFullTimestamp=true;samples.append(sample);emit soeSampleReceived(sample);}
        });
        return id;
    }
    void cancelUpdate(quint64 id)override{QTimer::singleShot(0,this,[this,id]{emit updateFinished(id,UpdateResult::Cancelled);});}
};
class StationRemoteAutoTest final : public QObject {
    Q_OBJECT
    static PointMappingRecord point(int id){PointMappingRecord p;p.id=id;p.masterPointId=id;p.masterPointNo=id;
        p.masterPointName=QString("主站信号%1").arg(id);p.masterPointType=1;p.masterIoa=id;
        p.rcdPointId=id;p.rcdPointNo=id;p.rcdPointType=1;p.scdPointId=id;p.scdPointType=1;
        p.scdReference=QString("IED/Ind%1").arg(id);return p;}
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
        for(const auto &p:snapshot.masterRows)if(p.scdPointId>0)transport.addresses[p.scdReference]=p.masterIoa;
    }
    static QQuickItem *find(QQuickItem *root,const QString &name){if(root->objectName()==name)return root;
        for(auto *child:root->childItems())if(auto *found=find(child,name))return found;return nullptr;}
private slots:
    void initTestCase(){QStandardPaths::setTestModeEnabled(true);QQuickStyle::setStyle("Basic");}
    void prepareKeepsMasterRowsAndRejectsAmbiguity(){
        AutoTransport transport;auto first=point(1),inverted=point(2),missing=point(3);inverted.rcdNegative=1;missing.scdPointId=0;
        transport.values[first.scdReference]=true;
        auto prepared=StationAutoYx::prepare({first,inverted,missing},&transport);
        QCOMPARE(prepared.size(),3);QVERIFY(!prepared[0].input);QVERIFY(!prepared[0].expected);
        QVERIFY(prepared[1].input);QVERIFY(!prepared[1].expected);QVERIFY(!prepared[2].error.isEmpty());
        first.masterIoa=2;prepared=StationAutoYx::prepare({first,inverted},&transport);
        QVERIFY(!prepared[0].error.isEmpty());QVERIFY(!prepared[1].error.isEmpty());
        first=point(1);inverted=point(2);inverted.scdReference=first.scdReference;
        prepared=StationAutoYx::prepare({first,inverted},&transport);QVERIFY(!prepared[0].error.isEmpty());QVERIFY(!prepared[1].error.isEmpty());
    }
    void otherModesCannotDispatchStationAutomaticTasks(){
        ProjectFixture fixture;QVERIFY(configure(fixture));QSqlQuery query(fixture.db);
        QVERIFY(query.exec("UPDATE project SET point_match_mode='master_station_simulation'"));
        AutoTransport transport;ImportPageState imports(nullptr,nullptr,nullptr,nullptr,&transport);
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));QTRY_VERIFY(imports.hasProject());
        auto *automatic=qobject_cast<SimulationPageState*>(imports.simulation())->automaticState();
        QVERIFY(!automatic->canStart());automatic->start(10);QCOMPARE(transport.updates,0);QVERIFY(!automatic->busy());
    }
    void cadenceDoesNotWaitFor104AndNeverRetries(){
        AutoTransport transport;transport.feedback=false;auto one=point(1),two=point(2);
        StationAutoYx engine(&transport);QSignalSpy results(&engine,&StationAutoYx::resultReady),finished(&engine,&StationAutoYx::finished);
        QVERIFY(engine.start(StationAutoYx::prepare({one,two},&transport),{0},200,500));
        QTRY_COMPARE(transport.updates,2);QVERIFY(engine.active());
        QVERIFY(transport.sends[0].msecsTo(transport.sends[1])>=195);
        QTRY_COMPARE(finished.size(),1);QCOMPARE(transport.updates,2);QCOMPARE(results.size(),2);
        for(const auto &arguments:results)QCOMPARE(qvariant_cast<StationAutoYxResult>(arguments[0]).status,QString("TIMEOUT"));
    }
    void pauseResumeDoesNotResendAndStopSettlesRequest(){
        AutoTransport transport;transport.addresses={{point(1).scdReference,1},{point(2).scdReference,2}};
        StationAutoYx engine(&transport);QSignalSpy finished(&engine,&StationAutoYx::finished);
        QVERIFY(engine.start(StationAutoYx::prepare({point(1),point(2)},&transport),{0},40,500));
        QTRY_COMPARE(transport.updates,1);engine.pause();QTest::qWait(100);QCOMPARE(transport.updates,1);
        engine.resume();QTRY_COMPARE(finished.size(),1);QCOMPARE(transport.updates,2);
        transport.ack=false;QSignalSpy results(&engine,&StationAutoYx::resultReady);
        QVERIFY(engine.start(StationAutoYx::prepare({point(1)},&transport),{0},10,500));
        QTRY_COMPARE(transport.updates,3);engine.stop();QVERIFY(engine.active());QTRY_VERIFY(!engine.active());
        QCOMPARE(transport.updates,3);QVERIFY(!results.isEmpty());
    }
    void rejectedUpdatesAndInvalidInput(){
        AutoTransport transport;transport.failReference=point(1).scdReference;
        StationAutoYx engine(&transport);QSignalSpy results(&engine,&StationAutoYx::resultReady);
        QVERIFY(!engine.start({}, {0},200,100));QVERIFY(!engine.start(StationAutoYx::prepare({point(1)},&transport),{0},0,100));
        QVERIFY(engine.start(StationAutoYx::prepare({point(1)},&transport),{0},10,100));
        QTRY_VERIFY(!engine.active());QCOMPARE(transport.updates,1);QCOMPARE(results.size(),1);
        QCOMPARE(qvariant_cast<StationAutoYxResult>(results[0][0]).status,QString("FAIL"));
    }
    void automaticWorkflowRequiresCurrentLogAndPreservesUnmapped(){
        ProjectFixture fixture;QVERIFY(configure(fixture));const auto snapshot=StationRemoteCheckRepository::read(fixture.directory.path());
        QVERIFY2(snapshot.error.isEmpty(),qPrintable(snapshot.error));QCOMPARE(snapshot.masterRows.size(),3);
        AutoTransport transport;bind(transport,snapshot);QCOMPARE(transport.addresses.size(),2);
        ImportPageState imports(nullptr,nullptr,nullptr,nullptr,&transport);imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        auto *simulation=qobject_cast<SimulationPageState*>(imports.simulation());auto *automatic=simulation->automaticState();
        auto *backend=qobject_cast<BackendVerificationState*>(simulation->backend());
        QTRY_VERIFY(automatic->canStart());QCOMPARE(automatic->table()->rowCount(),3);
        QAbstractItemModelTester tester(automatic->table(),QAbstractItemModelTester::FailureReportingMode::QtTest);
        automatic->filter("99",false);QCOMPARE(automatic->table()->rowCount(),1);
        automatic->start(10);QTRY_VERIFY(backend->canImport());QCOMPARE(transport.updates,2);
        QCOMPARE(automatic->statistics().value("received").toInt(),2);QVERIFY(!automatic->completed());
        QVERIFY(!imports.workflowNavigation()[4].toMap().value("available").toBool());
        const int run=backend->snapshot().runId;
        QString csv="序号,等级,发生时间,厂站,间隔,装置,告警对象,告警动作\n";int sequence=0;
        for(const auto &sample:transport.samples){QString name;
            for(const auto &row:snapshot.masterRows)if(row.masterIoa==int(sample.ioa))name=row.masterPointName;
            csv+=QString("%1,变位,%2,测试站,,装置,%3,%4\n").arg(++sequence).arg(sample.sourceTime.toLocalTime().toString("yyyy-MM-dd HH:mm:ss.zzz"),name,sample.value?"由分到合":"由合到分");}
        backend->importLog(QUrl::fromLocalFile(fixture.write("auto-history.csv",csv.toUtf8())));QTRY_VERIFY(backend->canVerify());
        backend->verify(1,60);QTRY_VERIFY(backend->canExport());QVERIFY(automatic->completed());
        QCOMPARE(automatic->statistics().value("passed").toInt(),2);QCOMPARE(automatic->statistics().value("exceptions").toInt(),1);
        const auto report=PointMatchReportReader::readCommitted(fixture.directory.path());QVERIFY2(report.error.isEmpty(),qPrintable(report.error));
        QCOMPARE(report.data.total,3);QCOMPARE(report.data.pass,2);QCOMPARE(report.data.fail,1);
        QCOMPARE(report.data.rows.size(),3);QCOMPARE(report.data.rows[0].name,QString("主站-信号B"));
        QCOMPARE(report.backendLog.context.sourceKind,QString("STATION_AUTO_YX"));
        QString exportError;const auto excel=fixture.source.filePath("automatic-report.xlsx");
        QVERIFY2(ReportExcelWriter::write(report.data,excel,&exportError),qPrintable(exportError));
        QXlsx::Document workbook(excel);QVERIFY(workbook.load());QVERIFY(workbook.selectSheet("报告总览"));
        QVERIFY(workbook.read(6,2).toString().contains("本轮冻结主站遥信"));
        QVERIFY(!workbook.sheetNames().contains("SOE专项核对"));QVERIFY(workbook.sheetNames().contains("普通日志全过程审计"));
        QVERIFY2(ReportPdfWriter::write(report.data,fixture.source.filePath("automatic-report.pdf"),&exportError),qPrintable(exportError));
        auto *reportState=qobject_cast<ReportPageState*>(imports.report());QTRY_VERIFY(reportState->summary().value("stationAutomatic").toBool());
        QVERIFY(imports.workflowNavigation()[4].toMap().value("available").toBool());
        const auto captures=qEnvironmentVariable("PMG_STATION_AUTO_CAPTURE_DIR");
        if(!captures.isEmpty()){
            automatic->filter("",false);
            WorkflowState workflow;workflow.setNavigation(imports.workflowNavigation());workflow.setCurrentPage(3);
            QQmlApplicationEngine engine;engine.setInitialProperties({{"imports",QVariant::fromValue(&imports)},{"workflow",QVariant::fromValue(&workflow)}});
            engine.load(QUrl("qrc:/qml/workflowshell.qml"));QVERIFY(!engine.rootObjects().isEmpty());
            auto *window=qobject_cast<QQuickWindow*>(engine.rootObjects().first());QVERIFY(window);window->resize(1440,900);QTest::qWait(100);
            QVERIFY(window->grabWindow().save(captures+"/automatic-completed.png"));
            workflow.setCurrentPage(4);QTest::qWait(100);QVERIFY(window->grabWindow().save(captures+"/automatic-report.png"));
        }
        const auto frozen=BackendVerificationRepository::read(fixture.directory.path(),run);
        QCOMPARE(frozen.context.mappings[0].masterPointType,1);QVERIFY(!frozen.lifecycle.isEmpty());
        automatic->start(10);QVERIFY(!automatic->completed());QTRY_VERIFY(backend->snapshot().runId>run);QTRY_VERIFY(backend->canImport());
        QVERIFY(backend->snapshot().sourceFile.isEmpty());QVERIFY(!automatic->completed());QCOMPARE(automatic->statistics().value("passed").toInt(),0);
        QCOMPARE(transport.updates,4);QCOMPARE(BackendVerificationRepository::read(fixture.directory.path(),run).state,QString("VERIFIED"));
    }
    void missingAndDuplicateBackendEventsCannotPass(){
        BackendVerificationSnapshot snapshot;snapshot.context.sourceKind="STATION_AUTO_YX";snapshot.context.channels={0,1};
        snapshot.context.mappings={point(1),point(2)};
        MasterStationYxEvent event;event.ioa=1;event.value=true;event.sourceTime=QDateTime::currentDateTimeUtc();event.receivedTime=event.sourceTime;
        snapshot.master={event};event.channel=1;snapshot.master.append(event);
        HistoryEvent history;history.object=point(1).masterPointName;history.action="由分到合";history.time=event.sourceTime;
        auto results=BackendVerifier::verifyAutomatic(snapshot,{history},1,60);QCOMPARE(results.size(),4);
        int pass=0,missing=0;for(const auto &r:results){pass+=r.status=="PASS";missing+=r.status=="NOT_FOUND";}QCOMPARE(pass,2);QCOMPARE(missing,2);
        results=BackendVerifier::verifyAutomatic(snapshot,{history,history},1,60);
        for(const auto &r:results)QVERIFY(r.status!="PASS");
        history.time=history.time.addSecs(-1);
        results=BackendVerifier::verifyAutomatic(snapshot,{history},1,60);
        for(const auto &r:results)QVERIFY(r.status!="PASS");
    }
    void zero104EventsStillCreatesANewMandatoryLogRun(){
        ProjectFixture fixture;QVERIFY(configure(fixture));AutoTransport transport;transport.feedback=false;
        bind(transport,StationRemoteCheckRepository::read(fixture.directory.path()));
        ImportPageState imports(nullptr,nullptr,nullptr,nullptr,&transport);imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        auto *simulation=qobject_cast<SimulationPageState*>(imports.simulation());auto *automatic=simulation->automaticState();
        auto *backend=qobject_cast<BackendVerificationState*>(simulation->backend());QTRY_VERIFY(automatic->canStart());
        automatic->start(10);QTRY_VERIFY(backend->canImport());QVERIFY(backend->snapshot().runId>0);
        QVERIFY(backend->snapshot().master.isEmpty());QCOMPARE(transport.updates,2);QVERIFY(!automatic->completed());
        const auto time=QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss.zzz");
        const auto csv=QString("序号,等级,发生时间,厂站,间隔,装置,告警对象,告警动作\n1,变位,%1,测试站,,装置,主站-信号A,由分到合\n").arg(time);
        backend->importLog(QUrl::fromLocalFile(fixture.write("no-104.csv",csv.toUtf8())));QTRY_VERIFY(backend->canVerify());
        backend->verify(1,60);QTRY_VERIFY(automatic->completed());QCOMPARE(automatic->statistics().value("passed").toInt(),0);
        QCOMPARE(automatic->statistics().value("exceptions").toInt(),3);
    }
    void failedResultSaveProtectsProjectAndRetryDoesNotSend(){
        ProjectFixture fixture;QVERIFY(configure(fixture));AutoTransport transport;
        bind(transport,StationRemoteCheckRepository::read(fixture.directory.path()));
        QSqlQuery query(fixture.db);QVERIFY(query.exec("CREATE TRIGGER reject_auto_result BEFORE INSERT ON backend_lifecycle_event WHEN NEW.action='AUTO_RESULT' BEGIN SELECT RAISE(ABORT,'test failure'); END"));
        ImportPageState imports(nullptr,nullptr,nullptr,nullptr,&transport);imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        auto *simulation=qobject_cast<SimulationPageState*>(imports.simulation());auto *automatic=simulation->automaticState();
        auto *backend=qobject_cast<BackendVerificationState*>(simulation->backend());QTRY_VERIFY(automatic->canStart());
        automatic->start(40);QTRY_VERIFY(automatic->saveFailed());QVERIFY(imports.pointMatchBusy());QVERIFY(!backend->canImport());
        imports.closeProject();QVERIFY(imports.hasProject());const int sent=transport.updates;
        QVERIFY(query.exec("DROP TRIGGER reject_auto_result"));automatic->retrySave();
        QTRY_VERIFY(!automatic->busy());QTRY_VERIFY(!backend->executing());QCOMPARE(transport.updates,sent);
        QCOMPARE(backend->snapshot().state,QString("INTERRUPTED"));QVERIFY(!automatic->completed());
        const auto saved=BackendVerificationRepository::read(fixture.directory.path(),backend->snapshot().runId);
        bool found=false;for(const auto &event:saved.lifecycle)found|=event.action=="AUTO_RESULT";QVERIFY(found);
    }
    void destructionPersistsUnknownRequestWithoutResending(){
        ProjectFixture fixture;QVERIFY(configure(fixture));AutoTransport transport;transport.ack=false;
        bind(transport,StationRemoteCheckRepository::read(fixture.directory.path()));
        auto imports=std::make_unique<ImportPageState>(nullptr,nullptr,nullptr,nullptr,&transport);
        imports->openProject(QUrl::fromLocalFile(fixture.directory.path()));
        auto *simulation=qobject_cast<SimulationPageState*>(imports->simulation());auto *automatic=simulation->automaticState();
        auto *backend=qobject_cast<BackendVerificationState*>(simulation->backend());QTRY_VERIFY(automatic->canStart());
        automatic->start(10);QTRY_COMPARE(transport.updates,1);const int id=backend->snapshot().runId;
        imports.reset();QCOMPARE(transport.updates,1);
        const auto snapshot=BackendVerificationRepository::read(fixture.directory.path(),id);
        QVERIFY2(snapshot.error.isEmpty(),qPrintable(snapshot.error));QCOMPARE(snapshot.state,QString("INTERRUPTED"));
        const auto rows=StationAutoSummary::rows(snapshot);bool unknown=false;for(const auto &row:rows)unknown|=row.localStatus=="UNKNOWN";QVERIFY(unknown);
    }
    void stopDuringTaskCreationNeverDispatches(){
        ProjectFixture fixture;QVERIFY(configure(fixture));AutoTransport transport;
        bind(transport,StationRemoteCheckRepository::read(fixture.directory.path()));
        ImportPageState imports(nullptr,nullptr,nullptr,nullptr,&transport);imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        auto *simulation=qobject_cast<SimulationPageState*>(imports.simulation());auto *automatic=simulation->automaticState();
        auto *backend=qobject_cast<BackendVerificationState*>(simulation->backend());QTRY_VERIFY(automatic->canStart());
        automatic->start(10);QVERIFY(automatic->busy());automatic->stop();
        QTRY_VERIFY(!automatic->busy());QTRY_VERIFY(!backend->executing());QCOMPARE(transport.updates,0);
        QCOMPARE(backend->snapshot().state,QString("INTERRUPTED"));QVERIFY(!automatic->completed());
    }
    void unifiedQmlAndSmallWindow(){
        ProjectFixture fixture;QVERIFY(configure(fixture));AutoTransport transport;bind(transport,StationRemoteCheckRepository::read(fixture.directory.path()));
        ImportPageState imports(nullptr,nullptr,nullptr,nullptr,&transport);WorkflowState workflow;
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));auto *automatic=qobject_cast<SimulationPageState*>(imports.simulation())->automaticState();
        QTRY_VERIFY(automatic->canStart());workflow.setNavigation(imports.workflowNavigation());workflow.setCurrentPage(3);
        QQmlApplicationEngine engine;QSignalSpy warnings(&engine,&QQmlEngine::warnings);
        engine.setInitialProperties({{"imports",QVariant::fromValue(&imports)},{"workflow",QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml"));QVERIFY(!engine.rootObjects().isEmpty());
        auto *window=qobject_cast<QQuickWindow*>(engine.rootObjects().first());QVERIFY(window);window->resize(1440,900);QTest::qWait(100);
        auto *start=find(window->contentItem(),"btn_simulation_start");QVERIFY(start);QVERIFY(start->isVisible());
        QCOMPARE(start->property("text").toString(),QString("开始自动校核"));
        auto *interval=find(window->contentItem(),"spb_simulation_interval");QVERIFY(interval);QCOMPARE(interval->property("value").toInt(),200);
        QVERIFY(!find(window->contentItem(),"cmb_simulation_strategy"));QVERIFY(!find(window->contentItem(),"tab_simulation_type"));
        QVERIFY(find(window->contentItem(),"btn_backend_import"));QVERIFY(find(window->contentItem(),"btn_backend_verify"));
        QVERIFY(!find(window->contentItem(),"btn_simulation_backend")->isVisible());
        auto *table=find(window->contentItem(),"tbv_simulation_points");QVERIFY(table);QVERIFY(table->height()>100);
        const auto directory=qEnvironmentVariable("PMG_STATION_AUTO_CAPTURE_DIR");
        if(!directory.isEmpty())QVERIFY(window->grabWindow().save(directory+"/automatic.png"));
        window->resize(820,600);QTest::qWait(100);QVERIFY(table->height()>100);
        auto *viewport=find(window->contentItem(),"scv_station_automatic");QVERIFY(viewport);
        auto *flickable=viewport->property("contentItem").value<QQuickItem*>();QVERIFY(flickable);
        QVERIFY(flickable->property("contentHeight").toReal()>flickable->height());
        QVERIFY(flickable->setProperty("contentY",flickable->property("contentHeight").toReal()-flickable->height()));QTest::qWait(50);
        QVERIFY(table->mapToScene(QPointF(0,table->height())).y()<=window->height());
        if(!directory.isEmpty())QVERIFY(window->grabWindow().save(directory+"/automatic-small.png"));
        QCOMPARE(warnings.size(),0);
    }
};
QTEST_MAIN(StationRemoteAutoTest)
#include "stationremoteautotest.moc"
