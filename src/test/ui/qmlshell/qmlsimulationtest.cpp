#include <QStandardPaths>
#include "test/projectdata/qmlimportfixture.h"
#include "ui/qml/importpagestate.h"
#include "ui/qml/simulationpagestate.h"
#include "ui/qml/workflowstate.h"
#include "ui/qml/qmlpointmatchtransport.h"
#include "ui/qml/networkpagestate.h"
#include "pointmatch/common/core/pointmatchtransport.h"
#include "pointmatch/stationremotecheck/core/stationremotecheckpolicy.h"
#include "store/configuration/channelconfigstore.h"
#include "pointmatch/stationremotecheck/store/backendverificationstore.h"
#include "store/configuration/pointmatchconfigstore.h"
#include <QAbstractItemModelTester>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QQuickItem>
#include <QQuickStyle>

class FakeTransport final : public PointMatchTransport
{
public:
    bool online=true;
    bool sendOk=true;
    int writes=0, commands=0;
    explicit FakeTransport(QObject *p=nullptr):PointMatchTransport(p){}
    bool is104Connected() const override{return online;}
    int commonAddress() const override{return 1;}
    bool is61850ServerRunning() const override{return online;}
    int clientCount() const override{return online?1:0;}
    bool hasRequiredReportReceivers() const override{return online;}
    bool is61850PointReady(const QString&,int)const override{return online;}
    bool readYXValue(const QString&,bool &v)const override{v=false;return online;}
    bool simulateYX(const QString&,bool,quint8,const QDateTime&)override{++writes;return sendOk;}
    bool simulateYC(const QString&,double,quint8,const QDateTime&)override{++writes;return sendOk;}
    bool sendRemoteControl(int,bool)override{++commands;return sendOk;}
    bool sendSetpoint(int,double)override{++commands;return sendOk;}
};
class MemoryData final : public StationRemoteCheckData
{
public:
    QVector<PointMappingRecord> points;
    QVector<PtmResult> results;
    PointMatchConfig parameters;
    bool saveOk=true;
    QVector<PointMappingRecord> mappings(int)const override{return points;}
    PointMatchConfig config(int)const override{return parameters;}
    bool save(const PtmResult&r,const PointAcceptanceMetadata&)override{results.append(r);return saveOk;}
};
class QmlSimulationTest final : public QObject
{
    Q_OBJECT
    static bool configure(ProjectFixture &f) {
        if(!f.init() || !f.importScd())return false;
        BackendVerificationStore backend;backend.setDatabase(f.db);backend.createTables();
        ChannelConfigStore channel;channel.setDatabase(f.db);channel.createTables();
        PointMatchConfigStore config;config.setDatabase(f.db);config.createTables();
        const auto p=EngineeringImportTask::prepare(f.directory.path(),f.rcd(),2);
        return p.isValid() && EngineeringImportTask::commit(p.prepared,{}, {0,0,0,0}).committed;
    }
    static PointMappingRecord point(int id=1,int type=1) {
        PointMappingRecord m;m.id=id;m.rcdPointId=id;m.rcdPointNo=id;m.rcdPointType=type;m.scdPointType=type;m.scdPointId=id;
        m.scdReference="IED/LD0/GGIO1.Ind"+QString::number(id);m.rcdPointName="信号"+QString::number(id);m.iedName="IED";return m;
    }
private slots:
    void initTestCase(){QStandardPaths::setTestModeEnabled(true);QQuickStyle::setStyle("Basic");}
    void modelSelectionAndLargeSnapshot() {
        StationRemoteTableModel model;StationRemoteFilter proxy;proxy.setSourceModel(&model);
        QAbstractItemModelTester tester(&model,QAbstractItemModelTester::FailureReportingMode::QtTest);
        QVector<PointMappingRecord> rows;for(int i=1;i<=10000;++i)rows.append(point(i));
        rows[2].scdPointId=0;model.load(rows);QCOMPARE(proxy.rowCount(),10000);
        QVERIFY(!model.selected(2));model.selectRow(2,true);QVERIFY(!model.selected(2));
        model.selectRow(0,false);QVERIFY(!model.selected(0));
        proxy.filter(1,"UNMAPPED","",false);QCOMPARE(proxy.rowCount(),1);
        proxy.filter(1,"ALL","信号9999",false);QCOMPARE(proxy.rowCount(),1);
        PtmResult r;r.mappingId=9999;r.status="FAIL";r.reason="测试失败";model.apply(r);
        proxy.filter(1,"FAILED","",false);QCOMPARE(proxy.rowCount(),1);
        QCOMPARE(proxy.data(proxy.index(0,8)).toString(),QStringLiteral("失败"));
        model.load({});QCOMPARE(proxy.rowCount(),0);
    }
    void columnFiltersComposeAndTrackResults() {
        StationRemoteTableModel model;
        StationRemoteFilter proxy;
        proxy.setSourceModel(&model);
        auto first = point(1);
        auto second = point(2);
        auto measurement = point(3, 2);
        first.rcdReference = QStringLiteral("RTU/LD0/Alarm");
        second.rcdReference = QStringLiteral("RTU/LD0/Other");
        model.load({first, second, measurement});
        proxy.filter(1, "ALL", "", false);
        proxy.setColumnFilter(4, QStringLiteral("  alarm  "));
        QCOMPARE(proxy.rowCount(), 1);
        QCOMPARE(proxy.columnFilter(4), QStringLiteral("alarm"));
        QCOMPARE(proxy.data(proxy.index(0, 1)).toInt(), 1);
        proxy.setColumnFilter(3, QStringLiteral("信号2"));
        QCOMPARE(proxy.rowCount(), 0);
        proxy.setColumnFilter(3, QString());
        QCOMPARE(proxy.rowCount(), 1);
        for (int column : {-1, 0, model.columnCount(), 999})
            proxy.setColumnFilter(column, QStringLiteral("no match"));
        QCOMPARE(proxy.rowCount(), 1);
        proxy.setColumnFilter(4, QStringLiteral("  "));
        QCOMPARE(proxy.rowCount(), 2);
        proxy.setColumnFilter(8, QStringLiteral("失败"));
        QCOMPARE(proxy.rowCount(), 0);
        PtmResult result;
        result.mappingId = 2; result.status = "FAIL"; result.reason = QStringLiteral("超出误差");
        model.apply(result);
        QCOMPARE(proxy.rowCount(), 1);
        proxy.setColumnFilter(10, QStringLiteral("误差"));
        QCOMPARE(proxy.rowCount(), 1);
        proxy.filter(1, "ALL", QStringLiteral("信号1"), false);
        QCOMPARE(proxy.rowCount(), 0);
        proxy.filter(1, "ALL", "", false);
        result.status = "PASS";
        model.apply(result);
        QCOMPARE(proxy.rowCount(), 0);
        model.load({});
        QCOMPARE(proxy.rowCount(), 0);
    }
    void enginePauseTypeIsolationAndPersistence() {
        FakeTransport transport;auto data=std::make_shared<MemoryData>();data->points={point()};data->parameters.retryCount=0;data->parameters.timeoutMs=200;data->parameters.sendIntervalMs=0;
        StationRemoteCheckEngine engine(&transport,data,nullptr);QSignalSpy finished(&engine,&StationRemoteCheckEngine::finished);
        engine.startSelected(1,{1});QVERIFY(engine.isRunning());QCOMPARE(transport.writes,1);
        emit transport.ycReceived(1,1,0,{});QVERIFY(data->results.isEmpty());
        engine.pause();emit transport.yxReceived(1,true,0,{});QVERIFY(data->results.isEmpty());
        engine.resume();QCOMPARE(transport.writes,2);emit transport.yxReceived(99,true,0,{});QVERIFY(data->results.isEmpty()); // Foreign IOA cannot complete this point.
        emit transport.yxReceived(1,false,0,{});
        QTRY_COMPARE(finished.size(),1);QCOMPARE(data->results.size(),1);QCOMPARE(data->results.first().status,QString("PASS"));
    }
    void failures_data(){QTest::addColumn<QString>("mode");for(auto m:{"timeout","rejected","save","disconnect","downlink"})QTest::newRow(m)<<QString(m);}
    void failures(){
        QFETCH(QString,mode);FakeTransport transport;auto data=std::make_shared<MemoryData>();data->points={point(1,mode=="downlink"?3:1)};data->parameters.retryCount=mode=="downlink"?3:0;data->parameters.timeoutMs=25;data->parameters.sendIntervalMs=0;
        transport.sendOk=mode!="rejected";data->saveOk=mode!="save";
        StationRemoteCheckEngine engine(&transport,data,nullptr);QSignalSpy done(&engine,&StationRemoteCheckEngine::finished);QVector<PtmResult> results;
        connect(&engine,&StationRemoteCheckEngine::pointFinished,this,[&](const PtmResult&r){results.append(r);});
        engine.startSelected(1,{1});
        if(mode=="save")emit transport.yxReceived(1,true,0,{});
        if(mode=="disconnect"){transport.online=false;emit transport.channelStateChanged();}
        QTRY_COMPARE(done.size(),1);
        if(mode=="disconnect"){QVERIFY(results.isEmpty());QCOMPARE(qvariant_cast<PtmFinishReason>(done.first().at(3)),PtmFinishReason::ChannelDisconnected);}
        else {QCOMPARE(results.size(),1);QCOMPARE(results.first().status,mode=="timeout"||mode=="downlink"?QString("TIMEOUT"):QString("FAIL"));}
        if(mode=="save")QVERIFY(results.first().reason.contains("保存失败"));
        if(mode=="downlink")QCOMPARE(transport.commands,1);
    }
    void legacyControlReferenceNormalization() {
        ImportPageState imports; QmlPointMatchTransport transport(qobject_cast<NetworkPageState*>(imports.network()));
        auto m=point(1,3);m.iedName="IED";m.scdReference="IEDLD0/CSWI1$CO$Pos$";transport.setPoints({m});
        QSignalSpy writes(&transport,&PointMatchTransport::mmsWriteReceived);
        QVERIFY(QMetaObject::invokeMethod(&transport,"onMmsWrite",Q_ARG(QString,QString("LD0/CSWI1$CO$Pos$Oper")),Q_ARG(QVariant,QVariant(true))));
        QCOMPARE(writes.size(),1);QCOMPARE(writes.first().first().toString(),m.scdReference);
    }
    void repositoryAndPageExecution(){
        ProjectFixture f;QVERIFY(configure(f));auto snapshot=StationRemoteCheckRepository::read(f.directory.path());QVERIFY2(snapshot.error.isEmpty(),qPrintable(snapshot.error));QCOMPARE(snapshot.rows.size(),5);
        ImportPageState imports;FakeTransport transport;SimulationPageState page(&imports,nullptr,&transport);
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));QTRY_VERIFY(page.ready());QCOMPARE(page.table()->rowCount(),2);
        page.start("nan",100);QVERIFY(!page.running());QVERIFY(!page.message().isEmpty());
        QLockFile lock(f.directory.filePath(".qmlimport.lock"));QVERIFY(lock.tryLock());page.start("1",100);QVERIFY(!page.running());lock.unlock();
        page.start("1",100);QVERIFY(page.running());
        page.setColumnFilter(3, QStringLiteral("不存在"));
        QCOMPARE(page.table()->rowCount(), 2);
        QVERIFY(page.columnFilters().value(QStringLiteral("3")).toString().isEmpty());
        page.pause();QVERIFY(page.paused());page.resume();
        const auto first=page.table()->data(page.table()->index(0,1)).toInt();emit transport.yxReceived(first,false,0,{});
        QTRY_VERIFY(f.scalar("SELECT COUNT(*) FROM point_acceptance_record").toInt()==1);
        page.stop();QVERIFY(!page.running());QVERIFY(page.progress().contains("停止"));
        QVERIFY(lock.tryLock());lock.unlock();
        auto saved=StationRemoteCheckRepository::read(f.directory.path());QVERIFY(saved.error.isEmpty());
        int pass=0;for(const auto&r:saved.rows)pass+=r.checkStatus=="PASS";QCOMPARE(pass,1);
        QCOMPARE(f.scalar("SELECT acceptor_name FROM point_acceptance_record LIMIT 1").toString(),QStringLiteral("本地操作员"));
        QSqlQuery q(f.db);QVERIFY(q.exec("DROP TABLE point_match_config"));QVERIFY(!StationRemoteCheckRepository::read(f.directory.path()).error.isEmpty());
    }
    void resultTransactionRollbackAndInvalidConfig() {
        ProjectFixture f;QVERIFY(configure(f));auto snapshot=StationRemoteCheckRepository::read(f.directory.path());QVERIFY(snapshot.error.isEmpty());
        StationRemoteCheckRepository repository(snapshot);PtmResult result;result.mappingId=snapshot.rows.first().id;result.status="PASS";
        PointAcceptanceMetadata metadata;metadata.acceptanceTime=QDateTime::currentDateTime().toString(Qt::ISODateWithMs);
        const auto before=f.scalar("SELECT check_status FROM point_mapping WHERE id="+QString::number(result.mappingId));
        QSqlQuery q(f.db);QVERIFY(q.exec("CREATE TRIGGER reject_acceptance BEFORE INSERT ON point_acceptance_record BEGIN SELECT RAISE(ABORT,'injected'); END"));
        QVERIFY(!repository.save(result,metadata));QCOMPARE(f.scalar("SELECT COUNT(*) FROM point_acceptance_record").toInt(),0);
        QCOMPARE(f.scalar("SELECT check_status FROM point_mapping WHERE id="+QString::number(result.mappingId)),before);
        PointMatchConfigStore config;config.setDatabase(f.db);auto parameters=config.load(1);parameters.timeoutMs=-1;QVERIFY(config.save(1,parameters));
        QVERIFY(!StationRemoteCheckRepository::read(f.directory.path()).error.isEmpty());
    }
    void qmlLayoutAndGuards(){
        ProjectFixture f;QVERIFY(configure(f));ImportPageState imports;WorkflowState workflow;
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));auto *s=qobject_cast<SimulationPageState*>(imports.simulation());QTRY_VERIFY(s->ready());workflow.setCurrentPage(3);
        QQmlApplicationEngine engine;QList<QQmlError>warnings;connect(&engine,&QQmlApplicationEngine::warnings,this,[&](const QList<QQmlError>&w){warnings+=w;});
        engine.setInitialProperties({{"imports",QVariant::fromValue(&imports)},{"workflow",QVariant::fromValue(&workflow)}});engine.load(QUrl("qrc:/qml/workflowshell.qml"));QVERIFY(!engine.rootObjects().isEmpty());
        auto *window=qobject_cast<QQuickWindow*>(engine.rootObjects().first());QVERIFY(window);window->resize(1920,1000);QTest::qWait(150);
        s->start("50",400);QVERIFY(!s->running());QVERIFY(s->message().contains("连接当前"));
        s->toggleVisible();s->showDetails(0);QVERIFY(!s->details().isEmpty());s->filter(2,"ALL","",false);QCOMPARE(s->table()->rowCount(),1);s->filter(1,"ALL","",false);
        const auto findItem = [](auto &&self, QQuickItem *item, const QString &name) -> QQuickItem * {
            if (item->objectName() == name) return item;
            for (auto *child : item->childItems()) if (auto *found = self(self, child, name)) return found;
            return nullptr;
        };
        QCOMPARE(s->visibleSelectionState(), int(Qt::Unchecked));
        s->selectRow(0, true);
        QCOMPARE(s->visibleSelectionState(), int(Qt::PartiallyChecked));
        s->toggleVisible();
        QCOMPARE(s->visibleSelectionState(), int(Qt::Checked));
        auto *column = findItem(findItem, window->contentItem(), "le_simulation_column_3");
        QVERIFY(column);
        QVERIFY(column->setProperty("text", QStringLiteral("信号A")));
        QVERIFY(QMetaObject::invokeMethod(column, "textEdited"));
        QCOMPARE(s->table()->rowCount(), 1);
        QCOMPARE(s->visibleSelectionState(), int(Qt::Checked));
        s->setColumnFilter(3, QStringLiteral("不存在的点"));
        QCOMPARE(s->columnFilters().value(QStringLiteral("3")).toString(), QStringLiteral("不存在的点"));
        QCOMPARE(s->visibleSelectionState(), int(Qt::Unchecked));
        QVERIFY(column->setProperty("text", QString()));
        QVERIFY(QMetaObject::invokeMethod(column, "textEdited"));
        QCOMPARE(s->table()->rowCount(), 2);
        workflow.setTheme(2);QTest::qWait(50);workflow.setTheme(0);QTest::qWait(50);
        const auto capture=qEnvironmentVariable("PMG_QML_SIMULATION_CAPTURE");if(!capture.isEmpty())QVERIFY(window->grabWindow().save(capture));
        for(const auto&w:warnings)qWarning()<<w;QCOMPARE(warnings.size(),0);
        imports.closeProject();QTRY_VERIFY(!s->ready());QCOMPARE(s->table()->rowCount(),0);
    }
};
QTEST_MAIN(QmlSimulationTest)
#include "qmlsimulationtest.moc"
