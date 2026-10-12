#include <QStandardPaths>
#include "test/projectdata/qmlimportfixture.h"
#include "ui/qml/states/backendverificationstate.h"
#include "ui/qml/states/importpagestate.h"
#include "ui/qml/states/simulationpagestate.h"
#include "ui/qml/states/workflowstate.h"
#include "pointmatch/stationremotecheck/core/stationremotecheckengine.h"
#include "pointmatch/common/core/pointmatchtransport.h"
#include "store/configuration/pointmatchconfigstore.h"
#include "store/configuration/channelconfigstore.h"
#include <QAbstractItemModelTester>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QQuickItem>
#include <QQuickStyle>

class BackendTransport final : public PointMatchTransport {
public:
    bool is104Connected()const override{return true;}
    int commonAddress()const override{return 1;}
    bool is61850ServerRunning()const override{return true;}
    int clientCount()const override{return 1;}
    bool hasRequiredReportReceivers()const override{return true;}
    bool is61850PointReady(const QString&,int)const override{return true;}
    bool readYXValue(const QString&,bool&v)const override{v=false;return true;}
    bool simulateYX(const QString&,bool,quint8,const QDateTime&)override{return true;}
    bool simulateYC(const QString&,double,quint8,const QDateTime&)override{return true;}
    bool sendRemoteControl(int,bool)override{return true;}
    bool sendSetpoint(int,double)override{return true;}
};
class BackendMemoryData final : public StationRemoteCheckData {
public:
    PointMappingRecord point;
    QVector<PointMappingRecord> mappings(int)const override{return {point};}
    PointMatchConfig config(int)const override{PointMatchConfig c;c.sendIntervalMs=0;c.retryCount=0;return c;}
    bool save(const PtmResult&,const PointAcceptanceMetadata&)override{return true;}
};
class QmlBackendVerificationTest final : public QObject {
    Q_OBJECT
    static QDateTime timestamp(){return QDateTime::fromString("2026-09-29T10:00:00.123",Qt::ISODateWithMs);}
    static bool configure(ProjectFixture&f){
        if(!f.init()||!f.importScd())return false;
        BackendVerificationStore backend;backend.setDatabase(f.db);backend.createTables();
        PointMatchConfigStore config;config.setDatabase(f.db);config.createTables();
        ChannelConfigStore channel;channel.setDatabase(f.db);channel.createTables();
        const auto p=EngineeringImportTask::prepare(f.directory.path(),f.rcd(),2);
        if(!p.isValid()||!EngineeringImportTask::commit(p.prepared,{}, {0,0,0,0}).committed)return false;
        QSqlQuery q(f.db);
        return q.exec("INSERT INTO master_point(project_id,master_point_no,name,point_type,ioa) VALUES(1,1,'断路器1',1,7)")
            &&q.exec("UPDATE point_mapping SET master_point_id=(SELECT id FROM master_point LIMIT 1) WHERE rcd_point_id=(SELECT id FROM rcd_point WHERE point_no=7 AND point_type=1)");
    }
    static int captured(ProjectFixture&f,int count=1){
        int id=-1;for(int i=0;i<count;++i)if(!BackendVerificationRepository::capture(f.directory.path(),id,{7,true,0,timestamp(),timestamp().addMSecs(10)}).isEmpty())return -1;
        if(!BackendVerificationRepository::finish(f.directory.path(),id).isEmpty())return -1;return id;
    }
    static QString csv(ProjectFixture&f,bool dirty=false){
        auto text=QStringLiteral("序号,等级,发生时间,厂站,间隔,装置,告警对象,告警动作\n1,变位,2026-09-29 10:00:00.123,测试站,间隔1,测控1,断路器1,SOE 由分到合\n");
        if(dirty)text+=QStringLiteral("2,变位,not-a-time,测试站,间隔1,测控1,坏记录,合\n");
        return f.write("history.csv",text.toUtf8());
    }
private slots:
    void initTestCase(){QStandardPaths::setTestModeEnabled(true);QQuickStyle::setStyle("Basic");}
    void importVerifyReopenExport(){
        ProjectFixture f;QVERIFY(configure(f));const int id=captured(f,2);QVERIFY(id>0);
        const auto imported=BackendVerificationTask::importLog(f.directory.path(),id,csv(f,true));QVERIFY2(imported.error.isEmpty(),qPrintable(imported.error));QCOMPARE(imported.snapshot.history.size(),1);QVERIFY(imported.message.contains("跳过 1"));QVERIFY(QFile::exists(imported.snapshot.sourceFile));
        QVERIFY(QFile::remove(f.source.filePath("history.csv")));
        const auto verified=BackendVerificationTask::verify(f.directory.path(),id,0.5,60);QVERIFY2(verified.error.isEmpty(),qPrintable(verified.error));QCOMPARE(verified.snapshot.results.size(),2);
        QCOMPARE(verified.snapshot.results[0].status,QString("PASS"));QCOMPARE(verified.snapshot.results[1].status,QString("NOT_FOUND"));
        const auto reopened=BackendVerificationRepository::read(f.directory.path());QCOMPARE(reopened.runId,id);QCOMPARE(reopened.results.size(),2);
        const auto destination=f.source.filePath("report.xlsx");QVERIFY(BackendVerificationTask::exportResults(f.directory.path(),id,destination).error.isEmpty());
        QXlsx::Document workbook(destination);QVERIFY(workbook.load());QCOMPARE(workbook.read(2,1).toString(),QString("PASS"));QCOMPARE(workbook.read(3,1).toString(),QString("NOT_FOUND"));
        const auto replacement=BackendVerificationTask::importLog(f.directory.path(),id,csv(f));QVERIFY(replacement.error.isEmpty());QVERIFY(replacement.snapshot.results.isEmpty());QCOMPARE(replacement.snapshot.state,QString("CAPTURED"));
    }
    void incompleteRunAndExportFailure(){
        ProjectFixture f;QVERIFY(configure(f));int id=-1;
        QVERIFY(BackendVerificationRepository::capture(f.directory.path(),id,{7,true,0,timestamp(),timestamp()}).isEmpty());
        QVERIFY(!BackendVerificationTask::importLog(f.directory.path(),id,csv(f)).error.isEmpty());
        QVERIFY(!BackendVerificationTask::verify(f.directory.path(),id,.5,60).error.isEmpty());
        const auto destination=f.write("existing.xlsx",QByteArray("preserve existing file"));
        QVERIFY(!BackendVerificationTask::exportResults(f.directory.path(),id,destination).error.isEmpty());
        QVERIFY(BackendVerificationRepository::finish(f.directory.path(),id).isEmpty());
        QVERIFY(!BackendVerificationTask::exportResults(f.directory.path(),id,destination).error.isEmpty());
        QFile existing(destination);QVERIFY(existing.open(QIODevice::ReadOnly));QCOMPARE(existing.readAll(),QByteArray("preserve existing file"));
    }
    void otherLogFormats_data(){QTest::addColumn<QString>("suffix");QTest::newRow("txt")<<QString("txt");QTest::newRow("xlsx")<<QString("xlsx");}
    void otherLogFormats(){
        QFETCH(QString,suffix);ProjectFixture f;QVERIFY(configure(f));const int id=captured(f);QVERIFY(id>0);
        const auto original=csv(f);const auto source=f.source.filePath("history."+suffix);
        if(suffix=="txt")QVERIFY(QFile::copy(original,source));
        else {
            QXlsx::Document workbook;
            const QStringList headers={"序号","等级","发生时间","厂站","间隔","装置","告警对象","告警动作"};
            const QStringList values={"1","变位","2026-09-29 10:00:00.123","测试站","间隔1","测控1","断路器1","SOE 由分到合"};
            for(int i=0;i<headers.size();++i){workbook.write(1,i+1,headers[i]);workbook.write(2,i+1,values[i]);}
            QVERIFY(workbook.saveAs(source));
        }
        const auto imported=BackendVerificationTask::importLog(f.directory.path(),id,source);QVERIFY2(imported.error.isEmpty(),qPrintable(imported.error));QCOMPARE(imported.snapshot.history.size(),1);
        const auto result=BackendVerificationTask::verify(f.directory.path(),id,.5,60);QVERIFY2(result.error.isEmpty(),qPrintable(result.error));QCOMPARE(result.snapshot.results.first().status,QString("PASS"));
    }
    void failures_data(){QTest::addColumn<QString>("mode");for(auto m:{"file","threshold","window","lock","capture","history","results","schema"})QTest::newRow(m)<<QString(m);}
    void failures(){
        QFETCH(QString,mode);ProjectFixture f;QVERIFY(configure(f));int id=captured(f);QVERIFY(id>0);
        QVERIFY(BackendVerificationTask::importLog(f.directory.path(),id,csv(f)).error.isEmpty());QVERIFY(BackendVerificationTask::verify(f.directory.path(),id,.5,60).error.isEmpty());
        QSqlQuery q(f.db);QLockFile lock(f.directory.filePath(".qmlimport.lock"));QString error;
        if(mode=="file")error=BackendVerificationTask::importLog(f.directory.path(),id,f.source.filePath("missing.csv")).error;
        if(mode=="threshold")error=BackendVerificationTask::verify(f.directory.path(),id,1.1,60).error;
        if(mode=="window")error=BackendVerificationTask::verify(f.directory.path(),id,.5,0).error;
        if(mode=="lock"){QVERIFY(lock.tryLock());error=BackendVerificationTask::verify(f.directory.path(),id,.5,60).error;}
        if(mode=="capture"){
            QVERIFY(q.exec("CREATE TRIGGER reject_master BEFORE INSERT ON backend_master_yx_event BEGIN SELECT RAISE(ABORT,'injected'); END"));int next=-1;
            error=BackendVerificationRepository::capture(f.directory.path(),next,{7,true,0,timestamp(),timestamp()});QCOMPARE(next,-1);QCOMPARE(f.scalar("SELECT COUNT(*) FROM backend_verify_run").toInt(),1);
        }
        if(mode=="history"){QVERIFY(q.exec("CREATE TRIGGER reject_history BEFORE INSERT ON backend_history_event BEGIN SELECT RAISE(ABORT,'injected'); END"));error=BackendVerificationTask::importLog(f.directory.path(),id,csv(f)).error;}
        if(mode=="results"){QVERIFY(q.exec("CREATE TRIGGER reject_result BEFORE INSERT ON backend_verify_result BEGIN SELECT RAISE(ABORT,'injected'); END"));error=BackendVerificationTask::verify(f.directory.path(),id,.5,60).error;}
        if(mode=="schema"){QVERIFY(q.exec("DROP TABLE backend_history_event"));error=BackendVerificationRepository::read(f.directory.path()).error;}
        QVERIFY(!error.isEmpty());
        if(mode!="schema"){const auto current=BackendVerificationRepository::read(f.directory.path());QVERIFY(current.error.isEmpty());QCOMPARE(current.results.size(),1);QCOMPARE(current.results.first().status,QString("PASS"));QCOMPARE(current.history.size(),1);}
    }
    void capturesOnlyAcceptedTaskEvents(){
        ProjectFixture f;QVERIFY(configure(f));ImportPageState imports;imports.openProject(QUrl::fromLocalFile(f.directory.path()));QTRY_VERIFY(imports.hasProject());
        auto *simulation=qobject_cast<SimulationPageState*>(imports.simulation());auto *backend=qobject_cast<BackendVerificationState*>(simulation->backend());
        BackendTransport transport;auto data=std::make_shared<BackendMemoryData>();
        data->point.id=1;data->point.rcdPointId=1;data->point.rcdPointNo=7;data->point.rcdPointType=1;data->point.scdPointId=1;data->point.scdPointType=1;data->point.scdReference="IED1LD0/GGIO1$ST$Ind$stVal";
        StationRemoteCheckEngine engine(&transport,data,nullptr);backend->attachEngine(&engine);
        emit transport.yxReceived(7,true,0,timestamp());QVERIFY(!backend->canImport());
        engine.startSelected(1,{1});QVERIFY(backend->capturing());
        emit transport.yxReceived(8,true,0,timestamp());emit transport.ycReceived(7,1,0,timestamp());
        QCOMPARE(f.scalar("SELECT COUNT(*) FROM backend_verify_run").toInt(),0);
        engine.pause();emit transport.yxReceived(7,true,0,timestamp());QCOMPARE(f.scalar("SELECT COUNT(*) FROM backend_verify_run").toInt(),0);
        engine.resume();emit transport.yxReceived(7,false,0,{});QTRY_VERIFY(!engine.isRunning());QVERIFY(backend->canImport());
        QCOMPARE(f.scalar("SELECT COUNT(*) FROM backend_master_yx_event").toInt(),1);
        backend->importLog(QUrl::fromLocalFile(csv(f)));QVERIFY(backend->busy());imports.closeProject();QVERIFY(imports.hasProject());QTRY_VERIFY(!backend->busy());QVERIFY(backend->canVerify());
        engine.startSelected(1,{1});QVERIFY(!backend->canVerify());QVERIFY(backend->source().contains("等待"));engine.stop();
        QCOMPARE(f.scalar("SELECT COUNT(*) FROM backend_verify_run").toInt(),1);
    }
    void modelSearchExcludesPointAddresses(){
        BackendVerificationSnapshot snapshot;
        BackendVerifyResult passed;passed.ioa=730013;passed.name="断路器5011";passed.sent="合";passed.status="PASS";passed.note="事件已核对";
        BackendVerifyResult suspect=passed;suspect.ioa=730014;suspect.name="测控装置";suspect.status="SUSPECT";suspect.note="Needs REVIEW";
        snapshot.results={passed,suspect};
        snapshot.master={{730013,true,0,timestamp(),timestamp()},{730014,false,1,timestamp(),timestamp()}};
        snapshot.history={{730013,"变位",timestamp(),"测试站","间隔1","测控1","断路器5011","合"}};
        BackendVerificationModel model;QAbstractItemModelTester tester(&model,QAbstractItemModelTester::FailureReportingMode::QtTest);
        model.setSnapshot(snapshot);
        model.setView(0,"730013",false);QCOMPARE(model.rowCount(),0);
        model.setView(0,"5011",false);QCOMPARE(model.rowCount(),1);QVERIFY(model.details(0).contains("104 IOA：730013"));
        model.setView(0," review ",true);QCOMPARE(model.rowCount(),1);
        model.setView(0,"5011",true);QCOMPARE(model.rowCount(),0);
        model.setView(0," ",false);QCOMPARE(model.rowCount(),2);
        model.setView(1,"730013",false);QCOMPARE(model.rowCount(),0);
        model.setView(1," good ",false);QCOMPARE(model.rowCount(),1);QVERIFY(model.details(0).contains("104 IOA：730013"));
        model.setView(1,"missing",false);QCOMPARE(model.rowCount(),0);
        model.setView(1,"",false);QCOMPARE(model.rowCount(),2);
        model.setView(2,"730013",false);QCOMPARE(model.rowCount(),1);
        model.setView(2,"5011",false);QCOMPARE(model.rowCount(),1);
        model.setView(2,"missing",false);QCOMPARE(model.rowCount(),0);
    }
    void modelAndQml(){
        ProjectFixture f;QVERIFY(configure(f));int id=captured(f);QVERIFY(id>0);QVERIFY(BackendVerificationTask::importLog(f.directory.path(),id,csv(f)).error.isEmpty());auto verified=BackendVerificationTask::verify(f.directory.path(),id,.5,60);QVERIFY(verified.error.isEmpty());
        BackendVerificationModel model;QAbstractItemModelTester tester(&model,QAbstractItemModelTester::FailureReportingMode::QtTest);model.setSnapshot(verified.snapshot);QCOMPARE(model.rowCount(),1);model.setView(0,"",true);QCOMPARE(model.rowCount(),0);model.setView(1,"7",false);QCOMPARE(model.rowCount(),0);model.setView(1,"GOOD",false);QCOMPARE(model.rowCount(),1);QVERIFY(model.details(0).contains("104 IOA"));
        ImportPageState imports;WorkflowState workflow;imports.openProject(QUrl::fromLocalFile(f.directory.path()));auto*s=qobject_cast<SimulationPageState*>(imports.simulation());auto*b=qobject_cast<BackendVerificationState*>(s->backend());QTRY_VERIFY(b->canExport());workflow.setNavigation(imports.workflowNavigation());workflow.setCurrentPage(3);
        QQmlApplicationEngine engine;QList<QQmlError>warnings;connect(&engine,&QQmlApplicationEngine::warnings,this,[&](const QList<QQmlError>&w){warnings+=w;});engine.setInitialProperties({{"imports",QVariant::fromValue(&imports)},{"workflow",QVariant::fromValue(&workflow)}});engine.load(QUrl("qrc:/qml/workflowshell.qml"));QVERIFY(!engine.rootObjects().isEmpty());
        auto *window=qobject_cast<QQuickWindow*>(engine.rootObjects().first());QVERIFY(window);window->resize(1920,1000);QTest::qWait(100);
        std::function<QObject*(QObject*)> find=[&](QObject*o)->QObject*{if(o->objectName()=="btn_simulation_backend")return o;for(auto*c:o->children())if(auto*r=find(c))return r;if(auto*i=qobject_cast<QQuickItem*>(o))for(auto*c:i->childItems())if(auto*r=find(c))return r;return nullptr;};
        auto*button=find(window);QVERIFY(button);QVERIFY(QMetaObject::invokeMethod(button,"clicked"));QTest::qWait(100);
        workflow.setTheme(2);QTest::qWait(30);workflow.setTheme(0);QTest::qWait(30);
        const auto capture=qEnvironmentVariable("PMG_QML_BACKEND_CAPTURE");if(!capture.isEmpty())QVERIFY(window->grabWindow().save(capture));
        for(const auto&w:warnings)qWarning()<<w;QCOMPARE(warnings.size(),0);
        imports.closeProject();QTRY_VERIFY(!b->canImport());
    }
};
QTEST_MAIN(QmlBackendVerificationTest)
#include "qmlbackendverificationtest.moc"
