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
#include <QQmlComponent>
#include <QQmlContext>
#include <QQuickWindow>
#include <QQuickItem>
#include <QSignalSpy>
#include <QAbstractItemModelTester>
#include <QClipboard>
#include <QStyleHints>
#include <limits>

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
    static QString historyCsv(const StationRemoteCheckSnapshot &snapshot,const QVector<PointMatchSoeSample> &samples){
        QString csv="序号,等级,发生时间,厂站,间隔,装置,告警对象,告警动作\n";int sequence=0;
        for(const auto &sample:samples){QString name;
            for(const auto &point:snapshot.masterRows)if(point.masterIoa==int(sample.ioa))name=point.masterPointName;
            csv+=QString("%1,变位,%2,测试站,,装置,%3,%4\n").arg(++sequence)
                .arg(sample.sourceTime.toLocalTime().toString("yyyy-MM-dd HH:mm:ss.zzz"),name,sample.value?"由分到合":"由合到分");}
        return csv;
    }
    static QQuickItem *find(QQuickItem *root,const QString &name){if(root->objectName()==name)return root;
        for(auto *child:root->childItems())if(auto *found=find(child,name))return found;return nullptr;}
    static QQuickItem *cell(QQuickItem *table,int column,int row=0){
        QQuickItem *item=nullptr;
        QMetaObject::invokeMethod(table,"itemAtCell",Q_RETURN_ARG(QQuickItem*,item),Q_ARG(QPoint,QPoint(column,row)));
        return item;
    }
private slots:
    void initTestCase(){QStandardPaths::setTestModeEnabled(true);QQuickStyle::setStyle("Basic");}
    void searchMatchesNamesAndReferencesOnly(){
        StationAutoModel model;StationAutoFilter filter;filter.setSourceModel(&model);
        StationAutoRow first;first.mapping=point(1);first.mapping.masterPointNo=101010;first.mapping.rcdPointNo=202020;first.mapping.masterIoa=303030;
        first.mapping.masterPointName="一号开关";first.mapping.rcdPointName="控制回路告警";
        first.mapping.rcdReference="RCD/GGIO.IndA.stVal";first.mapping.scdReference="IED/GGIO.IndB.stVal";
        first.status="FAIL";first.reason="漏收404040";
        StationAutoRow second;second.mapping=point(2);second.mapping.masterPointName="信号556677";
        second.mapping.scdReference="IED/GGIO.Ind998877.stVal";second.status="PASS";
        model.load({first,second,StationAutoRow{}});
        for(const auto &sample:QVector<QPair<QString,int>>{{"",3},{"  ",3},{"一号开关",1},{"控制回路",1},
            {"  rcd/ggio.inda  ",1},{"ied/ggio.indb",1},{"101010",0},{"202020",0},{"303030",0},{"404040",0},
            {"556677",1},{"998877",1},{"不存在的点名",0}}){
            filter.filter(sample.first,false);QCOMPARE(filter.rowCount(),sample.second);
        }
        filter.filter("一号",true);QCOMPARE(filter.rowCount(),1);
        filter.filter("556677",true);QCOMPARE(filter.rowCount(),0);
        filter.filter("",true);QCOMPARE(filter.rowCount(),1);
        QCOMPARE(model.statistics().value("total").toInt(),3);QCOMPARE(model.statistics().value("passed").toInt(),1);
        model.load({});filter.filter("",false);QCOMPARE(filter.rowCount(),0);
        filter.setSourceModel(nullptr);filter.filter("一号",false);QCOMPARE(filter.rowCount(),0);
    }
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
        automatic->filter("未关联主站点",false);QCOMPARE(automatic->table()->rowCount(),1);
        automatic->start(10);QTRY_VERIFY(backend->canImport());QCOMPARE(transport.updates,2);
        QVERIFY(automatic->logPromptPending());QVERIFY(automatic->needsLogVerification());
        automatic->dismissLogPrompt();automatic->filter("",false);QVERIFY(!automatic->logPromptPending());
        QCOMPARE(automatic->statistics().value("received").toInt(),2);QVERIFY(!automatic->completed());
        QVERIFY(!imports.workflowNavigation()[4].toMap().value("available").toBool());
        const int run=backend->snapshot().runId;
        const auto csv=historyCsv(snapshot,transport.samples);
        backend->importAndVerifyLog(QUrl::fromLocalFile(fixture.write("auto-history.csv",csv.toUtf8())));QTRY_VERIFY(backend->canExport());QVERIFY(automatic->completed());
        QVERIFY(!automatic->needsLogVerification());QVERIFY(!automatic->logPromptPending());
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
    void clearDisplayPreservesEvidenceAndFilters(){
        ProjectFixture fixture;QVERIFY(configure(fixture));const auto snapshot=StationRemoteCheckRepository::read(fixture.directory.path());
        AutoTransport transport;bind(transport,snapshot);ImportPageState imports(nullptr,nullptr,nullptr,nullptr,&transport);
        auto *simulation=qobject_cast<SimulationPageState*>(imports.simulation());auto *automatic=simulation->automaticState();
        auto *backend=qobject_cast<BackendVerificationState*>(simulation->backend());
        automatic->clear();QCOMPARE(automatic->table()->rowCount(),0);
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));QTRY_VERIFY(automatic->canStart());
        QAbstractItemModelTester tester(automatic->table(),QAbstractItemModelTester::FailureReportingMode::QtTest);
        automatic->filter("未关联主站点",false);automatic->start(10);QVERIFY(automatic->busy());
        QSignalSpy resets(automatic->table(),&QAbstractItemModel::modelReset);
        automatic->clear();QCOMPARE(resets.size(),0);
        QTRY_VERIFY(backend->canImport());QCOMPARE(transport.updates,2);
        QCOMPARE(automatic->statistics().value("received").toInt(),2);
        const int run=backend->snapshot().runId;
        const auto captured=BackendVerificationRepository::read(fixture.directory.path(),run);
        automatic->clear();QCOMPARE(automatic->table()->rowCount(),1);
        QCOMPARE(automatic->table()->data(automatic->table()->index(0,0)).toInt(),99);
        QCOMPARE(automatic->statistics().value("received").toInt(),0);QCOMPARE(automatic->statistics().value("total").toInt(),3);
        QVERIFY(automatic->needsLogVerification());QVERIFY(!automatic->completed());
        backend->filter(0,"",false);QCOMPARE(automatic->statistics().value("received").toInt(),0);
        const auto retained=BackendVerificationRepository::read(fixture.directory.path(),run);
        QCOMPARE(retained.lifecycle.size(),captured.lifecycle.size());QCOMPARE(retained.master.size(),captured.master.size());
        automatic->filter("主站",true);QVERIFY(automatic->problemsOnly());QCOMPARE(automatic->table()->rowCount(),0);
        const auto csv=historyCsv(snapshot,transport.samples);
        backend->importAndVerifyLog(QUrl::fromLocalFile(fixture.write("clear-history.csv",csv.toUtf8())));QTRY_VERIFY(automatic->completed());
        QCOMPARE(automatic->table()->rowCount(),1);QVERIFY(automatic->problemsOnly());
        QCOMPARE(automatic->statistics().value("received").toInt(),2);QCOMPARE(automatic->statistics().value("passed").toInt(),2);
        QTRY_VERIFY(imports.workflowNavigation()[4].toMap().value("available").toBool());
        const int revision=backend->snapshot().checkRevisionId;
        automatic->clear();automatic->clear();QCOMPARE(automatic->table()->rowCount(),0);
        QVERIFY(automatic->completed());QVERIFY(imports.workflowNavigation()[4].toMap().value("available").toBool());
        QCOMPARE(backend->snapshot().checkRevisionId,revision);QCOMPARE(automatic->statistics().value("passed").toInt(),0);
        const auto report=PointMatchReportReader::readCommitted(fixture.directory.path());QVERIFY2(report.error.isEmpty(),qPrintable(report.error));
        QCOMPARE(report.data.total,3);QCOMPARE(report.data.pass,2);QCOMPARE(report.data.fail,1);
        automatic->filter("未关联主站点",false);QCOMPARE(automatic->table()->rowCount(),1);
        QVERIFY(automatic->table()->data(automatic->table()->index(0,4)).toString().isEmpty());
        QVERIFY(automatic->table()->data(automatic->table()->index(0,6)).toString().isEmpty());
        QCOMPARE(automatic->table()->data(automatic->table()->index(0,7)).toString(),QString("未执行"));
        automatic->showDetails(0);QVERIFY(automatic->detail().contains("显示已清空"));
        backend->filter(0,"",false);QCOMPARE(automatic->statistics().value("passed").toInt(),0);
        backend->verify(1,60);QVERIFY(backend->executing());automatic->clear();QTRY_VERIFY(backend->canExport());
        QVERIFY(backend->snapshot().checkRevisionId!=revision);QCOMPARE(automatic->statistics().value("passed").toInt(),2);
        QCOMPARE(automatic->table()->rowCount(),1);
        automatic->clear();automatic->start(10);QTRY_VERIFY(backend->snapshot().runId>run);QTRY_VERIFY(backend->canImport());
        QCOMPARE(transport.updates,4);QCOMPARE(automatic->statistics().value("received").toInt(),2);
        automatic->clear();imports.closeProject();QTRY_VERIFY(!automatic->ready());
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));QTRY_VERIFY(automatic->needsLogVerification());
        QCOMPARE(automatic->statistics().value("received").toInt(),2);
    }
    void intervalSettingsPersistAndRemainFrozenDuringExecution(){
        ProjectFixture fixture;QVERIFY(configure(fixture));AutoTransport transport;transport.ack=false;
        bind(transport,StationRemoteCheckRepository::read(fixture.directory.path()));
        ImportPageState imports(nullptr,nullptr,nullptr,nullptr,&transport);imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        auto *automatic=qobject_cast<SimulationPageState*>(imports.simulation())->automaticState();
        auto *backend=qobject_cast<BackendVerificationState*>(qobject_cast<SimulationPageState*>(imports.simulation())->backend());
        QTRY_VERIFY(automatic->canConfigure());QCOMPARE(automatic->intervalMs(),200);
        automatic->saveInterval(9);QVERIFY(!automatic->busy());QCOMPARE(automatic->intervalMs(),200);
        automatic->saveInterval(350);QVERIFY(automatic->busy());imports.closeProject();QVERIFY(imports.hasProject());
        QTRY_VERIFY(!automatic->busy());QCOMPARE(automatic->intervalMs(),350);
        auto saved=StationRemoteCheckRepository::read(fixture.directory.path());QCOMPARE(saved.parameters.sendIntervalMs,350);QCOMPARE(saved.parameters.timeoutMs,500);
        QLockFile lock(fixture.directory.filePath(".qmlimport.lock"));lock.setStaleLockTime(0);QVERIFY(lock.tryLock());
        automatic->saveInterval(400);QTRY_VERIFY(!automatic->busy());QCOMPARE(automatic->intervalMs(),350);lock.unlock();
        QSqlQuery query(fixture.db);QVERIFY(query.exec("CREATE TRIGGER reject_auto_settings BEFORE INSERT ON point_match_config BEGIN SELECT RAISE(ABORT,'settings failure'); END"));
        automatic->saveInterval(450);QTRY_VERIFY(!automatic->busy());QCOMPARE(automatic->intervalMs(),350);
        QVERIFY(query.exec("DROP TRIGGER reject_auto_settings"));
        automatic->start();QTRY_COMPARE(transport.updates,1);QVERIFY(!automatic->canConfigure());
        automatic->saveInterval(700);QCOMPARE(automatic->intervalMs(),350);
        QCOMPARE(backend->snapshot().context.basis.value("intervalMs").toInt(),350);
        automatic->stop();QTRY_VERIFY(!automatic->busy());QTRY_VERIFY(!backend->executing());
        imports.closeProject();QTRY_VERIFY(!imports.hasProject());imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        QTRY_VERIFY(automatic->ready());QCOMPARE(automatic->intervalMs(),350);
        QVERIFY(!automatic->logPromptPending());
    }
    void combinedImportFailureCannotKeepOldVerifiedConclusion(){
        ProjectFixture fixture;QVERIFY(configure(fixture));const auto snapshot=StationRemoteCheckRepository::read(fixture.directory.path());
        AutoTransport transport;bind(transport,snapshot);
        ImportPageState imports(nullptr,nullptr,nullptr,nullptr,&transport);imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        auto *simulation=qobject_cast<SimulationPageState*>(imports.simulation());auto *automatic=simulation->automaticState();
        auto *backend=qobject_cast<BackendVerificationState*>(simulation->backend());QTRY_VERIFY(automatic->canStart());
        automatic->start(10);QTRY_VERIFY(backend->canImport());
        const auto file=QUrl::fromLocalFile(fixture.write("combined.csv",historyCsv(snapshot,transport.samples).toUtf8()));
        backend->importAndVerifyLog(file);QTRY_VERIFY(automatic->completed());const int revision=backend->snapshot().historyRevisionId;
        backend->importAndVerifyLog(file,std::numeric_limits<double>::quiet_NaN(),60);QTRY_VERIFY(!backend->busy());
        QCOMPARE(backend->snapshot().historyRevisionId,revision);QVERIFY(automatic->completed());
        backend->importAndVerifyLog(QUrl::fromLocalFile(fixture.source.filePath("missing.csv")));QTRY_VERIFY(!backend->busy());
        QCOMPARE(backend->snapshot().historyRevisionId,revision);QVERIFY(automatic->completed());
        QSqlQuery query(fixture.db);QVERIFY(query.exec("CREATE TRIGGER reject_auto_check BEFORE INSERT ON backend_check_revision BEGIN SELECT RAISE(ABORT,'check failure'); END"));
        backend->importAndVerifyLog(file);QTRY_VERIFY(!backend->busy());
        QVERIFY(backend->snapshot().historyRevisionId>revision);QCOMPARE(backend->snapshot().state,QString("CAPTURED"));
        QVERIFY(!automatic->completed());QVERIFY(automatic->needsLogVerification());QVERIFY(backend->snapshot().results.isEmpty());
        QVERIFY(!backend->canExport());QVERIFY(!imports.workflowNavigation()[4].toMap().value("available").toBool());
        QVERIFY(backend->canVerify());QVERIFY(query.exec("DROP TRIGGER reject_auto_check"));
        backend->verify(1,60);QTRY_VERIFY(automatic->completed());
    }
    void deferredLogCanBeContinuedAfterReopeningProject(){
        ProjectFixture fixture;QVERIFY(configure(fixture));AutoTransport transport;
        bind(transport,StationRemoteCheckRepository::read(fixture.directory.path()));
        {
            ImportPageState imports(nullptr,nullptr,nullptr,nullptr,&transport);imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
            auto *automatic=qobject_cast<SimulationPageState*>(imports.simulation())->automaticState();QTRY_VERIFY(automatic->canStart());
            automatic->start(10);QTRY_VERIFY(automatic->needsLogVerification());automatic->dismissLogPrompt();
            imports.closeProject();QTRY_VERIFY(!imports.hasProject());
        }
        const int sends=transport.updates;
        ImportPageState imports(nullptr,nullptr,nullptr,nullptr,&transport);imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        auto *simulation=qobject_cast<SimulationPageState*>(imports.simulation());auto *automatic=simulation->automaticState();
        auto *backend=qobject_cast<BackendVerificationState*>(simulation->backend());
        QTRY_VERIFY(automatic->needsLogVerification());QVERIFY(!automatic->logPromptPending());QVERIFY(backend->canImport());
        QVERIFY(!automatic->completed());QCOMPARE(transport.updates,sends);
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
    void connectionBadgesFollowEnabledChannels(){
        ProjectFixture fixture;QVERIFY(configure(fixture));AutoTransport transport;
        ImportPageState imports(nullptr,nullptr,nullptr,nullptr,&transport);WorkflowState workflow;
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        auto *automatic=qobject_cast<SimulationPageState*>(imports.simulation())->automaticState();QTRY_VERIFY(automatic->canStart());
        workflow.setNavigation(imports.workflowNavigation());workflow.setCurrentPage(3);
        std::unique_ptr<QObject> mockImports;QQmlApplicationEngine engine;QSignalSpy warnings(&engine,&QQmlEngine::warnings);
        engine.rootContext()->setContextProperty("testImports",&imports);
        engine.setInitialProperties({{"imports",QVariant::fromValue(&imports)},{"workflow",QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml"));QVERIFY(!engine.rootObjects().isEmpty());
        auto *window=qobject_cast<QQuickWindow*>(engine.rootObjects().first());QVERIFY(window);window->resize(820,600);
        auto *viewport=find(window->contentItem(),"scv_station_automatic");QVERIFY(viewport);
        const auto badge=[&](const QString &protocol){return find(window->contentItem(),"grp_simulation_connection_"+protocol);};
        QTRY_VERIFY(badge("104") && badge("61850"));
        // Display follows the real network snapshot, independently of the injected execution transport.
        QCOMPARE(badge("104")->property("status").toString(),QString("未连接"));
        QCOMPARE(badge("61850")->property("status").toString(),QString("未启动"));
        QQmlComponent component(&engine);component.setData(R"QML(
import QtQuick
QtObject {
    readonly property QtObject simulation: testImports.simulation
    property QtObject network: QtObject {
        property var channels: []
        property string serverConnectionStatus: "未启动"
        property string serverConnectionPhase: "neutral"
        property string serverStatus: "服务端未启动"
        property var sessions: []
    }
}
)QML",QUrl("qrc:/qml/teststationstatus.qml"));
        mockImports.reset(component.create());QVERIFY2(mockImports,qPrintable(component.errorString()));
        auto *network=mockImports->property("network").value<QObject*>();QVERIFY(network);
        QVERIFY(viewport->setProperty("imports",QVariant::fromValue(mockImports.get())));
        QTRY_COMPARE(badge("104")->property("status").toString(),QString("未配置"));
        const auto channel=[](bool enabled,const QString &status,const QString &ip){return QVariantMap{
            {"enabled",enabled},{"status",status},{"ip",ip},{"connected",status=="已连接"},{"failed",status=="连接失败"}};};
        for(const auto &status:{QString("未连接"),QString("连接中"),QString("已连接"),QString("连接失败")}){
            QVERIFY(network->setProperty("channels",QVariantList{channel(true,status,"192.0.2.1")}));
            QTRY_COMPARE(badge("104")->property("status").toString(),status);
            const auto tone=status=="已连接"?"connected":status=="连接中"?"pending":status=="连接失败"?"failed":"neutral";
            QCOMPARE(badge("104")->property("tone").toString(),QString(tone));
            QCOMPARE(badge("104")->property("connected").toBool(),status=="已连接");
            QVERIFY(badge("104")->property("details").toString().contains("远动机 1 · 192.0.2.1"));
        }
        const auto first=channel(true,"已连接","192.0.2.1"),disabled=channel(false,"连接失败","192.0.2.3");
        for(const auto &status:{QString("未连接"),QString("连接中"),QString("连接失败"),QString("已连接")}){
            QVERIFY(network->setProperty("channels",QVariantList{first,channel(true,status,"192.0.2.2"),disabled}));
            QTRY_COMPARE(badge("104")->property("status").toString(),status=="已连接"?QString("2/2 已连接"):QString("1/2 已连接"));
            const auto tone=status=="已连接"?"connected":status=="连接中"?"pending":status=="连接失败"?"failed":"neutral";
            QCOMPARE(badge("104")->property("tone").toString(),QString(tone));
            QVERIFY(!badge("104")->property("details").toString().contains("192.0.2.3"));
        }
        QVERIFY(network->setProperty("channels",QVariantList{disabled}));
        QTRY_COMPARE(badge("104")->property("status").toString(),QString("未配置"));
        QCOMPARE(badge("104")->property("tone").toString(),QString("neutral"));
        for(const auto &state:QVector<QPair<QString,QString>>{{"未启动","neutral"},{"启动中","pending"},{"未连接","neutral"},
            {"已连接","connected"},{"停止中","pending"},{"启动失败","failed"}}){
            QVERIFY(network->setProperty("serverConnectionStatus",state.first));QVERIFY(network->setProperty("serverConnectionPhase",state.second));
            QTRY_COMPARE(badge("61850")->property("status").toString(),state.first);
            QCOMPARE(badge("61850")->property("tone").toString(),state.second);
            QCOMPARE(badge("61850")->property("connected").toBool(),state.second=="connected");
        }
        QVERIFY(network->setProperty("serverStatus","服务端运行中"));
        QVERIFY(network->setProperty("sessions",QVariantList{QVariantMap{{"id",1}}}));
        QTRY_VERIFY(badge("61850")->property("details").toString().contains("MMS 会话：1"));
        QVERIFY(badge("61850")->property("details").toString().contains("服务端运行中"));
        auto *bar=find(window->contentItem(),"bar_workflow_status");QVERIFY(bar);
        for(const auto &protocol:{QString("104"),QString("61850")}){
            QVERIFY(bar->isAncestorOf(badge(protocol)));QVERIFY(!viewport->isAncestorOf(badge(protocol)));
            QTRY_VERIFY(QRectF(QPointF(),QSizeF(window->size())).contains(
                QRectF(badge(protocol)->mapToScene(QPointF()),badge(protocol)->size())));
        }
        QCOMPARE(warnings.size(),0);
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
        QCOMPARE(start->property("text").toString(),QString("▷ 开始"));
        QVERIFY(!find(window->contentItem(),"spb_simulation_interval"));
        auto *settingsButton=find(window->contentItem(),"btn_simulation_settings");QVERIFY(settingsButton);QTRY_VERIFY(settingsButton->isEnabled());
        auto *backendButton=find(window->contentItem(),"btn_backend_import");QVERIFY(backendButton);
        for(auto *button:{settingsButton,backendButton}){
            const auto name=button==settingsButton?QString("校核设置"):QString("后台日志核对");
            QCOMPARE(button->property("toolTipText").toString(),name);
            auto *tip=window->findChild<QObject*>("tip_"+button->objectName());QVERIFY(tip);
            QTest::mouseMove(window,button->mapToScene(QPointF(button->width()/2,button->height()/2)).toPoint());
            QTRY_VERIFY(tip->property("visible").toBool());QCOMPARE(tip->property("text").toString(),name);
            QTest::mouseMove(window,QPoint(1,1));QTRY_VERIFY(!tip->property("visible").toBool());
        }
        auto *settings=window->findChild<QObject*>("dlg_simulation_settings");QVERIFY(settings);
        QVERIFY(QMetaObject::invokeMethod(settingsButton,"clicked"));QTRY_VERIFY(settings->property("opened").toBool());
        auto *interval=window->findChild<QObject*>("spb_simulation_interval");QVERIFY(interval);QCOMPARE(interval->property("value").toInt(),200);
        QVERIFY(!window->findChild<QObject*>("spb_simulation_feedback_timeout"));
        const auto captures=qEnvironmentVariable("PMG_STATION_AUTO_CAPTURE_DIR");
        if(!captures.isEmpty())QVERIFY(window->grabWindow().save(captures+"/automatic-settings.png"));
        QTest::keyClick(window,Qt::Key_Escape);QTRY_VERIFY(!settings->property("visible").toBool());
        QVERIFY(!find(window->contentItem(),"cmb_simulation_strategy"));QVERIFY(!find(window->contentItem(),"tab_simulation_type"));
        QVERIFY(find(window->contentItem(),"btn_backend_import"));QVERIFY(!find(window->contentItem(),"btn_backend_verify"));
        QVERIFY(!find(window->contentItem(),"btn_simulation_backend")->isVisible());
        auto *table=find(window->contentItem(),"tbv_simulation_points");QVERIFY(table);QVERIFY(table->height()>100);
        auto *search=find(window->contentItem(),"le_simulation_search");QVERIFY(search);
        QCOMPARE(search->property("placeholderText").toString(),QString("搜索点名或 Reference"));
        QVERIFY(!find(window->contentItem(),"lbl_simulation_counts"));
        auto *clear=find(window->contentItem(),"btn_simulation_clear");QVERIFY(clear && clear->isEnabled());
        auto *filter=find(window->contentItem(),"btn_simulation_filter");QVERIFY(filter);
        auto *toolbar=find(window->contentItem(),"grp_simulation_toolbar");QVERIFY(toolbar);
        for(auto *control:{search,clear,filter})QVERIFY(toolbar->isAncestorOf(control));
        auto *filterMenu=window->findChild<QObject*>("btn_simulation_filter_menu");QVERIFY(filterMenu);
        auto *exceptions=filterMenu->findChild<QQuickItem*>("act_simulation_filter_exceptions");QVERIFY(exceptions);
        const auto toggleExceptions=[&]{
            QTest::mouseClick(window,Qt::LeftButton,Qt::NoModifier,filter->mapToScene(QPointF(filter->width()/2,filter->height()/2)).toPoint());
            QTRY_VERIFY(filterMenu->property("opened").toBool());
            QTest::mouseClick(window,Qt::LeftButton,Qt::NoModifier,exceptions->mapToScene(QPointF(exceptions->width()/2,exceptions->height()/2)).toPoint());
            QTRY_VERIFY(!filterMenu->property("visible").toBool());
        };
        toggleExceptions();QVERIFY(automatic->problemsOnly());QCOMPARE(automatic->table()->rowCount(),0);
        QVERIFY(search->setProperty("text","未关联主站点"));QVERIFY(QMetaObject::invokeMethod(search,"textEdited"));QCOMPARE(automatic->table()->rowCount(),0);
        toggleExceptions();QVERIFY(!automatic->problemsOnly());QCOMPARE(automatic->table()->rowCount(),1);
        QVERIFY(QMetaObject::invokeMethod(clear,"clicked"));QCOMPARE(search->property("text").toString(),QString("未关联主站点"));
        QCOMPARE(automatic->table()->rowCount(),1);QCOMPARE(automatic->statistics().value("total").toInt(),3);
        QVERIFY(search->setProperty("text",""));QVERIFY(QMetaObject::invokeMethod(search,"textEdited"));QCOMPARE(automatic->table()->rowCount(),3);
        auto *header=find(table,"header_mode_points");auto *body=find(table,"tbv_mode_points");QVERIFY(header && body);
        QTRY_VERIFY(cell(header,1) && cell(body,1));
        QCOMPARE(table->property("visibleColumnCount").toInt(),9);
        auto *columns=table->findChild<QObject*>("menu_mode_columns");QVERIFY(columns);
        const qreal originalWidth=cell(body,1)->width();
        const auto *nameHeader=cell(header,1);
        const QPoint resizeStart=nameHeader->mapToScene(QPointF(nameHeader->width()-2,nameHeader->height()/2)).toPoint();
        const QPoint threshold(QGuiApplication::styleHints()->startDragDistance()+1,0);
        QTest::mouseMove(window,resizeStart,30);QTest::mousePress(window,Qt::LeftButton,Qt::NoModifier,resizeStart);
        QTest::mouseMove(window,resizeStart+threshold,30);QTest::mouseMove(window,resizeStart+threshold+QPoint(60,0),30);
        QTest::mouseRelease(window,Qt::LeftButton,Qt::NoModifier,resizeStart+threshold+QPoint(60,0));
        QTRY_VERIFY(cell(body,1) && cell(body,1)->width()>originalWidth+40);
        QTRY_VERIFY(qAbs(cell(header,1)->width()-cell(body,1)->width())<2);
        const auto rightClick=[window](QQuickItem *item){QTest::mouseClick(window,Qt::RightButton,Qt::NoModifier,
            item->mapToScene(QPointF(item->width()/2,item->height()/2)).toPoint());};
        rightClick(cell(header,1));QTRY_VERIFY(columns->property("opened").toBool());
        auto *referenceColumn=columns->findChild<QObject*>("menu_mode_column_9");QVERIFY(referenceColumn);
        QCOMPARE(referenceColumn->property("text").toString(),QString("61850 Reference"));
        QVERIFY(!referenceColumn->property("checked").toBool());
        QVERIFY(QMetaObject::invokeMethod(referenceColumn,"triggered"));
        QTRY_COMPARE(table->property("visibleColumnCount").toInt(),10);
        auto *mappingColumn=columns->findChild<QObject*>("menu_mode_column_3");QVERIFY(mappingColumn);
        QVERIFY(QMetaObject::invokeMethod(mappingColumn,"triggered"));
        QTRY_COMPARE(table->property("visibleColumnCount").toInt(),9);
        QCOMPARE(automatic->table()->columnCount(),10);QCOMPARE(automatic->table()->rowCount(),3);
        QVERIFY(QMetaObject::invokeMethod(columns,"close"));QTRY_VERIFY(!columns->property("visible").toBool());
        QTRY_VERIFY(!cell(body,3) || !cell(body,3)->isVisible());
        QSignalSpy clicked(table,SIGNAL(rowClicked(int,int))),doubleClicked(table,SIGNAL(rowDoubleClicked(int,int)));
        auto *copyMenu=table->findChild<QObject*>("menu_table_copy");QVERIFY(copyMenu);
        auto *details=window->findChild<QObject*>("dlg_simulation_point_details");QVERIFY(details);
        QStringList expected;
        for(int column=0;column<10;++column)expected.append(automatic->table()->data(automatic->table()->index(0,column)).toString());
        rightClick(cell(body,1));QTRY_VERIFY(copyMenu->property("opened").toBool());
        QCOMPARE(clicked.size(),0);QCOMPARE(doubleClicked.size(),0);QVERIFY(!details->property("visible").toBool());
        QCOMPARE(copyMenu->property("cellText").toString(),expected[1]);
        auto *copyCell=copyMenu->findChild<QObject*>("menu_table_copy_cell");QVERIFY(copyCell);
        QVERIFY(QMetaObject::invokeMethod(copyCell,"triggered"));QCOMPARE(QGuiApplication::clipboard()->text(),expected[1]);
        automatic->filter("未关联主站点",false);QCOMPARE(automatic->table()->rowCount(),1);
        auto *copyRow=copyMenu->findChild<QObject*>("menu_table_copy_row");QVERIFY(copyRow);
        QVERIFY(QMetaObject::invokeMethod(copyRow,"triggered"));QCOMPARE(QGuiApplication::clipboard()->text(),expected.join('\t'));
        QVERIFY(QMetaObject::invokeMethod(copyMenu,"close"));QTRY_VERIFY(!copyMenu->property("visible").toBool());
        automatic->filter("",false);QTRY_VERIFY(cell(body,1));
        QTest::mouseDClick(window,Qt::LeftButton,Qt::NoModifier,
            cell(body,1)->mapToScene(QPointF(30,20)).toPoint());
        QTRY_COMPARE(doubleClicked.size(),1);QTRY_VERIFY(details->property("visible").toBool());
        QVERIFY(automatic->detail().contains(expected[1]));
        QVERIFY(QMetaObject::invokeMethod(details,"close"));QTRY_VERIFY(!details->property("visible").toBool());
        QVariantMap hidden;
        for(int column=1;column<10;++column)hidden[QString::number(column)]=true;
        QVERIFY(table->setProperty("hiddenColumns",hidden));QTRY_COMPARE(table->property("visibleColumnCount").toInt(),1);
        QVERIFY(QMetaObject::invokeMethod(table,"toggleColumn",Q_ARG(QVariant,QVariant(0))));
        QCOMPARE(table->property("visibleColumnCount").toInt(),1);
        QVERIFY(table->setProperty("hiddenColumns",QVariantMap{{"9",true}}));
        automatic->filter("no matching point",false);QTRY_COMPARE(body->property("rows").toInt(),0);
        QCOMPARE(find(table,"lbl_mode_empty")->property("text").toString(),QString("当前筛选没有匹配的主站遥信"));
        automatic->filter("",false);QTRY_COMPARE(body->property("rows").toInt(),3);
        QCOMPARE(transport.updates,0);
        const auto directory=qEnvironmentVariable("PMG_STATION_AUTO_CAPTURE_DIR");
        if(!directory.isEmpty())QVERIFY(window->grabWindow().save(directory+"/automatic.png"));
        window->resize(820,600);QTest::qWait(100);QVERIFY(table->height()>100);
        for(auto *control:{search,clear,filter})QVERIFY(QRectF(QPointF(),QSizeF(window->size())).contains(
            QRectF(control->mapToScene(QPointF()),control->size())));
        if(!directory.isEmpty())QVERIFY(window->grabWindow().save(directory+"/automatic-minimum.png"));
        auto *viewport=find(window->contentItem(),"scv_station_automatic");QVERIFY(viewport);
        auto *flickable=viewport->property("contentItem").value<QQuickItem*>();QVERIFY(flickable);
        QVERIFY(flickable->setProperty("contentY",qMax<qreal>(0,flickable->property("contentHeight").toReal()-flickable->height())));QTest::qWait(50);
        QVERIFY(table->mapToScene(QPointF(0,table->height())).y()<=flickable->mapToScene(QPointF(0,flickable->height())).y());
        window->setMinimumHeight(480);window->resize(820,480);QTest::qWait(100);
        QVERIFY(flickable->property("contentHeight").toReal()>flickable->height());
        QVERIFY(flickable->setProperty("contentY",flickable->property("contentHeight").toReal()-flickable->height()));QTest::qWait(50);
        QVERIFY(table->mapToScene(QPointF(0,table->height())).y()<=window->height());
        if(!directory.isEmpty())QVERIFY(window->grabWindow().save(directory+"/automatic-small.png"));
        window->resize(1440,900);QVERIFY(flickable->setProperty("contentY",0));QTest::qWait(50);
        auto *prompt=window->findChild<QObject*>("dlg_simulation_log_prompt");QVERIFY(prompt);
        auto *logs=window->findChild<QObject*>("dlg_simulation_backend_log");QVERIFY(logs);
        QSignalSpy prompted(prompt,SIGNAL(opened()));QVERIFY(prompted.isValid());
        auto *backend=qobject_cast<BackendVerificationState*>(qobject_cast<SimulationPageState*>(imports.simulation())->backend());
        automatic->start(10);QTRY_VERIFY(prompt->property("opened").toBool());
        QVERIFY(!automatic->busy());QVERIFY(!backend->executing());QCOMPARE(backend->snapshot().state,QString("CAPTURED"));
        QVERIFY(automatic->needsLogVerification());QVERIFY(!automatic->completed());QCOMPARE(prompted.size(),1);
        if(!directory.isEmpty())QVERIFY(window->grabWindow().save(directory+"/automatic-log-prompt.png"));
        QTest::keyClick(window,Qt::Key_Escape);QTRY_VERIFY(!prompt->property("visible").toBool());
        QVERIFY(clear->isEnabled());QVERIFY(QMetaObject::invokeMethod(clear,"clicked"));
        QCOMPARE(automatic->statistics().value("received").toInt(),0);QVERIFY(automatic->needsLogVerification());
        automatic->filter("",false);QTest::qWait(50);QVERIFY(!prompt->property("visible").toBool());
        QVERIFY(!imports.workflowNavigation()[4].toMap().value("available").toBool());
        auto *continueLog=find(window->contentItem(),"btn_backend_import");QVERIFY(continueLog && continueLog->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(continueLog,"clicked"));QTRY_VERIFY(logs->property("opened").toBool());
        auto *nameThreshold=window->findChild<QQuickItem*>("le_backend_name_threshold");QVERIFY(nameThreshold);QVERIFY(!nameThreshold->isVisible());
        auto *advanced=find(window->contentItem(),"btn_backend_advanced");QVERIFY(advanced);
        QVERIFY(QMetaObject::invokeMethod(advanced,"clicked"));QTRY_VERIFY(nameThreshold->isVisible());
        if(!directory.isEmpty())QVERIFY(window->grabWindow().save(directory+"/automatic-log-dialog.png"));
        QTest::keyClick(window,Qt::Key_Escape);QTRY_VERIFY(!logs->property("visible").toBool());
        QCOMPARE(prompted.size(),1);QVERIFY(automatic->needsLogVerification());
        QCOMPARE(warnings.size(),0);
    }
};
QTEST_MAIN(StationRemoteAutoTest)
#include "stationremoteautotest.moc"
