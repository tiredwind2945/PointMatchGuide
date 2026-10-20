#include <QStandardPaths>
#include <QCryptographicHash>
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
#include <QScopeGuard>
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
    static QString dongfang(ProjectFixture &f,bool operationsOnly=false,bool dirty=false){
        QString text=QStringLiteral("DATAFMT--: 事件分类号\t事件类型\t年月日\t时分秒毫秒\t安全级\t电压等级\t实验标志\t输出级\t当前状态值\t当前状态值1\t当前状态值2\t当前浮点值\t当前浮点值1\t当前浮点值2\t当前浮点值3\t事件对象组名\t事件对象名0\t事件对象名1\t事件对象名2\t事件对象名3\t事件文字描述\t确认人\t确认日期\t确认时间\t间隔代码\n");
        for(int type:operationsOnly?QList<int>{16}:QList<int>{16,2006,2010})for(int state:{1,0}){
            QStringList fields;for(int i=0;i<25;++i)fields.append(QString());
            fields[0]=type==16?"6":"2";fields[1]=QString::number(type);fields[2]="20260929";
            fields[3]=type==2010?"101712630":"100000123";fields[6]="0";fields[8]=QString::number(state);
            fields[15]="station-group";fields[16]="backend-point";fields[24]="bay-code";
            fields[type==2010?19:18]=state?"2026-09-29 10:00:00.123":"2026-09-29 10:00:00.223";
            fields[20]=type==16?QStringLiteral("停闪遥信：断路器1"):(type==2010?QStringLiteral("RTUSOE: "):QString())+QStringLiteral("断路器1 ")+(state?QStringLiteral("动作"):QStringLiteral("复归"));
            if(dirty&&type==2010&&state==0)fields[19]="invalid-source";
            text+=fields.join('\t')+'\n';
        }
        return f.write("历史事项表",text.toUtf8());
    }
private slots:
    void initTestCase(){QStandardPaths::setTestModeEnabled(true);QQuickStyle::setStyle("Basic");}
    void dongfangYxImport_data(){QTest::addColumn<bool>("strict");QTest::newRow("log")<<false;QTest::newRow("soe")<<true;}
    void dongfangYxImport(){
        QFETCH(bool,strict);ProjectFixture f;QVERIFY(configure(f));int run=-1;
        if(strict){
            BackendVerificationContext context;context.sourceKind="STATION_SEQUENCE";context.sourceRunId="dongfang-yx";
            context.operatorName="capture-test";
            context.channels={0};context.expectedIoas={7};MappingStore store;store.setDatabase(f.db);QString error;
            context.mappings=store.loadPointMappings(1,&error);QVERIFY(error.isEmpty());
            context.basis={{"points",QJsonArray{QJsonObject{{"ioa",7},{"inverted",false}}}}};
            QVERIFY(BackendVerificationRepository::beginCapture(f.directory.path(),context,run).isEmpty());
            MasterStationYxEvent action{7,true,0,timestamp(),timestamp().addMSecs(10),0,30,3,true,"action"};
            auto reset=action;reset.value=false;reset.sourceTime=timestamp().addMSecs(100);reset.receivedTime=reset.sourceTime.addMSecs(10);
            QVERIFY(BackendVerificationRepository::captureSoe(f.directory.path(),run,action).isEmpty());
            QVERIFY(BackendVerificationRepository::captureSoe(f.directory.path(),run,reset).isEmpty());
            QVERIFY(BackendVerificationRepository::finishCapture(f.directory.path(),run,true,{}).isEmpty());
        }else run=captured(f);
        QVERIFY(run>0);const auto imported=BackendVerificationTask::importLog(f.directory.path(),run,dongfang(f));
        QVERIFY2(imported.error.isEmpty(),qPrintable(imported.error));QCOMPARE(imported.snapshot.history.size(),4);
        QVERIFY(imported.message.contains(QStringLiteral("排除 2")));
        const auto &event=imported.snapshot.history.first();QCOMPARE(event.sourceLine,4);
        QCOMPARE(event.evidence.value("objectId").toString(),QString("backend-point"));
        QCOMPARE(event.evidence.value("bayCode").toString(),QString("bay-code"));
        QVERIFY(event.evidence.value("rawText").toString().contains(QStringLiteral("断路器1 动作")));
        const auto checked=strict?BackendVerificationTask::verifySoe(f.directory.path(),run,1,60,0):BackendVerificationTask::verify(f.directory.path(),run,1,60);
        QVERIFY2(checked.error.isEmpty(),qPrintable(checked.error));QCOMPARE(checked.snapshot.results.size(),strict?2:1);
        for(const auto &result:checked.snapshot.results)QCOMPARE(result.status,QString("PASS"));
        BackendVerificationModel model;model.setSnapshot(checked.snapshot);model.setView(2,{},false);
        QVERIFY(model.details(0).contains(QString("backend-point")));QVERIFY(model.details(0).contains(QStringLiteral("源行号：4")));
        const auto report=f.source.filePath("dongfang.xlsx");QVERIFY(BackendVerificationTask::exportResults(f.directory.path(),run,report).error.isEmpty());
        QXlsx::Document workbook(report);QVERIFY(workbook.load());QVERIFY(workbook.selectSheet(QStringLiteral("后台原始日志")));
        QCOMPARE(workbook.read(2,10).toString(),QString("4"));QVERIFY(workbook.read(2,11).toString().contains(QString("backend-point")));
        const auto rejected=BackendVerificationTask::importLog(f.directory.path(),run,dongfang(f,true));
        QVERIFY(rejected.error.contains(QStringLiteral("历史事项表")));
        const auto after=BackendVerificationRepository::read(f.directory.path(),run);
        QCOMPARE(after.checkRevisionId,checked.snapshot.checkRevisionId);QCOMPARE(after.history.first().evidence,event.evidence);
        if(strict){const auto dirty=BackendVerificationTask::importLog(f.directory.path(),run,dongfang(f,false,true));QVERIFY(dirty.error.contains(QStringLiteral("异常记录")));}
    }
    void immutableSourceDigestRejectsTampering_data(){
        QTest::addColumn<bool>("strict");QTest::newRow("log")<<false;QTest::newRow("soe")<<true;
    }
    void immutableSourceDigestRejectsTampering(){
        QFETCH(bool,strict);ProjectFixture f;QVERIFY(configure(f));int run=-1;QString source;
        if(strict){
            BackendVerificationContext context;context.sourceKind="STATION_SEQUENCE";context.sourceRunId="hash-batch";
            context.operatorName="capture-one";context.channels={0};context.expectedIoas={7};
            MappingStore mappings;mappings.setDatabase(f.db);QString error;context.mappings=mappings.loadPointMappings(1,&error);QVERIFY(error.isEmpty());
            context.basis=QJsonObject::fromVariantMap({{"points",QVariantList{QVariantMap{{"ioa",7},{"inverted",false}}}}});
            QVERIFY(BackendVerificationRepository::beginCapture(f.directory.path(),context,run).isEmpty());
            MasterStationYxEvent action{7,true,0,timestamp(),timestamp().addMSecs(10),0,30,3,true,"action"};
            auto reset=action;reset.value=false;reset.sourceTime=timestamp().addMSecs(100);reset.receivedTime=reset.sourceTime.addMSecs(10);
            QVERIFY(BackendVerificationRepository::captureSoe(f.directory.path(),run,action).isEmpty());
            QVERIFY(BackendVerificationRepository::captureSoe(f.directory.path(),run,reset).isEmpty());
            QVERIFY(BackendVerificationRepository::finishCapture(f.directory.path(),run,true,"completed","capture-one").isEmpty());
            source=f.write("hash-soe.csv",QStringLiteral("序号,等级,发生时间,厂站,间隔,装置,告警对象,告警动作\n1,变位,2026-09-29 10:00:00.123,测试站,间隔1,测控1,断路器1,SOE 合\n2,变位,2026-09-29 10:00:00.223,测试站,间隔1,测控1,断路器1,SOE 分\n").toUtf8());
        }else{run=captured(f);source=csv(f);}
        QVERIFY(run>0);QFile original(source);QVERIFY(original.open(QIODevice::ReadOnly));const auto bytes=original.readAll();original.close();
        const auto imported=BackendVerificationTask::importLog(f.directory.path(),run,source,"importer-one");
        QVERIFY2(imported.error.isEmpty(),qPrintable(imported.error));const auto frozenFile=imported.snapshot.sourceFile;
        QVERIFY(frozenFile!=source);QVERIFY(QFile::exists(frozenFile));
        QCOMPARE(imported.snapshot.sourceSha256,QString::fromLatin1(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex()));
        QCOMPARE(imported.snapshot.historyRevisions.size(),1);QCOMPARE(imported.snapshot.historyRevisions[0].operatorName,QString("importer-one"));
        QVERIFY(!(QFileInfo(frozenFile).permissions()&QFileDevice::WriteOwner));
        const auto verified=strict?BackendVerificationTask::verifySoe(f.directory.path(),run,1.0,60,0,"checker-one")
                                  :BackendVerificationTask::verify(f.directory.path(),run,.5,60,"checker-one");
        QVERIFY2(verified.error.isEmpty(),qPrintable(verified.error));QVERIFY(verified.snapshot.checkRevisionId>0);
        QCOMPARE(verified.snapshot.results.size(),strict?2:1);
        for(const auto &result:verified.snapshot.results)QCOMPARE(result.status,QString("PASS"));
        const int originalCheck=verified.snapshot.checkRevisionId;
        // 模拟应用外部修改：必须先显式改权限，不能把源文件改动当作同一修订。
        QVERIFY(QFile::setPermissions(frozenFile,QFileDevice::ReadOwner|QFileDevice::WriteOwner|QFileDevice::ReadUser|QFileDevice::WriteUser));
        QFile corrupted(frozenFile);QVERIFY(corrupted.open(QIODevice::Append));QCOMPARE(corrupted.write("tampered"),qint64(8));corrupted.close();
        const auto rejected=strict?BackendVerificationTask::verifySoe(f.directory.path(),run,1.0,60,0,"checker-two")
                                 :BackendVerificationTask::verify(f.directory.path(),run,.5,60,"checker-two");
        QVERIFY(rejected.error.contains("SHA-256"));
        const auto preserved=BackendVerificationRepository::read(f.directory.path(),run);QVERIFY2(preserved.error.isEmpty(),qPrintable(preserved.error));
        QCOMPARE(preserved.checkRevisionId,originalCheck);QCOMPARE(preserved.checkRevisions.size(),1);
        QCOMPARE(preserved.checkRevisions[0].operatorName,QString("checker-one"));
        QCOMPARE(preserved.sourceSha256,imported.snapshot.sourceSha256);
        for(const auto &result:preserved.checkRevisions[0].results)QCOMPARE(result.status,QString("PASS"));
        const auto historical=BackendVerificationRepository::readRevision(f.directory.path(),run,originalCheck);
        QVERIFY(historical.error.isEmpty());QCOMPARE(historical.checkRevisionId,originalCheck);
    }
    void historicalCheckIsReadOnlyAndExportable(){
        ProjectFixture fixture;QVERIFY(configure(fixture));const int run=captured(fixture);QVERIFY(run>0);
        const auto firstImport=BackendVerificationTask::importLog(fixture.directory.path(),run,csv(fixture),"importer-one");QVERIFY2(firstImport.error.isEmpty(),qPrintable(firstImport.error));
        const auto first=BackendVerificationTask::verify(fixture.directory.path(),run,.5,60,"checker-one");QVERIFY2(first.error.isEmpty(),qPrintable(first.error));
        const int firstId=first.snapshot.checkRevisionId;QVERIFY(firstId>0);QCOMPARE(first.snapshot.results[0].status,QString("PASS"));
        const auto altered=fixture.write("changed.csv",QStringLiteral("序号,等级,发生时间,厂站,间隔,装置,告警对象,告警动作\n1,变位,2026-09-29 10:00:00.123,测试站,间隔1,测控1,断路器1,SOE 由合到分\n").toUtf8());
        QVERIFY(BackendVerificationTask::importLog(fixture.directory.path(),run,altered,"importer-two").error.isEmpty());
        const auto latest=BackendVerificationTask::verify(fixture.directory.path(),run,.75,30,"checker-two");QVERIFY2(latest.error.isEmpty(),qPrintable(latest.error));
        QVERIFY(latest.snapshot.checkRevisionId>firstId);QCOMPARE(latest.snapshot.results[0].status,QString("SUSPECT"));
        ImportPageState imports;imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));QTRY_VERIFY(imports.hasProject());
        auto *backend=qobject_cast<BackendVerificationState*>(qobject_cast<SimulationPageState*>(imports.simulation())->backend());QTRY_VERIFY(backend->canExport());
        QCOMPARE(backend->revisions().size(),3);QVERIFY(!backend->historical());backend->selectRevision(firstId);QTRY_VERIFY(!backend->busy());
        QVERIFY(backend->historical());QVERIFY(backend->canExport());QVERIFY(!backend->canImport());QVERIFY(!backend->canVerify());
        QCOMPARE(backend->revisionSummary().value("operatorName").toString(),QString("checker-one"));QCOMPARE(backend->revisionSummary().value("sourceEventCount").toInt(),1);
        QCOMPARE(backend->revisionSummary().value("sourceSha256").toString(),first.snapshot.sourceSha256);
        QCOMPARE(backend->table()->data(backend->table()->index(0,0)).toString(),QStringLiteral("一致"));
        backend->importLog(QUrl::fromLocalFile(altered));backend->verify(.1,99);QVERIFY(!backend->busy());
        BackendVerificationContext context;context.sourceKind="STATION_SEQUENCE";context.sourceRunId="unrelated-new-task";
        QVERIFY(!backend->beginSoeCapture(context).isEmpty());
        QCOMPARE(BackendVerificationRepository::read(fixture.directory.path(),run).checkRevisionId,latest.snapshot.checkRevisionId);
        const auto destination=fixture.source.filePath("historical.xlsx");backend->exportResults(QUrl::fromLocalFile(destination));QVERIFY(backend->busy());QTRY_VERIFY(!backend->busy());QVERIFY2(QFileInfo::exists(destination),qPrintable(backend->message()));
        QXlsx::Document book(destination);QVERIFY(book.load());QCOMPARE(book.read(2,1).toString(),QString("PASS"));QVERIFY(book.selectSheet("核对修订台账"));
        QCOMPARE(backend->selectedRevision(),firstId);backend->selectRevision(0);QTRY_VERIFY(!backend->busy());QVERIFY(!backend->historical());
        QCOMPARE(backend->table()->data(backend->table()->index(0,0)).toString(),QStringLiteral("可疑"));
        QCOMPARE(BackendVerificationRepository::read(fixture.directory.path(),run).checkRevisionId,latest.snapshot.checkRevisionId);
    }
    void strictSoeScopeResumeAndMilliseconds(){
        ProjectFixture f;QVERIFY(configure(f));ImportPageState imports;
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));QTRY_VERIFY(imports.hasProject());
        auto *backend=qobject_cast<BackendVerificationState*>(qobject_cast<SimulationPageState*>(imports.simulation())->backend());
        BackendTransport transport;backend->attachTransport(&transport);
        BackendVerificationContext context;context.sourceKind="STATION_SEQUENCE";context.sourceRunId="soe-batch-1";context.operatorName="验收员";
        context.channels={0,1};context.expectedIoas={7};
        MappingStore mappings;mappings.setDatabase(f.db);QString error;context.mappings=mappings.loadPointMappings(1,&error);QVERIFY(error.isEmpty());
        context.basis=QJsonObject::fromVariantMap({{"points",QVariantList{QVariantMap{{"ioa",7},{"inverted",false}}}}});
        QVERIFY2(backend->beginSoeCapture(context).isEmpty(),qPrintable(backend->message()));
        QVERIFY(backend->strictSoe());QVERIFY(backend->capturing());
        const auto eventTime=QDateTime::currentDateTime();
        PointMatchSoeSample sample;sample.ioa=7;sample.value=true;sample.typeId=30;sample.cause=20;
        sample.hasFullTimestamp=true;sample.sourceTime=eventTime;sample.receivedTime=eventTime.addMSecs(10);
        emit transport.soeSampleReceived(sample); // 总召不能补足 SOE。
        sample.cause=3;sample.ioa=8;emit transport.soeSampleReceived(sample);
        sample.ioa=7;sample.channel=3;emit transport.soeSampleReceived(sample);
        QCOMPARE(f.scalar("SELECT COUNT(*) FROM backend_master_yx_event").toInt(),0);
        for(int index=0;index<2;++index)for(int channel=0;channel<2;++channel){
            sample.channel=channel;sample.value=index==0;sample.sourceTime=eventTime.addMSecs(index*100);sample.receivedTime=sample.sourceTime.addMSecs(10);
            emit transport.soeSampleReceived(sample);
        }
        backend->finishSoeCapture(false,"人工中断");QVERIFY(!backend->canImport());
        QTRY_VERIFY(!backend->executing());
        auto snapshot=BackendVerificationRepository::readSoe(f.directory.path(),context.sourceKind,context.sourceRunId);
        QVERIFY(snapshot.error.isEmpty());QCOMPARE(snapshot.state,QString("INTERRUPTED"));QCOMPARE(snapshot.master.size(),4);const int runId=snapshot.runId;
        QVERIFY(backend->beginSoeCapture(context).isEmpty());
        for(int index=2;index<4;++index)for(int channel=0;channel<2;++channel){
            sample.channel=channel;sample.value=index%2==0;sample.sourceTime=eventTime.addMSecs(index*100);sample.receivedTime=sample.sourceTime.addMSecs(10);
            emit transport.soeSampleReceived(sample);
        }
        backend->finishSoeCapture(true,{});QTRY_VERIFY(backend->canImport());
        snapshot=BackendVerificationRepository::readSoe(f.directory.path(),context.sourceKind,context.sourceRunId);
        QCOMPARE(snapshot.runId,runId);QCOMPARE(snapshot.master.size(),8);
        QString text="序号,等级,发生时间,厂站,间隔,装置,告警对象,告警动作\n";
        for(int i=0;i<4;++i)text+=QString("%1,变位,%2,测试站,间隔1,测控1,断路器1,SOE %3\n")
            .arg(i+1).arg(eventTime.addMSecs(i*100+1).toString("yyyy-MM-dd HH:mm:ss.zzz"),i%2==0?QStringLiteral("合"):QStringLiteral("分"));
        backend->importLog(QUrl::fromLocalFile(f.write("soe.csv",text.toUtf8())));QTRY_VERIFY(!backend->busy());QVERIFY2(backend->canVerify(),qPrintable(backend->message()));
        backend->verifySoe(1.0,60,0);QTRY_VERIFY(!backend->busy());
        snapshot=BackendVerificationRepository::readSoe(f.directory.path(),context.sourceKind,context.sourceRunId);
        QCOMPARE(snapshot.checkKind,QString("SOE"));QVERIFY(!snapshot.results.isEmpty());
        for(const auto &result:snapshot.results)QVERIFY(result.status!="PASS");
        backend->verifySoe(1.0,60,1);QTRY_VERIFY(!backend->busy());
        snapshot=BackendVerificationRepository::readSoe(f.directory.path(),context.sourceKind,context.sourceRunId);
        QCOMPARE(snapshot.results.size(),8);for(const auto &result:snapshot.results){QVERIFY2(result.status=="PASS",qPrintable(result.status+" / "+result.note+" / "+result.sourceTime.toString(Qt::ISODateWithMs)+" / "+result.backendTime.toString(Qt::ISODateWithMs)));QCOMPARE(result.deltaMs,1);QVERIFY(result.hasDelta);}
        const auto originalFile=snapshot.sourceFile;
        backend->importLog(QUrl::fromLocalFile(csv(f,true)));QTRY_VERIFY(!backend->busy());
        snapshot=BackendVerificationRepository::readSoe(f.directory.path(),context.sourceKind,context.sourceRunId);
        QCOMPARE(snapshot.sourceFile,originalFile);QCOMPARE(snapshot.results.size(),8);
        for(const auto &result:snapshot.results)QCOMPARE(result.status,QString("PASS"));
        auto changed=context;changed.expectedIoas={8};QVERIFY(!backend->beginSoeCapture(changed).isEmpty());
        const auto other=BackendVerificationRepository::readSoe(f.directory.path(),context.sourceKind,"other-batch");
        QVERIFY(other.error.isEmpty());QVERIFY(other.runId<=0);QVERIFY(other.results.isEmpty());
    }
    void strictSoeZeroEventsAndFailedSave(){
        ProjectFixture f;QVERIFY(configure(f));ImportPageState imports;
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));QTRY_VERIFY(imports.hasProject());
        auto *backend=qobject_cast<BackendVerificationState*>(qobject_cast<SimulationPageState*>(imports.simulation())->backend());
        BackendVerificationContext context;context.sourceKind="STATION_SEQUENCE";context.sourceRunId="empty-soe";context.operatorName="验收员";
        context.channels={0};context.expectedIoas={7};MappingStore mappings;mappings.setDatabase(f.db);context.mappings=mappings.loadPointMappings(1);
        QVERIFY(backend->beginSoeCapture(context).isEmpty());backend->finishSoeCapture(true,{});QTRY_VERIFY(backend->canImport());
        backend->importLog(QUrl::fromLocalFile(csv(f)));QTRY_VERIFY(!backend->busy());backend->verifySoe(1.0,60,0);QTRY_VERIFY(!backend->busy());
        auto snapshot=BackendVerificationRepository::readSoe(f.directory.path(),context.sourceKind,context.sourceRunId);
        QVERIFY(!snapshot.results.isEmpty());for(const auto &result:snapshot.results)QVERIFY(result.status!="PASS");
        context.sourceRunId="failed-soe";QVERIFY(backend->beginSoeCapture(context).isEmpty());
        QSqlQuery query(f.db);QVERIFY(query.exec("CREATE TRIGGER reject_soe BEFORE INSERT ON backend_master_yx_event BEGIN SELECT RAISE(ABORT,'disk failure'); END"));
        BackendTransport transport;backend->attachTransport(&transport);QSignalSpy failed(backend,&BackendVerificationState::captureFailed);
        PointMatchSoeSample sample;sample.ioa=7;sample.value=true;sample.typeId=30;sample.cause=3;
        sample.hasFullTimestamp=true;sample.sourceTime=QDateTime::currentDateTime();sample.receivedTime=sample.sourceTime;emit transport.soeSampleReceived(sample);
        QTRY_COMPARE(failed.size(),1);QVERIFY(backend->persistenceFailed());backend->finishSoeCapture(false,"证据写失败");
        QVERIFY(!backend->capturing());
        for(int i=0;i<100;++i)emit transport.soeSampleReceived(sample);
        QVERIFY(imports.pointMatchBusy());imports.closeProject();QVERIFY(imports.hasProject());
        QVERIFY(query.exec("DROP TRIGGER reject_soe"));backend->retryCaptureSave();QTRY_VERIFY(!backend->executing());QVERIFY(!backend->persistenceFailed());
        snapshot=BackendVerificationRepository::readSoe(f.directory.path(),context.sourceKind,context.sourceRunId);
        QCOMPARE(snapshot.state,QString("INTERRUPTED"));QCOMPARE(snapshot.master.size(),1);QVERIFY(!backend->canVerify());
    }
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
        engine.resume();emit transport.yxReceived(7,false,0,{});QTRY_VERIFY(!engine.isRunning());QTRY_VERIFY(backend->canImport());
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
    void captureBatchIsAtomicAndChecksFrozenScope(){
        ProjectFixture f;QVERIFY(configure(f));
        BackendVerificationContext context;context.sourceKind="STATION_SEQUENCE";context.sourceRunId="batch-atomic";
        context.operatorName="capture-test";context.channels={0};context.expectedIoas={7};
        int run=-1;QVERIFY(BackendVerificationRepository::beginCapture(f.directory.path(),context,run).isEmpty());
        BackendCaptureWrite request;request.directory=f.directory.path();request.runId=run;request.strict=true;
        request.operatorName=context.operatorName;
        MasterStationYxEvent event{7,true,0,timestamp(),timestamp().addMSecs(10)};
        request.events={event,event};request.events[1].ioa=8;
        QVERIFY(!BackendVerificationRepository::writeCapture(request).error.isEmpty());
        QCOMPARE(f.scalar("SELECT COUNT(*) FROM backend_master_yx_event").toInt(),0);
        request.events.fill(event,256);
        QSqlQuery q(f.db);QVERIFY(q.exec("CREATE TRIGGER reject_batch_middle BEFORE INSERT ON backend_master_yx_event WHEN NEW.event_index=130 BEGIN SELECT RAISE(ABORT,'write failure'); END"));
        QVERIFY(!BackendVerificationRepository::writeCapture(request).error.isEmpty());
        QCOMPARE(f.scalar("SELECT COUNT(*) FROM backend_master_yx_event").toInt(),0);
        QVERIFY(q.exec("DROP TRIGGER reject_batch_middle"));
        request.finish=true;request.completed=true;
        const auto written=BackendVerificationRepository::writeCapture(request);
        QVERIFY(written.error.isEmpty());QVERIFY(written.startedAt.isValid());QVERIFY(written.finishedAt.isValid());
        const auto snapshot=BackendVerificationRepository::readSoe(f.directory.path(),context.sourceKind,context.sourceRunId);
        QCOMPARE(snapshot.master.size(),256);QCOMPARE(snapshot.state,QString("CAPTURED"));
        QCOMPARE(snapshot.startedAt,written.startedAt);QCOMPARE(snapshot.finishedAt,written.finishedAt);
        QVERIFY(!BackendVerificationRepository::writeCapture(request).error.isEmpty());
        QCOMPARE(f.scalar("SELECT COUNT(*) FROM backend_master_yx_event").toInt(),256);
    }
    void captureBurstKeepsProtectionUntilSaved(){
        ProjectFixture f;QVERIFY(configure(f));ImportPageState imports;
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));QTRY_VERIFY(imports.hasProject());
        auto *backend=qobject_cast<BackendVerificationState*>(qobject_cast<SimulationPageState*>(imports.simulation())->backend());
        BackendVerificationContext context;context.sourceKind="STATION_SEQUENCE";context.sourceRunId="burst";
        context.operatorName="capture-test";context.channels={0};context.expectedIoas={7};
        QVERIFY(backend->beginSoeCapture(context).isEmpty());backend->filter(1,"GOOD",false);
        QSignalSpy resets(backend->table(),&QAbstractItemModel::modelReset);
        BackendTransport transport;backend->attachTransport(&transport);
        PointMatchSoeSample sample;sample.ioa=7;sample.cause=3;sample.typeId=30;sample.value=true;
        sample.hasFullTimestamp=true;sample.sourceTime=timestamp();sample.receivedTime=timestamp().addMSecs(10);
        for(int i=0;i<512;++i)emit transport.soeSampleReceived(sample);
        backend->finishSoeCapture(true,{});QVERIFY(backend->executing());QVERIFY(!backend->canImport());
        imports.closeProject();QVERIFY(imports.hasProject());
        QTRY_VERIFY(!backend->executing());QVERIFY(backend->canImport());
        QCOMPARE(backend->table()->rowCount(),512);QCOMPARE(resets.size(),0);
        const auto snapshot=BackendVerificationRepository::readSoe(f.directory.path(),context.sourceKind,context.sourceRunId);
        QCOMPARE(snapshot.master.size(),512);QCOMPARE(snapshot.state,QString("CAPTURED"));
    }
    void captureWriteLockKeepsGuiResponsive(){
        ProjectFixture f;QVERIFY(configure(f));ImportPageState imports;
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));QTRY_VERIFY(imports.hasProject());
        auto *backend=qobject_cast<BackendVerificationState*>(qobject_cast<SimulationPageState*>(imports.simulation())->backend());
        BackendVerificationContext context;context.sourceKind="STATION_SEQUENCE";context.sourceRunId="locked-capture";
        context.operatorName="capture-test";context.channels={0};context.expectedIoas={7};
        QVERIFY(backend->beginSoeCapture(context).isEmpty());
        QSqlQuery q(f.db);QVERIFY(q.exec("BEGIN IMMEDIATE"));auto unlock=qScopeGuard([&]{q.exec("ROLLBACK");});
        BackendTransport transport;backend->attachTransport(&transport);
        PointMatchSoeSample sample;sample.ioa=7;sample.cause=3;sample.typeId=30;
        sample.sourceTime=timestamp();sample.receivedTime=timestamp().addMSecs(10);
        for(int i=0;i<8;++i){sample.value=i%2;emit transport.soeSampleReceived(sample);}
        backend->finishSoeCapture(false,"人工结束");
        bool heartbeat=false;QTimer::singleShot(0,this,[&]{heartbeat=true;});QTRY_VERIFY(heartbeat);
        QVERIFY(backend->executing());imports.closeProject();QVERIFY(imports.hasProject());
        QTRY_VERIFY(backend->persistenceFailed());QVERIFY(!backend->capturing());
        QCOMPARE(f.scalar("SELECT COUNT(*) FROM backend_master_yx_event").toInt(),0);
        emit transport.soeSampleReceived(sample);
        QVERIFY(q.exec("ROLLBACK"));unlock.dismiss();backend->retryCaptureSave();
        QTRY_VERIFY(!backend->executing());
        const auto snapshot=BackendVerificationRepository::readSoe(f.directory.path(),context.sourceKind,context.sourceRunId);
        QCOMPARE(snapshot.state,QString("INTERRUPTED"));QCOMPARE(snapshot.master.size(),8);
        for(int i=0;i<8;++i)QCOMPARE(snapshot.master[i].value,bool(i%2));
    }
    void captureOverflowFreezesReception(){
        ProjectFixture f;QVERIFY(configure(f));ImportPageState imports;
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));QTRY_VERIFY(imports.hasProject());
        auto *backend=qobject_cast<BackendVerificationState*>(qobject_cast<SimulationPageState*>(imports.simulation())->backend());
        BackendVerificationContext context;context.sourceKind="STATION_SEQUENCE";context.sourceRunId="overflow-capture";
        context.operatorName="capture-test";context.channels={0};context.expectedIoas={7};
        QVERIFY(backend->beginSoeCapture(context).isEmpty());
        BackendTransport transport;backend->attachTransport(&transport);
        PointMatchSoeSample sample;sample.ioa=7;sample.cause=3;sample.typeId=30;
        sample.sourceTime=timestamp();sample.receivedTime=timestamp().addMSecs(10);
        for(int i=0;i<16385;++i)emit transport.soeSampleReceived(sample);
        QVERIFY(backend->persistenceFailed());QVERIFY(!backend->capturing());
        for(int i=0;i<1000;++i)emit transport.soeSampleReceived(sample);
        backend->retryCaptureSave();QTRY_VERIFY_WITH_TIMEOUT(!backend->executing(),15000);
        const auto snapshot=BackendVerificationRepository::readSoe(f.directory.path(),context.sourceKind,context.sourceRunId);
        QCOMPARE(snapshot.state,QString("INTERRUPTED"));QCOMPARE(snapshot.master.size(),16385);
    }
    void captureModelAppendsOnlyMatchingRows(){
        BackendVerificationSnapshot snapshot;snapshot.runId=1;snapshot.state="RUNNING";
        BackendVerificationModel model;QAbstractItemModelTester tester(&model,QAbstractItemModelTester::FailureReportingMode::QtTest);
        model.setSnapshot(snapshot);model.setView(1,"GOOD",false);
        QSignalSpy resets(&model,&QAbstractItemModel::modelReset);
        MasterStationYxEvent event{730013,true,0,timestamp(),timestamp()};
        for(int i=0;i<400;++i){
            event.quality=i%2?0x80:0;snapshot.master.append(event);
            model.appendCapture(snapshot,{event});
        }
        QCOMPARE(resets.size(),0);QCOMPARE(model.rowCount(),200);
        QVERIFY(model.details(0).contains("104 IOA：730013"));
        model.setView(1,"730013",false);QCOMPARE(model.rowCount(),0);
        model.setView(1,"",false);QCOMPARE(model.rowCount(),400);
        snapshot.state="CAPTURED";model.appendCapture(snapshot,{});
        QVERIFY(model.details(0).contains("CAPTURED"));
        model.setView(0,"",false);QCOMPARE(model.rowCount(),0);
    }
    void modelAndQml(){
        ProjectFixture f;QVERIFY(configure(f));int id=captured(f);QVERIFY(id>0);QVERIFY(BackendVerificationTask::importLog(f.directory.path(),id,csv(f)).error.isEmpty());auto verified=BackendVerificationTask::verify(f.directory.path(),id,.5,60);QVERIFY(verified.error.isEmpty());
        BackendVerificationModel model;QAbstractItemModelTester tester(&model,QAbstractItemModelTester::FailureReportingMode::QtTest);model.setSnapshot(verified.snapshot);QCOMPARE(model.rowCount(),1);model.setView(0,"",true);QCOMPARE(model.rowCount(),0);model.setView(1,"7",false);QCOMPARE(model.rowCount(),0);model.setView(1,"GOOD",false);QCOMPARE(model.rowCount(),1);QVERIFY(model.details(0).contains("104 IOA"));
        ImportPageState imports;WorkflowState workflow;imports.openProject(QUrl::fromLocalFile(f.directory.path()));auto*s=qobject_cast<SimulationPageState*>(imports.simulation());auto*b=qobject_cast<BackendVerificationState*>(s->backend());QTRY_VERIFY(b->canExport());ProjectStore files;files.setDatabase(f.db);QVERIFY(files.saveProjectFile(4,"1","master.xlsx",f.master())>0);imports.refresh();QTRY_VERIFY(!imports.busy());workflow.setNavigation(imports.workflowNavigation());QTRY_VERIFY(workflow.canEnter(3));workflow.setCurrentPage(3);
        QQmlApplicationEngine engine;QList<QQmlError>warnings;connect(&engine,&QQmlApplicationEngine::warnings,this,[&](const QList<QQmlError>&w){warnings+=w;});engine.setInitialProperties({{"imports",QVariant::fromValue(&imports)},{"workflow",QVariant::fromValue(&workflow)}});engine.load(QUrl("qrc:/qml/workflowshell.qml"));QVERIFY(!engine.rootObjects().isEmpty());
        auto *window=qobject_cast<QQuickWindow*>(engine.rootObjects().first());QVERIFY(window);window->resize(1920,1000);QTest::qWait(100);
        std::function<QObject*(QObject*)> find=[&](QObject*o)->QObject*{if(o->objectName()=="btn_simulation_backend")return o;for(auto*c:o->children())if(auto*r=find(c))return r;if(auto*i=qobject_cast<QQuickItem*>(o))for(auto*c:i->childItems())if(auto*r=find(c))return r;return nullptr;};
        auto*button=find(window);QVERIFY(button);QVERIFY(!qobject_cast<QQuickItem*>(button)->isVisible());QCOMPARE(workflow.currentPage(),3);
        workflow.setTheme(2);QTest::qWait(30);workflow.setTheme(0);QTest::qWait(30);
        const auto capture=qEnvironmentVariable("PMG_QML_BACKEND_CAPTURE");if(!capture.isEmpty())QVERIFY(window->grabWindow().save(capture));
        for(const auto&w:warnings)qWarning()<<w;QCOMPARE(warnings.size(),0);
        imports.closeProject();QTRY_VERIFY(!b->canImport());
    }
};
QTEST_MAIN(QmlBackendVerificationTest)
#include "qmlbackendverificationtest.moc"
