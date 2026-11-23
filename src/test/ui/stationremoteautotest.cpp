#include "test/projectdata/qmlimportfixture.h"
#include "pointmatch/stationremotecheck/core/stationautoyx.h"
#include "pointmatch/stationremotecheck/core/backendverifier.h"
#include "pointmatch/stationremotecheck/store/stationautorepository.h"
#include "pointmatch/stationremotecheck/store/backendverificationrepository.h"
#include "pointmatch/report/pointmatchreportreader.h"
#include "pointmatch/report/pointmatchreportbuilder.h"
#include "ui/qml/states/importpagestate.h"
#include "ui/qml/states/simulationpagestate.h"
#include "ui/qml/states/networkpagestate.h"
#include "ui/qml/states/stationremoteautostate.h"
#include "ui/qml/states/backendverificationstate.h"
#include "ui/qml/states/workflowstate.h"
#include "ui/qml/states/reportpagestate.h"
#include "report/reportexcelwriter.h"
#include "report/reportpdfwriter.h"
#include "store/configuration/pointmatchconfigstore.h"
#include "store/configuration/channelconfigstore.h"
#include "store/metadata/reacceptancestore.h"
#include "store/metadata/projectdatabase.h"
#include "logging/logconfiguration.h"
#include <powercomm/logging/LogManager.h>
#include <QStandardPaths>
#include <QQuickStyle>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlProperty>
#include <QQuickWindow>
#include <QQuickItem>
#include <QSignalSpy>
#include <QAbstractItemModelTester>
#include <QClipboard>
#include <QStyleHints>
#include <QTimeZone>
#include <QSettings>
#include <QLockFile>
#include <limits>

class AutoTransport final : public PointMatchTransport {
public:
    bool online=true,feedback=true,ack=true,gi=true,giSuccess=true,cancelAck=true;
    bool connected104=true,server=true,receiver=true;
    bool useStationReceivers=false;
    QSet<QString> stationSessions{QStringLiteral("remote"),QStringLiteral("backend")};
    QSet<int> disconnectedChannels;
    QSet<QString> inverted;
    QSet<QString> blockedOutputs;
    bool requireRegisteredReferences=false;
    QSet<QString> registeredReferences;
    QSet<QString> unreadableReferences;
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
    QVariantList stationReceiverSnapshot()const override{
        if(!useStationReceivers)return {};
        QVariantList result;for(const auto &name:{QStringLiteral("remote"),QStringLiteral("backend")})
            result.append(QVariantMap{{"name",name},{"connected",stationSessions.contains(name)}});
        return result;
    }
    QString stationReceiverIssue(const QVariantList &snapshot)const override{
        if(!useStationReceivers)return PointMatchTransport::stationReceiverIssue(snapshot);
        QStringList issues;
        for(const auto &entry:snapshot){const auto item=entry.toMap();const auto name=item.value("name").toString();
            if(!item.value("connected").toBool() || !stationSessions.contains(name))
                issues.append((name=="remote"?QStringLiteral("remote 远动机"):QStringLiteral("backend 监控后台"))+QStringLiteral(" MMS 未接入"));}
        return issues.join(QStringLiteral("；"));
    }
    bool is61850PointReady(const QString &ref,int)const override{return online && (!requireRegisteredReferences || registeredReferences.contains(ref));}
    bool readYXValue(const QString &ref,bool &value)const override{value=values.value(ref);return is61850PointReady(ref,1) && !unreadableReferences.contains(ref);}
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
    void cancelUpdate(quint64 id)override{if(cancelAck)QTimer::singleShot(0,this,[this,id]{emit updateFinished(id,UpdateResult::Cancelled);});}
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
        for(const auto &p:snapshot.masterRows)if(p.scdPointId>0){transport.addresses[p.scdReference]=p.masterIoa;
            if(p.rcdNegative==1 && !snapshot.selectedChildren.value(p.masterPointId))transport.inverted.insert(p.scdReference);}
    }
    static bool configureComposite(ProjectFixture &fixture, bool invalidFirst=false, bool alternateFirst=false){
        if(!configure(fixture))return false;
        QSqlQuery query(fixture.db);
        if(!query.exec("DELETE FROM master_point WHERE master_point_no=7"))return false;
        const int parent=fixture.scalar("SELECT id FROM rcd_point WHERE point_type=1 AND point_no=3").toInt();
        query.prepare("DELETE FROM point_mapping WHERE rcd_point_id=?");query.addBindValue(parent);
        if(!query.exec())return false;
        query.prepare("UPDATE rcd_point SET reference='DST/combined', negative=1 WHERE id=?");query.addBindValue(parent);
        if(!query.exec())return false;
        IedStore ieds;ieds.setDatabase(fixture.db);const auto targets=ieds.loadAllScdPoints();
        if(targets.size()!=2)return false;
        PointTableStore points;points.setDatabase(fixture.db);
        auto firstReference=targets[1].reference;if(alternateFirst)firstReference.replace("stVal","general");
        // Insert out of sequence to prove that default selection follows the source order.
        return points.saveRcdMergedMember(1,parent,20,targets[0].reference,false,"第二子信号")>0
            && points.saveRcdMergedMember(1,parent,10,invalidFirst?QString("MISSING/Ind.stVal"):firstReference,false,"第一子信号")>0;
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
    void initTestCase(){
        QStandardPaths::setTestModeEnabled(true);QQuickStyle::setStyle("Basic");
        QCoreApplication::setOrganizationName(QStringLiteral("PointMatchGuideTests"));
        static QTemporaryDir settingsDirectory;QVERIFY(settingsDirectory.isValid());
        QSettings::setPath(QSettings::NativeFormat,QSettings::UserScope,settingsDirectory.path());
    }
    void automaticVersionReacceptance_data(){
        QTest::addColumn<int>("fileType");QTest::addColumn<int>("sequenceVersion");
        QTest::newRow("SCD-v2")<<1<<2;QTest::newRow("RCD-v2")<<2<<2;QTest::newRow("master-v2")<<4<<2;
        QTest::newRow("SCD-v3")<<1<<3;QTest::newRow("RCD-v3")<<2<<3;QTest::newRow("master-v3")<<4<<3;
    }
    void automaticVersionReacceptance(){
        QFETCH(int,fileType);QFETCH(int,sequenceVersion);ProjectFixture fixture;QVERIFY(configure(fixture));
        const auto directory=fixture.directory.path();
        const auto log=fixture.write("reacceptance-log.csv","evidence");QVERIFY(!log.isEmpty());
        BackendVerificationStore store;store.setDatabase(fixture.db);
        auto createRun=[&](bool complete){
            const auto basis=StationRemoteCheckRepository::read(directory);
            if(!basis.error.isEmpty())return -1;
            PointMappingRecord mapping;for(const auto &p:basis.masterRows)if(p.scdPointId>0){mapping=p;break;}
            if(mapping.masterPointId<=0)return -1;
            BackendVerificationContext context;context.sourceKind="STATION_AUTO_YX";context.sourceRunId=QUuid::createUuid().toString();
            context.operatorName="tester";context.channels={0};context.mappings={mapping};context.expectedIoas={quint32(mapping.masterIoa)};
            QJsonArray files;for(const auto &file:basis.files)files.append(QJsonObject::fromVariantMap(file.toMap()));
            context.basis={{"files",files},{"outputSequence","0-1-0"},{"sequenceVersion",sequenceVersion},{"points",QJsonArray{QJsonObject{{"masterId",mapping.masterPointId}}}}};
            const int run=store.beginRun(1,context);if(run<=0)return -1;
            const QStringList stages=sequenceVersion>=3?QStringList{"INIT","ACTION","RESET"}:QStringList{"INIT","BASELINE","ACTION","RESET","FINAL"};
            for(const auto &stage:stages){
                if(!complete && stage==stages.last())continue;
                StationAutoYxResult result;result.masterId=mapping.masterPointId;result.stage=stage;result.status="PASS";
                if(!store.appendAutomaticResult(run,StationAutoRepository::resultJson(result),"tester"))return -1;
            }
            if(!store.finishCapture(run,true,"complete"))return -1;
            if(!BackendVerificationRepository::replaceHistory(directory,run,{},log).isEmpty())return -1;
            return run;
        };
        auto verify=[&](int run,bool both){
            const auto snapshot=store.loadMetadata(run);if(snapshot.context.mappings.isEmpty())return QStringLiteral("missing mapping");
            BackendVerifyResult action;action.ioa=snapshot.context.mappings.first().masterIoa;action.channel=0;action.stage="ACTION";action.status="PASS";
            auto reset=action;reset.stage="RESET";
            return BackendVerificationRepository::replaceResults(directory,run,both?QVector<BackendVerifyResult>{action,reset}:QVector<BackendVerifyResult>{action});
        };
        const int oldRun=createRun(true);QVERIFY(oldRun>0);QVERIFY2(verify(oldRun,true).isEmpty(),"old verification failed");
        QCOMPARE(fixture.scalar("SELECT COUNT(*) FROM station_auto_acceptance WHERE status='PASS'").toInt(),1);
        const auto source=fileType==1?fixture.scd():fileType==2?fixture.rcd():fixture.source.filePath("auto-master.xlsx");
        auto preview=EngineeringImportTask::prepare(directory,source,fileType);
        QVERIFY2(preview.isValid(),qPrintable(preview.error));
        QSqlQuery q(fixture.db);QVERIFY(q.exec("CREATE TRIGGER fail_auto_task BEFORE INSERT ON reacceptance_task WHEN NEW.source='station_auto' BEGIN SELECT RAISE(ABORT,'injected'); END"));
        const int filesBefore=fixture.scalar("SELECT COUNT(*) FROM project_file").toInt();
        auto failedImport=EngineeringImportTask::commit(preview.prepared,fileType==1?QVector<int>{0,1}:QVector<int>{},fileType==4?QVector<int>{0,0,0}:QVector<int>{0,0,0,0});
        QVERIFY(!failedImport.committed);QCOMPARE(fixture.scalar("SELECT COUNT(*) FROM project_file").toInt(),filesBefore);
        QVERIFY(q.exec("DROP TRIGGER fail_auto_task"));preview=EngineeringImportTask::prepare(directory,source,fileType);QVERIFY2(preview.isValid(),qPrintable(preview.error));
        const auto imported=EngineeringImportTask::commit(preview.prepared,fileType==1?QVector<int>{0,1}:QVector<int>{},fileType==4?QVector<int>{0,0,0}:QVector<int>{0,0,0,0});
        QVERIFY2(imported.committed,qPrintable(imported.error));
        QCOMPARE(fixture.scalar("SELECT COUNT(*) FROM reacceptance_task WHERE source='station_auto' AND status='PENDING'").toInt(),1);
        QVERIFY(verify(oldRun,true).isEmpty());
        QCOMPARE(fixture.scalar("SELECT status FROM reacceptance_task WHERE source='station_auto'").toString(),QString("PENDING"));
        const int incomplete=createRun(false);QVERIFY(incomplete>oldRun);QVERIFY(verify(incomplete,true).isEmpty());
        QCOMPARE(fixture.scalar("SELECT status FROM reacceptance_task WHERE source='station_auto'").toString(),QString("PENDING"));
        const int current=createRun(true);QVERIFY(current>incomplete);QVERIFY(verify(current,false).isEmpty());
        QCOMPARE(fixture.scalar("SELECT status FROM reacceptance_task WHERE source='station_auto'").toString(),QString("FAIL"));
        QVERIFY(q.exec("CREATE TRIGGER fail_auto_evidence BEFORE INSERT ON station_auto_acceptance BEGIN SELECT RAISE(ABORT,'injected'); END"));
        const int checks=fixture.scalar("SELECT COUNT(*) FROM backend_check_revision").toInt();
        QVERIFY(!verify(current,true).isEmpty());QCOMPARE(fixture.scalar("SELECT COUNT(*) FROM backend_check_revision").toInt(),checks);
        QCOMPARE(fixture.scalar("SELECT status FROM reacceptance_task WHERE source='station_auto'").toString(),QString("FAIL"));
        QVERIFY(q.exec("DROP TRIGGER fail_auto_evidence"));QVERIFY(verify(current,true).isEmpty());
        QCOMPARE(fixture.scalar("SELECT status FROM reacceptance_task WHERE source='station_auto'").toString(),QString("PASS"));
        QString error;const auto tasks=ReacceptanceStore::tasks(fixture.db,&error);QVERIFY2(error.isEmpty(),qPrintable(error));QVERIFY(!tasks.isEmpty());
        { ProjectDatabase reopened(directory,true);QVERIFY2(reopened.error().isEmpty(),qPrintable(reopened.error()));
          const auto persisted=ReacceptanceStore::tasks(reopened.database(),&error);QVERIFY2(error.isEmpty(),qPrintable(error));
          QCOMPARE(persisted.first().toMap().value("status").toString(),QString("PASS")); }
        const auto checkBefore=store.loadMetadata(current).checkRevisionId;
        QVERIFY(q.exec("CREATE TRIGGER fail_auto_invalidate BEFORE UPDATE ON reacceptance_task WHEN OLD.source='station_auto' BEGIN SELECT RAISE(ABORT,'injected'); END"));
        QVERIFY(!BackendVerificationRepository::replaceHistory(directory,current,{},log).isEmpty());
        QCOMPARE(store.loadMetadata(current).checkRevisionId,checkBefore);
        QCOMPARE(fixture.scalar("SELECT status FROM reacceptance_task WHERE source='station_auto'").toString(),QString("PASS"));
        QVERIFY(q.exec("DROP TRIGGER fail_auto_invalidate"));
        QVERIFY(BackendVerificationRepository::replaceHistory(directory,current,{},log).isEmpty());
        QCOMPARE(fixture.scalar("SELECT status FROM reacceptance_task WHERE source='station_auto'").toString(),QString("PENDING"));
        QVERIFY(!q.exec("UPDATE station_auto_acceptance SET status='FAIL'"));QVERIFY(!q.exec("DELETE FROM station_auto_acceptance"));
    }
    void startHintListsAllMissingConnections_data(){
        QTest::addColumn<bool>("connected104");QTest::addColumn<bool>("server");QTest::addColumn<bool>("receiver");
        QTest::addColumn<int>("channelCount");QTest::addColumn<int>("disconnectedChannel");
        QTest::addColumn<QStringList>("expected");QTest::addColumn<QStringList>("absent");
        QTest::newRow("both-disconnected")<<false<<false<<false<<1<<-1
            <<QStringList{"104 通道未连接","61850 服务未启动"}<<QStringList{"接收方未接入"};
        QTest::newRow("104-only-disconnected")<<false<<true<<true<<1<<-1
            <<QStringList{"104 通道未连接"}<<QStringList{"61850"};
        QTest::newRow("61850-only-stopped")<<true<<false<<false<<1<<-1
            <<QStringList{"61850 服务未启动"}<<QStringList{"104","接收方未接入"};
        QTest::newRow("receiver-missing")<<true<<true<<false<<1<<-1
            <<QStringList{"61850 接收方未接入"}<<QStringList{"104","服务未启动"};
        QTest::newRow("104-and-receiver-missing")<<false<<true<<false<<1<<-1
            <<QStringList{"104 通道未连接","61850 接收方未接入"}<<QStringList{"服务未启动"};
        QTest::newRow("partially-connected")<<true<<true<<true<<2<<1
            <<QStringList{"104 通道未全部连接"}<<QStringList{"61850"};
        QTest::newRow("no-enabled-104")<<true<<true<<true<<0<<-1
            <<QStringList{"未配置启用的网关机 104 通道"}<<QStringList{"61850"};
        QTest::newRow("no-enabled-104-and-server-stopped")<<true<<false<<false<<0<<-1
            <<QStringList{"未配置启用的网关机 104 通道","61850 服务未启动"}<<QStringList{"接收方未接入"};
        QTest::newRow("all-ready")<<true<<true<<true<<2<<-1<<QStringList{}<<QStringList{};
    }
    void startHintListsAllMissingConnections(){
        QFETCH(bool,connected104);QFETCH(bool,server);QFETCH(bool,receiver);
        QFETCH(int,channelCount);QFETCH(int,disconnectedChannel);QFETCH(QStringList,expected);QFETCH(QStringList,absent);
        ProjectFixture fixture;QVERIFY(configure(fixture));AutoTransport transport;
        bind(transport,StationRemoteCheckRepository::read(fixture.directory.path()));
        ImportPageState imports(nullptr,nullptr,nullptr,nullptr,&transport);
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        auto *automatic=qobject_cast<SimulationPageState*>(imports.simulation())->automaticState();
        QTRY_VERIFY(automatic->canStart());
        transport.connected104=connected104;transport.server=server;transport.receiver=receiver;transport.participating.clear();
        for(int channel=0;channel<channelCount;++channel)transport.participating.append(channel);
        if(disconnectedChannel>=0)transport.disconnectedChannels.insert(disconnectedChannel);
        emit transport.channelStateChanged();
        const auto hint=automatic->startHint();
        QCOMPARE(automatic->canStart(),expected.isEmpty());
        for(const auto &text:expected)QVERIFY2(hint.contains(text),qPrintable(hint));
        for(const auto &text:absent)QVERIFY2(!hint.contains(text),qPrintable(hint));
        if(expected.isEmpty())QVERIFY(hint.isEmpty());
        else{
            QVERIFY(hint.contains("通道建立"));automatic->start(10);
            QVERIFY(!automatic->busy());QCOMPARE(automatic->message(),hint);
        }
        QCOMPARE(transport.updates,0);
    }
    void startTooltipTracksEachStationMmsReceiver(){
        ProjectFixture fixture;QVERIFY(configure(fixture));AutoTransport transport;transport.useStationReceivers=true;
        bind(transport,StationRemoteCheckRepository::read(fixture.directory.path()));
        ImportPageState imports(nullptr,nullptr,nullptr,nullptr,&transport);WorkflowState workflow;
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        auto *automatic=qobject_cast<SimulationPageState*>(imports.simulation())->automaticState();
        QTRY_VERIFY(automatic->canStart());workflow.setNavigation(imports.workflowNavigation());workflow.setCurrentPage(3);
        QQmlApplicationEngine engine;engine.setInitialProperties({{"imports",QVariant::fromValue(&imports)},{"workflow",QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml"));QVERIFY(!engine.rootObjects().isEmpty());
        auto *window=qobject_cast<QQuickWindow*>(engine.rootObjects().first());QVERIFY(window);window->resize(1440,900);QTest::qWait(100);
        auto *start=find(window->contentItem(),"btn_simulation_start");QVERIFY(start);QTRY_VERIFY(start->isVisible() && start->width()>0);
        auto *tip=window->findChild<QObject*>("tip_btn_simulation_start");QVERIFY(tip);
        transport.stationSessions.remove("backend");emit transport.channelStateChanged();
        QTRY_VERIFY(!start->isEnabled());
        QTest::mouseMove(window,start->mapToScene(QPointF(start->width()/2,start->height()/2)).toPoint());
        QTRY_VERIFY(tip->property("visible").toBool());
        auto text=tip->property("text").toString();QCOMPARE(text,automatic->startHint());
        QVERIFY(text.contains("监控后台"));QVERIFY(!text.contains("远动机"));
        transport.stationSessions={"backend"};emit transport.channelStateChanged();
        QTRY_VERIFY(tip->property("text").toString().contains("远动机"));
        QVERIFY(!tip->property("text").toString().contains("监控后台"));
        transport.stationSessions.clear();emit transport.channelStateChanged();
        QTRY_VERIFY(tip->property("text").toString().contains("监控后台"));
        QVERIFY(tip->property("text").toString().contains("远动机"));
        transport.connected104=false;emit transport.channelStateChanged();
        QTRY_VERIFY(tip->property("text").toString().contains("104 通道未连接"));
        QVERIFY(tip->property("text").toString().contains("监控后台"));
        QVERIFY(tip->property("text").toString().contains("远动机"));
        transport.connected104=true;transport.stationSessions={"remote","backend"};emit transport.channelStateChanged();
        QTRY_VERIFY(start->isEnabled());QTRY_VERIFY(tip->property("text").toString().isEmpty());
        transport.requireRegisteredReferences=true;emit transport.channelStateChanged();
        QTRY_VERIFY(!start->isEnabled());QTRY_VERIFY(tip->property("text").toString().contains("目标 IED"));
        transport.requireRegisteredReferences=false;emit transport.channelStateChanged();
        QTRY_VERIFY(start->isEnabled());QTRY_VERIFY(tip->property("text").toString().isEmpty());
        QCOMPARE(transport.updates,0);
    }
    void startRequiresAtLeastOneReadableTarget(){
        ProjectFixture fixture;QVERIFY(configure(fixture));const auto snapshot=StationRemoteCheckRepository::read(fixture.directory.path());
        AutoTransport transport;bind(transport,snapshot);transport.requireRegisteredReferences=true;
        ImportPageState imports(nullptr,nullptr,nullptr,nullptr,&transport);
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        auto *automatic=qobject_cast<SimulationPageState*>(imports.simulation())->automaticState();
        QTRY_VERIFY(automatic->ready());QVERIFY(!automatic->canStart());
        QVERIFY(automatic->startHint().contains("目标 IED"));
        automatic->start(10);QCOMPARE(transport.updates,0);QVERIFY(!automatic->busy());
        const auto prepared=StationAutoYx::prepare(snapshot.masterRows,nullptr,snapshot.selectedChildren);
        QString ref;for(const auto &point:prepared)if(point.error.isEmpty()){ref=point.mapping.scdReference;break;}
        QVERIFY(!ref.isEmpty());transport.registeredReferences.insert(ref);emit transport.channelStateChanged();
        QVERIFY(automatic->canStart());
        transport.unreadableReferences.insert(ref);emit transport.channelStateChanged();
        QVERIFY(!automatic->canStart());QVERIFY(automatic->startHint().contains("无法读取"));
        transport.connected104=false;emit transport.channelStateChanged();
        QVERIFY(automatic->startHint().contains("104 通道未连接"));
        transport.connected104=true;transport.unreadableReferences.clear();emit transport.channelStateChanged();
        QVERIFY(automatic->canStart());QCOMPARE(transport.updates,0);
    }
    void tableColumnsKeepExecutionTimeAndOmitIoa(){
        StationAutoRow row;row.mapping=point(1);row.time="2026-10-19 15:20:30";
        StationAutoModel model;model.load({row});
        QStringList headers;for(int column=0;column<model.columnCount();++column)
            headers.append(model.headerData(column,Qt::Horizontal).toString());
        QVERIFY(!headers.contains("104 IOA"));QVERIFY(headers.contains("最近执行时间"));
        QCOMPARE(model.data(model.index(0,StationAutoModel::Time)).toString(),row.time);
        QCOMPARE(model.data(model.index(0,StationAutoModel::Child)).toString(),QStringLiteral("无子信号"));
        row.choices={QVariantMap{{"text","子信号 A"}}};model.load({row});
        QCOMPARE(model.data(model.index(0,StationAutoModel::Child)).toString(),QStringLiteral("未选择"));
        row.childName="子信号 A";model.load({row});
        QCOMPARE(model.data(model.index(0,StationAutoModel::Child)).toString(),row.childName);
    }
    void liveValuesResetOnConnectionAndIgnoreInterrogation(){
        ProjectFixture fixture;QVERIFY(configure(fixture));const auto snapshot=StationRemoteCheckRepository::read(fixture.directory.path());
        AutoTransport transport;bind(transport,snapshot);transport.participating={0,1};transport.connected104=false;
        ImportPageState imports(nullptr,nullptr,nullptr,nullptr,&transport);
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        auto *automatic=qobject_cast<SimulationPageState*>(imports.simulation())->automaticState();
        QTRY_VERIFY(automatic->ready());auto *table=automatic->table();QCOMPARE(table->rowCount(),3);
        const auto value=[&](int row,int column){return table->data(table->index(row,column)).toString();};
        for(int row=0;row<table->rowCount();++row){QCOMPARE(value(row,StationAutoModel::Local104Value),QString("—"));QCOMPARE(value(row,StationAutoModel::Local61850Value),QString("—"));}
        transport.connected104=true;transport.disconnectedChannels.insert(1);emit transport.channelStateChanged();
        QCOMPARE(value(0,StationAutoModel::Local104Value),QString("—"));
        transport.disconnectedChannels.clear();emit transport.channelStateChanged();
        for(int row=0;row<table->rowCount();++row){QCOMPARE(value(row,StationAutoModel::Local104Value),QString("1:0  2:0"));QCOMPARE(value(row,StationAutoModel::Local61850Value),QString("0"));}
        const auto mapping=snapshot.masterRows.first();const int row=automatic->visibleRowForPoint(mapping.masterPointId);QVERIFY(row>=0);
        PointMatchSoeSample sample;sample.ioa=mapping.masterIoa;sample.channel=1;sample.value=true;sample.cause=20;
        emit transport.soeSampleReceived(sample);emit transport.interrogationYxReceived(1,1,sample.ioa,true,0,{});
        QCOMPARE(value(row,StationAutoModel::Local104Value),QString("1:0  2:0"));
        sample.cause=3;sample.quality=0x80;emit transport.soeSampleReceived(sample);
        QCOMPARE(value(row,StationAutoModel::Local104Value),QString("1:0  2:0"));
        sample.quality=0;emit transport.soeSampleReceived(sample);
        QCOMPARE(value(row,StationAutoModel::Local104Value),QString("1:0  2:1"));
        emit transport.channelStateChanged();QCOMPARE(value(row,StationAutoModel::Local104Value),QString("1:0  2:1"));
        automatic->clear();QCOMPARE(value(row,StationAutoModel::Local104Value),QString("1:0  2:1"));
        automatic->reload();QTRY_VERIFY(automatic->ready());
        QCOMPARE(value(automatic->visibleRowForPoint(mapping.masterPointId),StationAutoModel::Local104Value),QString("1:0  2:1"));
        transport.server=false;emit transport.channelStateChanged();QCOMPARE(value(row,StationAutoModel::Local104Value),QString("—"));
        transport.server=true;emit transport.channelStateChanged();QCOMPARE(value(row,StationAutoModel::Local104Value),QString("1:0  2:0"));
        QCOMPARE(value(row,StationAutoModel::Local61850Value),QString("0"));
    }
    void simulatedDisplayDoesNotFollowDifferentReference(){
        StationAutoRow row;row.mapping=point(1);StationAutoModel model;model.load({row});model.resetLiveValues({0});
        model.updateSimulatedValue(1,true);
        QCOMPARE(model.data(model.index(0,StationAutoModel::Local61850Value)).toString(),QString("1"));
        model.load({row});QCOMPARE(model.data(model.index(0,StationAutoModel::Local61850Value)).toString(),QString("1"));
        row.mapping.scdReference="OTHER/Ind1";model.updateRows({row});
        QCOMPARE(model.data(model.index(0,StationAutoModel::Local61850Value)).toString(),QString("0"));
    }
    void liveSimulatedValuesFollowSuccessfulUpdate_data(){
        QTest::addColumn<bool>("updated");QTest::newRow("updated")<<true;QTest::newRow("rejected")<<false;
    }
    void liveSimulatedValuesFollowSuccessfulUpdate(){
        QFETCH(bool,updated);
        ProjectFixture fixture;QVERIFY(configure(fixture));const auto snapshot=StationRemoteCheckRepository::read(fixture.directory.path());
        AutoTransport transport;bind(transport,snapshot);transport.ack=false;transport.feedback=false;
        ImportPageState imports(nullptr,nullptr,nullptr,nullptr,&transport);imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        auto *automatic=qobject_cast<SimulationPageState*>(imports.simulation())->automaticState();QTRY_VERIFY(automatic->canStart());
        auto *table=automatic->table();automatic->start(10);
        QTRY_COMPARE(transport.updates,1);emit transport.updateFinished(transport.requests[0],PointMatchTransport::UpdateResult::Updated);
        QTRY_COMPARE(transport.updates,2);emit transport.updateFinished(transport.requests[1],PointMatchTransport::UpdateResult::Updated);
        QTRY_COMPARE(transport.updates,3);
        const int id=snapshot.masterRows.first().masterPointId;const int row=automatic->visibleRowForPoint(id);QVERIFY(row>=0);
        QCOMPARE(table->data(table->index(row,StationAutoModel::Local61850Value)).toString(),QString("0"));
        emit transport.updateFinished(transport.requests[2],updated?PointMatchTransport::UpdateResult::Updated:PointMatchTransport::UpdateResult::Rejected);
        QCOMPARE(table->data(table->index(row,StationAutoModel::Local61850Value)).toString(),updated?QString("1"):QString("0"));
        automatic->stop();QTRY_VERIFY(!automatic->busy());
    }
    void availabilitySeparatesMappingConditionsFromResults(){
        BackendVerificationSnapshot snapshot;snapshot.context.mappings={point(1),point(2)};
        snapshot.context.mappings[1].scdPointId=0;
        auto rows=StationAutoSummary::rows(snapshot);QCOMPARE(rows.size(),2);
        StationAutoModel model;model.load(rows);
        const auto availability=[&](int row){return model.data(model.index(row,0),Qt::UserRole+6).toString();};
        QCOMPARE(availability(0),QString("READY"));QCOMPARE(availability(1),QString("BLOCKED"));
        QVERIFY(!model.data(model.index(1,0),Qt::UserRole+7).toString().isEmpty());
        QCOMPARE(model.data(model.index(0,StationAutoModel::Automatic)).toString(),QString("待校核"));
        QCOMPARE(model.data(model.index(1,StationAutoModel::Automatic)).toString(),QString("不可校核"));
        QCOMPARE(model.data(model.index(1,StationAutoModel::MasterName)).toString(),rows[1].mapping.masterPointName);
        QCOMPARE(model.data(model.index(1,StationAutoModel::Result)).toString(),QString("—"));
        rows[1].localStatus=rows[1].status="FAIL";rows[1].automaticSummary="合位失败";
        rows[0].readinessReason="目标 IED 未接入";model.load(rows);
        QCOMPARE(availability(0),QString("WAITING"));QCOMPARE(availability(1),QString("BLOCKED"));
        QCOMPARE(model.data(model.index(0,StationAutoModel::Automatic)).toString(),QString("不可校核"));
        QVERIFY(model.data(model.index(0,StationAutoModel::Reason)).toString().contains("目标 IED 未接入"));
        QCOMPARE(model.data(model.index(1,StationAutoModel::Automatic)).toString(),QString("校核异常"));
        QVERIFY(model.data(model.index(1,StationAutoModel::Reason)).toString().contains("合位失败"));
        QCOMPARE(model.data(model.index(1,StationAutoModel::Result)).toString(),QString("失败"));
        model.load(rows,true);QCOMPARE(availability(1),QString("BLOCKED"));
        QCOMPARE(model.data(model.index(1,StationAutoModel::Result)).toString(),QString("—"));
        StationAutoFilter filter;filter.setSourceModel(&model);filter.filter("",true);QCOMPARE(filter.rowCount(),2);
        snapshot.context.mappings[1]=point(2);model.load(StationAutoSummary::rows(snapshot));
        QCOMPARE(availability(1),QString("READY"));QCOMPARE(filter.rowCount(),0);
        snapshot.context.mappings[1].masterIoa=1;model.load(StationAutoSummary::rows(snapshot));
        QCOMPARE(availability(0),QString("BLOCKED"));QCOMPARE(availability(1),QString("BLOCKED"));

        ProjectFixture fixture;QVERIFY(configure(fixture));
        const auto basis=StationRemoteCheckRepository::read(fixture.directory.path());
        AutoTransport transport;bind(transport,basis);transport.requireRegisteredReferences=true;
        for(auto it=transport.addresses.cbegin();it!=transport.addresses.cend();++it)transport.registeredReferences.insert(it.key());
        ImportPageState imports(nullptr,nullptr,nullptr,nullptr,&transport);
        auto *automatic=qobject_cast<SimulationPageState*>(imports.simulation())->automaticState();
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));QTRY_VERIFY(automatic->canStart());
        PointMappingRecord target;for(const auto &p:basis.masterRows)if(p.scdPointId>0){target=p;break;}
        QVERIFY(target.scdPointId>0);automatic->filter(target.masterPointName,false);
        QCOMPARE(automatic->table()->rowCount(),1);
        const auto condition=[&]{return automatic->table()->data(automatic->table()->index(0,0),Qt::UserRole+6).toString();};
        QCOMPARE(condition(),QString("READY"));
        transport.registeredReferences.remove(target.scdReference);emit transport.channelStateChanged();
        QTRY_COMPARE(condition(),QString("WAITING"));automatic->clear();QCOMPARE(condition(),QString("WAITING"));
        transport.registeredReferences.insert(target.scdReference);emit transport.channelStateChanged();
        QTRY_COMPARE(condition(),QString("READY"));QCOMPARE(transport.updates,0);
    }
    void automaticColumnKeepsLocalResultSeparateFromBackend(){
        StationAutoRow row;row.mapping=point(1);row.localStatus="PASS";row.status="PENDING";
        row.readinessReason="目标 IED 已断开";
        StationAutoModel model;model.load({row});
        const auto automatic=model.index(0,StationAutoModel::Automatic);
        QCOMPARE(model.data(automatic).toString(),QString("通过"));
        QCOMPARE(model.data(automatic,Qt::UserRole+2).toString(),QString("PASS"));
        QCOMPARE(model.data(automatic,Qt::UserRole).toString(),QString("PENDING"));
        QCOMPARE(model.data(model.index(0,StationAutoModel::Result)).toString(),QString("待后台核对"));
        row.status="FAIL";row.reason="后台分位缺报";model.load({row});
        QCOMPARE(model.data(automatic).toString(),QString("通过"));
        QCOMPARE(model.data(automatic,Qt::UserRole+2).toString(),QString("PASS"));
        QCOMPARE(model.data(model.index(0,StationAutoModel::Result)).toString(),QString("失败"));
        QCOMPARE(model.data(model.index(0,StationAutoModel::Reason)).toString(),row.reason);
        model.load({row},true);
        QCOMPARE(model.data(automatic).toString(),QString("不可校核"));
        QCOMPARE(model.data(automatic,Qt::UserRole+2).toString(),QString("BLOCKED"));
        QCOMPARE(model.data(model.index(0,StationAutoModel::Result)).toString(),QString("—"));
        QVERIFY(model.data(model.index(0,StationAutoModel::Reason)).toString().contains(row.readinessReason));
        row.localStatus="UNTESTED";row.status="UNTESTED";row.readinessReason.clear();row.reason.clear();model.load({row});
        QCOMPARE(model.data(automatic).toString(),QString("待校核"));
        QCOMPARE(model.data(automatic,Qt::UserRole+2).toString(),QString("UNTESTED"));
        QVERIFY(!model.data(QModelIndex()).isValid());
    }
    void executionTimeUsesStageCompletion_data(){
        QTest::addColumn<QString>("finishedAt");QTest::addColumn<bool>("hasFinishedAt");
        QTest::addColumn<QString>("expectedTime");
        QTest::newRow("utc")<<QString("2026-10-19T15:15:00.123Z")<<true<<QString("2026-10-19T15:15:00.123Z");
        QTest::newRow("utc-offset")<<QString("2026-10-19T23:15:00.123+08:00")<<true<<QString("2026-10-19T15:15:00.123Z");
        QTest::newRow("missing-completion")<<QString()<<false<<QString("2026-10-19T15:17:00.000Z");
        QTest::newRow("empty-completion")<<QString()<<true<<QString("2026-10-19T15:17:00.000Z");
        QTest::newRow("invalid-completion")<<QString("invalid")<<true<<QString("2026-10-19T15:17:00.000Z");
    }
    void executionTimeUsesStageCompletion(){
        QFETCH(QString,finishedAt);QFETCH(bool,hasFinishedAt);QFETCH(QString,expectedTime);
        BackendVerificationSnapshot snapshot;snapshot.context.sourceKind="STATION_AUTO_YX";
        snapshot.context.mappings={point(1)};snapshot.context.basis={{"outputSequence","0-1-0"}};snapshot.state="CAPTURED";
        const auto savedAt=QDateTime::fromString("2026-10-19T15:17:00.000Z",Qt::ISODateWithMs);
        for(const auto &stage:QStringList{"INIT","BASELINE","ACTION","RESET","FINAL"}){
            StationAutoYxResult result{1,"PASS",{},{},{},stage};
            auto json=QJsonDocument::fromJson(StationAutoRepository::resultJson(result).toUtf8()).object();
            json["finishedAt"]="2026-10-19T15:14:59.000Z";
            if(stage=="FINAL"){
                if(hasFinishedAt)json["finishedAt"]=finishedAt;else json.remove("finishedAt");
            }
            BackendLifecycleEvent event;event.action="AUTO_RESULT";event.timestamp=savedAt;
            event.reason=QString::fromUtf8(QJsonDocument(json).toJson(QJsonDocument::Compact));snapshot.lifecycle.append(event);
        }
        const auto expected=QDateTime::fromString(expectedTime,Qt::ISODateWithMs).toLocalTime().toString("yyyy-MM-dd HH:mm:ss");
        const auto rows=StationAutoSummary::rows(snapshot);QCOMPARE(rows.size(),1);QCOMPARE(rows[0].time,expected);
        StationAutoModel model;model.load(rows);
        QCOMPARE(model.data(model.index(0,StationAutoModel::Time)).toString(),expected);
        QCOMPARE(PointMatchReportBuilder::buildAutomatic({},snapshot).rows[0].testTime,expected);
        if(QDateTime::fromString(finishedAt,Qt::ISODateWithMs).isValid()){
            for(auto &event:snapshot.lifecycle)event.timestamp=event.timestamp.addSecs(600);
            QCOMPARE(StationAutoSummary::rows(snapshot)[0].time,expected);
            QCOMPARE(PointMatchReportBuilder::buildAutomatic({},snapshot).rows[0].testTime,expected);
        }
    }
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
    void compositeDefaultsToFirstSourceMemberAndPersistsSelection(){
        ProjectFixture fixture;QVERIFY(configureComposite(fixture));
        const auto snapshot=StationRemoteCheckRepository::read(fixture.directory.path());
        QVERIFY2(snapshot.error.isEmpty(),qPrintable(snapshot.error));QCOMPARE(snapshot.masterRows.size(),2);
        const auto &point=snapshot.masterRows[0];QCOMPARE(point.masterPointNo,3);QCOMPARE(point.id,0);
        const auto choices=snapshot.childChoices.value(point.masterPointId);QCOMPARE(choices.size(),2);
        const int first=choices[0].toMap().value("id").toInt(),second=choices[1].toMap().value("id").toInt();
        QVERIFY(first>second);QCOMPARE(snapshot.selectedChildren.value(point.masterPointId),first);
        QCOMPARE(point.scdReference,choices[0].toMap().value("scdReference").toString());
        AutoTransport transport;bind(transport,snapshot);
        const auto plan=StationAutoYx::prepare(snapshot.masterRows,&transport,snapshot.selectedChildren);
        QVERIFY(plan[0].error.isEmpty());QVERIFY(!plan[0].input);QCOMPARE(plan[0].childMemberId,first);
        QVERIFY(!StationAutoRepository::selectChild(fixture.directory.path(),point.masterPointId,999999).isEmpty());
        QCOMPARE(StationRemoteCheckRepository::read(fixture.directory.path()).selectedChildren.value(point.masterPointId),first);
        QLockFile lock(fixture.directory.filePath(".qmlimport.lock"));QVERIFY(lock.tryLock());
        QVERIFY(!StationAutoRepository::selectChild(fixture.directory.path(),point.masterPointId,second).isEmpty());lock.unlock();
        QVERIFY(StationAutoRepository::selectChild(fixture.directory.path(),point.masterPointId,second).isEmpty());
        const auto reopened=StationRemoteCheckRepository::read(fixture.directory.path());
        QCOMPARE(reopened.selectedChildren.value(point.masterPointId),second);
        QCOMPARE(reopened.masterRows[0].scdReference,choices[1].toMap().value("scdReference").toString());
        QSqlQuery query(fixture.db);QVERIFY(query.exec("CREATE TRIGGER fail_child_selection BEFORE UPDATE ON rcd_merged_member BEGIN SELECT RAISE(ABORT,'selection failure'); END"));
        QVERIFY(!StationAutoRepository::selectChild(fixture.directory.path(),point.masterPointId,first).isEmpty());
        QCOMPARE(StationRemoteCheckRepository::read(fixture.directory.path()).selectedChildren.value(point.masterPointId),second);
        QVERIFY(query.exec("DROP TRIGGER fail_child_selection"));
    }
    void invalidFirstChildDoesNotFallBack(){
        ProjectFixture fixture;QVERIFY(configureComposite(fixture,true));
        const auto snapshot=StationRemoteCheckRepository::read(fixture.directory.path());QVERIFY(snapshot.error.isEmpty());
        const auto &point=snapshot.masterRows[0];const auto choices=snapshot.childChoices.value(point.masterPointId);
        QCOMPARE(snapshot.selectedChildren.value(point.masterPointId),choices[0].toMap().value("id").toInt());
        QCOMPARE(point.scdPointId,0);QVERIFY(!choices[1].toMap().value("scdReference").toString().isEmpty());
        AutoTransport transport;const auto prepared=StationAutoYx::prepare(snapshot.masterRows,&transport,snapshot.selectedChildren);
        QVERIFY(!prepared[0].error.isEmpty());QCOMPARE(prepared[0].childMemberId,snapshot.selectedChildren.value(point.masterPointId));
    }
    void childRouteAcceptsCompatibleStateLeaf(){
        ProjectFixture fixture;QVERIFY(configureComposite(fixture,false,true));
        const auto snapshot=StationRemoteCheckRepository::read(fixture.directory.path());QVERIFY(snapshot.error.isEmpty());
        const auto &point=snapshot.masterRows[0];QVERIFY(point.scdPointId>0);QVERIFY(point.scdReference.endsWith("stVal"));
        const auto choices=snapshot.childChoices.value(point.masterPointId);
        QVERIFY(choices[0].toMap().value("reference").toString().endsWith("general"));
        QCOMPARE(snapshot.selectedChildren.value(point.masterPointId),choices[0].toMap().value("id").toInt());
    }
    void childTaskFreezesTargetAndRequiresActualOutput_data(){
        QTest::addColumn<bool>("wrongOutput");QTest::addColumn<bool>("compatibleChild");
        QTest::newRow("compatible-child-both-edges-confirmed")<<false<<true;
        QTest::newRow("leaf-updated-output-wrong")<<true<<false;
    }
    void childTaskFreezesTargetAndRequiresActualOutput(){
        QFETCH(bool,wrongOutput);QFETCH(bool,compatibleChild);
        ProjectFixture fixture;QVERIFY(configureComposite(fixture));
        if(compatibleChild){
            QSqlQuery query(fixture.db);
            QVERIFY(query.exec("UPDATE rcd_merged_member SET reference=replace(reference,'stVal','general') WHERE sequence_no=20"));
            QVERIFY(query.exec("DELETE FROM point_mapping"));
            QVERIFY(query.exec("DELETE FROM rcd_point WHERE reference<>'DST/combined'"));
        }
        const auto original=StationRemoteCheckRepository::read(fixture.directory.path());AutoTransport transport;bind(transport,original);
        transport.requireRegisteredReferences=true;
        for(const auto &point:original.protocolPoints)if(point.scdPointId>0 && point.scdPointType==1)
            transport.registeredReferences.insert(point.scdReference);
        ImportPageState imports(nullptr,nullptr,nullptr,nullptr,&transport);
        auto *simulation=qobject_cast<SimulationPageState*>(imports.simulation());auto *automatic=simulation->automaticState();
        auto *backend=qobject_cast<BackendVerificationState*>(simulation->backend());
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));QTRY_VERIFY(automatic->canConfigure());
        WorkflowState workflow;workflow.setNavigation(imports.workflowNavigation());workflow.setCurrentPage(3);
        QQmlApplicationEngine engine;QSignalSpy warnings(&engine,&QQmlEngine::warnings);
        engine.setInitialProperties({{"imports",QVariant::fromValue(&imports)},{"workflow",QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml"));QVERIFY(!engine.rootObjects().isEmpty());
        auto *window=qobject_cast<QQuickWindow*>(engine.rootObjects().first());QVERIFY(window);
        auto *table=find(window->contentItem(),"tbv_simulation_points");QVERIFY(table);
        QCOMPARE(table->property("choiceColumn").toInt(),int(StationAutoModel::Child));QVERIFY(table->property("editable").toBool());
        automatic->selectChild(-1,0);automatic->selectChild(0,99);QVERIFY(!automatic->busy());
        QVERIFY(QMetaObject::invokeMethod(table,"choiceSelected",Q_ARG(int,0),Q_ARG(int,1)));QTRY_VERIFY(automatic->canConfigure());
        const auto selected=StationRemoteCheckRepository::read(fixture.directory.path());
        const int masterId=selected.masterRows[0].masterPointId,childId=selected.selectedChildren.value(masterId);
        QVERIFY(childId!=original.selectedChildren.value(masterId));transport.addresses.clear();bind(transport,selected);
        const auto reference=selected.masterRows[0].scdReference;if(wrongOutput)transport.blockedOutputs.insert(reference);
        if(compatibleChild){
            QVERIFY(selected.childChoices.value(masterId)[1].toMap().value("reference").toString().endsWith("general"));
            QVERIFY(reference.endsWith("stVal"));
        }
        const auto captures=qEnvironmentVariable("PMG_STATION_AUTO_CAPTURE_DIR");
        if(!captures.isEmpty()){
            window->resize(1440,900);QTest::qWait(50);
            QVERIFY(window->grabWindow().save(captures+"/automatic-child-selection.png"));
        }
        transport.ack=false;automatic->start(10);QTRY_COMPARE(transport.updates,1);
        QVERIFY(automatic->running());QVERIFY(!table->property("editable").toBool());automatic->selectChild(0,0);
        transport.ack=true;emit transport.updateFinished(transport.requests.first(),PointMatchTransport::UpdateResult::Updated);
        QTRY_VERIFY(backend->canImport());QVERIFY(!automatic->busy());
        QCOMPARE(transport.sentValues,QVector<bool>({false,true,false}));
        QCOMPARE(transport.sentReferences,QVector<QString>({reference,reference,reference}));
        const auto captured=BackendVerificationRepository::read(fixture.directory.path(),backend->snapshot().runId);
        const auto plan=captured.context.basis.value("points").toArray()[0].toObject();
        QCOMPARE(plan.value("childId").toInt(),childId);QCOMPARE(plan.value("childReference").toString(),selected.childChoices.value(masterId)[1].toMap().value("reference").toString());
        QVERIFY(!plan.contains("initialOutput"));QCOMPARE(captured.context.mappings[0].scdReference,reference);
        const auto rows=StationAutoSummary::rows(captured);QCOMPARE(rows[0].localStatus,QString(wrongOutput?"FAIL":"PASS"));
        QVERIFY(rows[0].detail.contains(wrongOutput?"ACTION · FAIL":"ACTION · PASS"));QCOMPARE(rows[0].childMemberId,childId);
        QCOMPARE(StationRemoteCheckRepository::read(fixture.directory.path()).selectedChildren.value(masterId),childId);
        const auto report=PointMatchReportBuilder::buildAutomatic({},captured);
        QCOMPARE(report.rows[0].ref,reference);QVERIFY(report.rows[0].channelResults.contains(QString("子信号 ID：%1").arg(childId)));
        if(!captures.isEmpty()){
            auto *prompt=window->findChild<QObject*>("dlg_simulation_log_prompt");QVERIFY(prompt);
            QVERIFY(QMetaObject::invokeMethod(prompt,"close"));
            auto *body=find(table,"tbv_mode_points");QVERIFY(body);
            QVERIFY(body->setProperty("contentX",600));QTest::qWait(50);
            QVERIFY(window->grabWindow().save(captures+"/automatic-child-checks.png"));
        }
        const auto csv=historyCsv(selected,transport.samples);
        backend->importAndVerifyLog(QUrl::fromLocalFile(fixture.write("child-history.csv",csv.toUtf8())));
        QTRY_VERIFY(automatic->completed());
        const auto verified=StationAutoSummary::rows(backend->snapshot());
        QCOMPARE(verified[0].status,QString(wrongOutput?"FAIL":"PASS"));
        const auto committed=PointMatchReportReader::readCommitted(fixture.directory.path());
        QVERIFY2(committed.error.isEmpty(),qPrintable(committed.error));
        QCOMPARE(committed.data.pass,wrongOutput?0:1);QCOMPARE(committed.data.rows[0].ref,reference);
        automatic->selectChild(0,0);QTRY_VERIFY(automatic->canConfigure());
        QVERIFY(!automatic->hasCurrentRun());
        const auto retained=BackendVerificationRepository::read(fixture.directory.path(),captured.runId);
        QCOMPARE(retained.context.basis,captured.context.basis);QCOMPARE(retained.context.mappings[0].scdReference,reference);
        QCOMPARE(warnings.size(),0);
    }
    void interrogationDataDoesNotAffectAutomaticCycle_data(){
        QTest::addColumn<int>("failure");QTest::newRow("missing-point")<<0;QTest::newRow("negative-terminal")<<1;QTest::newRow("no-terminal")<<2;
    }
    void interrogationDataDoesNotAffectAutomaticCycle(){
        QFETCH(int,failure);AutoTransport transport;transport.addresses[point(1).scdReference]=1;
        if(failure==0)transport.omitGiIoa=1;else if(failure==1)transport.giSuccess=false;else transport.gi=false;
        StationAutoYx engine(&transport);QSignalSpy results(&engine,&StationAutoYx::resultReady),samples(&engine,&StationAutoYx::sampleCaptured),finished(&engine,&StationAutoYx::finished);
        QVERIFY(engine.start(StationAutoYx::prepare({point(1)},&transport),{0},10,100));
        emit transport.interrogationYxReceived(0,1,1,true,0,{});
        emit transport.interrogationFinished(0,1,false,{});
        QTRY_COMPARE(finished.size(),1);QVERIFY(finished[0][0].toBool());QCOMPARE(transport.updates,3);QCOMPARE(transport.giCount,0);
        QCOMPARE(results.size(),3);for(const auto &arguments:results){const auto result=qvariant_cast<StationAutoYxResult>(arguments[0]);QCOMPARE(result.status,QString("PASS"));}
        for(const auto &arguments:samples)QCOMPARE(qvariant_cast<PointMatchSoeSample>(arguments[0]).cause,quint8(3));
    }
    void lateInitializationCannotSatisfyAction(){
        AutoTransport transport;transport.feedback=false;transport.addresses[point(1).scdReference]=1;
        StationAutoYx engine(&transport);QSignalSpy results(&engine,&StationAutoYx::resultReady),samples(&engine,&StationAutoYx::sampleCaptured),finished(&engine,&StationAutoYx::finished);
        QVERIFY(engine.start(StationAutoYx::prepare({point(1)},&transport),{0},10,300));QTRY_COMPARE(transport.updates,2);
        PointMatchSoeSample sample;sample.ioa=1;sample.cause=3;sample.value=false;sample.sourceTime=transport.sends.first();
        sample.receivedTime=QDateTime::currentDateTimeUtc();emit transport.soeSampleReceived(sample);
        QVERIFY(engine.active());QCOMPARE(results.size(),1);QCOMPARE(samples.last()[1].toString(),QString("LATE"));
        sample.value=true;sample.sourceTime=transport.sends.last();sample.receivedTime=QDateTime::currentDateTimeUtc();transport.feedback=true;
        emit transport.soeSampleReceived(sample);QTRY_COMPARE(finished.size(),1);QVERIFY(finished[0][0].toBool());QCOMPARE(transport.updates,3);
        for(const auto &arguments:results)QCOMPARE(qvariant_cast<StationAutoYxResult>(arguments[0]).status,QString("PASS"));
    }
    void sourceClockMismatchIsNotReportedAsMissingFeedback_data(){
        QTest::addColumn<int>("skew");QTest::addColumn<bool>("timestamp");
        QTest::newRow("synchronized")<<0<<true;
        QTest::newRow("source-one-second-behind")<<-1000<<true;
        QTest::newRow("no-source-timestamp")<<0<<false;
    }
    void sourceClockMismatchIsNotReportedAsMissingFeedback(){
        QFETCH(int,skew);QFETCH(bool,timestamp);
        AutoTransport transport;transport.sourceSkewMs=skew;transport.sourceTimestamp=timestamp;
        transport.addresses[point(1).scdReference]=1;
        StationAutoYx engine(&transport);QSignalSpy results(&engine,&StationAutoYx::resultReady),finished(&engine,&StationAutoYx::finished);
        QSignalSpy captured(&engine,&StationAutoYx::sampleCaptured);
        QVERIFY(engine.start(StationAutoYx::prepare({point(1)},&transport),{0},10,100));
        QTRY_COMPARE(finished.size(),1);QCOMPARE(transport.updates,3);
        int clockFailures=0;
        for(const auto &args:results){const auto result=qvariant_cast<StationAutoYxResult>(args[0]);
            if(skew<0 && (result.stage=="ACTION" || result.stage=="RESET")){
                QCOMPARE(result.status,QString("FAIL"));QVERIFY(result.reason.contains("源时标早于"));
                QVERIFY(result.reason.contains("校时"));QVERIFY(!result.reason.contains("未在期限内回传"));++clockFailures;
            }else QCOMPARE(result.status,QString("PASS"));
        }
        QCOMPARE(clockFailures,skew<0?2:0);
        if(skew<0){int late=0;for(const auto &args:captured)if(args[1].toString()=="LATE"){
            const auto sample=qvariant_cast<PointMatchSoeSample>(args[0]);QVERIFY(sample.sourceTime.isValid());++late;}
            QCOMPARE(late,2);
        }
    }
    void freshFeedbackCanFollowEarlierMatchingTimestamp(){
        AutoTransport transport;transport.feedback=false;transport.addresses[point(1).scdReference]=1;
        StationAutoYx engine(&transport);QSignalSpy results(&engine,&StationAutoYx::resultReady),finished(&engine,&StationAutoYx::finished);
        QSignalSpy captured(&engine,&StationAutoYx::sampleCaptured);
        QVERIFY(engine.start(StationAutoYx::prepare({point(1)},&transport),{0},10,300));QTRY_COMPARE(transport.updates,2);
        PointMatchSoeSample sample;sample.ioa=1;sample.cause=3;sample.value=true;
        sample.sourceTime=transport.sends.first().addSecs(-1);sample.receivedTime=QDateTime::currentDateTimeUtc();
        emit transport.soeSampleReceived(sample);QCOMPARE(captured.last()[1].toString(),QString("LATE"));
        QCOMPARE(results.size(),1);QVERIFY(engine.active());
        sample.sourceTime=transport.sends.last();sample.receivedTime=QDateTime::currentDateTimeUtc();
        transport.feedback=true;emit transport.soeSampleReceived(sample);
        QTRY_COMPARE(finished.size(),1);QCOMPARE(transport.updates,3);
        for(const auto &args:results)QCOMPARE(qvariant_cast<StationAutoYxResult>(args[0]).status,QString("PASS"));
    }
    void interrogationCannotSatisfyActionFeedback(){
        AutoTransport transport;transport.feedback=false;transport.addresses[point(1).scdReference]=1;
        StationAutoYx engine(&transport);QSignalSpy results(&engine,&StationAutoYx::resultReady),samples(&engine,&StationAutoYx::sampleCaptured),finished(&engine,&StationAutoYx::finished);
        QVERIFY(engine.start(StationAutoYx::prepare({point(1)},&transport),{0},10,100));QTRY_COMPARE(transport.updates,2);
        PointMatchSoeSample sample;sample.channel=0;sample.ioa=1;sample.value=true;sample.cause=20;sample.receivedTime=QDateTime::currentDateTimeUtc();
        emit transport.soeSampleReceived(sample);emit transport.interrogationYxReceived(0,1,1,true,0,{});
        QVERIFY(samples.isEmpty());QTRY_COMPARE(finished.size(),1);QCOMPARE(transport.giCount,0);
        bool timedOut=false;for(const auto &args:results){const auto result=qvariant_cast<StationAutoYxResult>(args[0]);
            if(result.stage=="ACTION"){QCOMPARE(result.status,QString("TIMEOUT"));timedOut=true;}}QVERIFY(timedOut);
    }
    void disconnectedTransportCannotStartOrDispatch(){
        AutoTransport transport;transport.participating={0,1};
        const auto points=StationAutoYx::prepare({point(1)},&transport);
        StationAutoYx engine(&transport);QSignalSpy finished(&engine,&StationAutoYx::finished);
        transport.disconnectedChannels.insert(1);QVERIFY(!engine.start(points,{0,1},10,100));
        transport.disconnectedChannels.clear();transport.server=false;QVERIFY(!engine.start(points,{0,1},10,100));
        transport.server=true;transport.receiver=false;QVERIFY(!engine.start(points,{0,1},10,100));
        transport.receiver=true;QVERIFY(engine.start(points,{0,1},10,100));
        transport.disconnectedChannels.insert(1); // The first dispatch also checks state without a notification.
        QTRY_COMPARE(finished.size(),1);QVERIFY(!finished[0][0].toBool());QCOMPARE(transport.updates,0);
    }
    void stationReceiverLossStopsAndRestartBeginsAtInitialization_data(){
        QTest::addColumn<QString>("lost");
        QTest::newRow("remote") << QStringLiteral("remote");
        QTest::newRow("backend") << QStringLiteral("backend");
        QTest::newRow("secondary-104") << QStringLiteral("104");
    }
    void stationReceiverLossStopsAndRestartBeginsAtInitialization(){
        QFETCH(QString,lost);
        ProjectFixture fixture;QVERIFY(configure(fixture));AutoTransport transport;
        transport.useStationReceivers=true;transport.participating={0,1};
        if(lost=="104")transport.disconnectedChannels.insert(1);else transport.stationSessions.remove(lost);
        bind(transport,StationRemoteCheckRepository::read(fixture.directory.path()));
        ImportPageState imports(nullptr,nullptr,nullptr,nullptr,&transport);imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        auto *simulation=qobject_cast<SimulationPageState*>(imports.simulation());auto *automatic=simulation->automaticState();
        auto *backend=qobject_cast<BackendVerificationState*>(simulation->backend());
        QTRY_VERIFY(automatic->ready());QVERIFY(!automatic->canStart());QVERIFY(automatic->startHint().contains(lost));
        automatic->start(10);QCOMPARE(transport.updates,0);
        transport.disconnectedChannels.clear();transport.stationSessions.insert(lost);emit transport.channelStateChanged();QTRY_VERIFY(automatic->canStart());
        transport.ack=false;automatic->start(1000);QTRY_COMPARE(transport.updates,1);
        const int firstRun=backend->snapshot().runId;
        if(lost=="104")transport.disconnectedChannels.insert(1);else transport.stationSessions.remove(lost);
        emit transport.channelStateChanged();
        transport.disconnectedChannels.clear();transport.stationSessions.insert(lost);emit transport.channelStateChanged();
        QTRY_VERIFY(!automatic->busy());QTRY_VERIFY(!backend->executing());
        QCOMPARE(transport.updates,1);QCOMPARE(backend->snapshot().state,QString("INTERRUPTED"));
        QVERIFY(backend->snapshot().finishReason.contains(lost));QVERIFY(!automatic->completed());
        const auto saved=BackendVerificationRepository::read(fixture.directory.path(),firstRun);
        QVERIFY(saved.error.isEmpty());QVERIFY(saved.finishReason.contains(lost));
        transport.ack=true;QTRY_VERIFY(automatic->canStart());automatic->start(10);
        QTRY_VERIFY(backend->snapshot().runId>firstRun);QTRY_VERIFY(backend->canImport());
        QCOMPARE(transport.updates,7);QCOMPARE(transport.sentValues[1],false);
    }
    void delayedInterruptedUpdateIsRecordedAndBlocksUnsafeRestart(){
        ProjectFixture fixture;QVERIFY(configure(fixture));AutoTransport transport;
        bind(transport,StationRemoteCheckRepository::read(fixture.directory.path()));
        QTemporaryDir logs;QVERIFY(logs.isValid());auto config=pointMatchLogConfiguration();config.baseDirectory=logs.path();
        PowerComm::Logging::LogManager logger(config);QVERIFY(logger.install());logger.setContextDirectory(fixture.directory.path());
        ImportPageState imports(nullptr,nullptr,nullptr,nullptr,&transport);imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        auto *automatic=qobject_cast<SimulationPageState*>(imports.simulation())->automaticState();
        auto *backend=qobject_cast<BackendVerificationState*>(qobject_cast<SimulationPageState*>(imports.simulation())->backend());
        QTRY_VERIFY(automatic->canStart());transport.feedback=false;automatic->start(10);QTRY_VERIFY(backend->canImport());
        QCOMPARE(transport.updates,6);const int previousRun=backend->snapshot().runId;
        WorkflowState workflow;workflow.setNavigation(imports.workflowNavigation());workflow.setCurrentPage(3);
        QQmlApplicationEngine engine;engine.setInitialProperties({{"imports",QVariant::fromValue(&imports)},{"workflow",QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml"));QVERIFY(!engine.rootObjects().isEmpty());
        auto *window=qobject_cast<QQuickWindow*>(engine.rootObjects().first());QVERIFY(window);
        auto *stopButton=find(window->contentItem(),"btn_simulation_stop");
        auto *startButton=find(window->contentItem(),"btn_simulation_start");QVERIFY(stopButton && startButton);
        transport.feedback=true;transport.ack=false;transport.cancelAck=false;automatic->start(10);
        QTRY_COMPARE(transport.updates,7);const auto pending=transport.requests.last();
        const int interruptedRun=backend->snapshot().runId;QVERIFY(interruptedRun>previousRun);
        transport.receiver=false;emit transport.channelStateChanged();
        QVERIFY(automatic->interrupting());QVERIFY(automatic->progressText().contains("中断"));
        QTRY_COMPARE(stopButton->property("text").toString(),QString("中断中"));QVERIFY(!stopButton->isEnabled());
        auto *network=qobject_cast<NetworkPageState*>(imports.network());QVERIFY(network->canStopServices());
        network->stopAllServices();QVERIFY(network->stoppingServices());
        transport.receiver=true;emit transport.channelStateChanged();
        QTRY_VERIFY(!automatic->running());QTRY_VERIFY(!backend->executing());
        QTRY_VERIFY(!network->stoppingServices());
        QCOMPARE(backend->snapshot().state,QString("INTERRUPTED"));QCOMPARE(transport.updates,7);
        QVERIFY(automatic->busy());QVERIFY(imports.pointMatchBusy());QVERIFY(network->parametersFrozen());QVERIFY(!automatic->canStart());
        QVERIFY(!stopButton->isEnabled());QVERIFY(!startButton->isEnabled());
        QLockFile competingLock(QDir(fixture.directory.path()).filePath(".qmlimport.lock"));competingLock.setStaleLockTime(0);
        QVERIFY(!competingLock.tryLock(0));
        QVERIFY(automatic->startHint().contains("尚未返回"));QVERIFY(automatic->message().contains("结果未知"));
        auto saved=BackendVerificationRepository::read(fixture.directory.path(),interruptedRun);QVERIFY(saved.error.isEmpty());
        bool unknown=false;for(const auto &row:StationAutoSummary::rows(saved))unknown|=row.localStatus=="UNKNOWN";QVERIFY(unknown);
        QSignalSpy busyChanged(&imports,&ImportPageState::busyChanged),networkChanged(network,&NetworkPageState::changed);
        emit transport.updateFinished(pending,PointMatchTransport::UpdateResult::Updated);
        QTRY_VERIFY(!automatic->busy());QTRY_VERIFY(automatic->canStart());
        QVERIFY(!imports.pointMatchBusy());QVERIFY(!network->parametersFrozen());QVERIFY(!busyChanged.isEmpty());QVERIFY(!networkChanged.isEmpty());
        QTRY_VERIFY(startButton->isEnabled());
        QVERIFY(competingLock.tryLock(0));competingLock.unlock();
        saved=BackendVerificationRepository::read(fixture.directory.path(),interruptedRun);unknown=false;
        for(const auto &row:StationAutoSummary::rows(saved))unknown|=row.localStatus=="UNKNOWN";QVERIFY(unknown);
        transport.ack=true;automatic->start(10);QTRY_VERIFY(backend->canImport());QCOMPARE(transport.updates,13);
        logger.uninstall();
        QFile log(fixture.directory.path()+"/logs/system/"+QDate::currentDate().toString("yyyyMMdd")+".log");
        QVERIFY2(log.open(QIODevice::ReadOnly),qPrintable(log.errorString()));const auto content=log.readAll();
        QVERIFY(content.contains("station.auto_interrupted"));QVERIFY(content.contains("station.auto_point"));
        QVERIFY(content.contains("station.auto_late_update"));
        QVERIFY(content.contains("TIMEOUT"));QVERIFY(content.contains("UNKNOWN"));QVERIFY(content.contains("stage="));
    }
    void cycleBackendRequiresBothEdgesInOrder(){
        BackendVerificationSnapshot snapshot;snapshot.context.sourceKind="STATION_AUTO_YX";
        snapshot.context.basis={{"outputSequence","0-1-0"}};snapshot.context.channels={0,1};snapshot.context.mappings={point(1)};
        const auto time=QDateTime::currentDateTimeUtc();
        for(int channel:{0,1})for(int phase=0;phase<3;++phase){
            MasterStationYxEvent event;event.ioa=1;event.channel=channel;event.value=phase==1;event.cause=3;
            event.sourceTime=time.addMSecs(phase*10);event.receivedTime=event.sourceTime;event.stage=phase==0?"INIT":phase==1?"ACTION":"RESET";
            snapshot.master.append(event);
        }
        QVector<HistoryEvent> history;
        for(int phase=0;phase<3;++phase){HistoryEvent event;event.object=point(1).masterPointName;event.action=phase==1?"由分到合":"由合到分";
            event.time=time;event.sourceLine=phase+1;history.append(event);}
        auto results=BackendVerifier::verifyAutomatic(snapshot,history,1,60);QCOMPARE(results.size(),6);
        for(const auto &result:results)QCOMPARE(result.status,QString("PASS"));
        const auto completeHistory=history;history.removeLast();
        results=BackendVerifier::verifyAutomatic(snapshot,history,1,60);int resetMissing=0;
        for(const auto &result:results)resetMissing+=result.stage=="RESET" && result.status!="PASS";QCOMPARE(resetMissing,2);
        history=completeHistory;std::swap(history[1].sourceLine,history[2].sourceLine);
        results=BackendVerifier::verifyAutomatic(snapshot,history,1,60);resetMissing=0;
        for(const auto &result:results)resetMissing+=result.stage=="RESET" && result.status!="PASS";QCOMPARE(resetMissing,2);
        history=completeHistory;history.append(history[1]);history.last().sourceLine=4;
        results=BackendVerifier::verifyAutomatic(snapshot,history,1,60);int extra=0;
        for(const auto &result:results)extra+=result.status=="EXTRA";QCOMPARE(extra,2);
        snapshot.master.removeAt(1);results=BackendVerifier::verifyAutomatic(snapshot,completeHistory,1,60);
        int actionMissing=0;for(const auto &result:results)actionMissing+=result.channel==0 && result.stage=="ACTION" && result.status=="NOT_FOUND";
        QCOMPARE(actionMissing,1);
    }
    void strictAutomaticChecksSourceTimeAndCoverage(){
        BackendVerificationSnapshot snapshot;snapshot.context.sourceKind="STATION_AUTO_YX";
        snapshot.context.basis={{"outputSequence","0-1-0"}};snapshot.context.channels={0,1};snapshot.context.mappings={point(1)};
        const auto time=QDateTime::currentDateTimeUtc();
        for(int channel:{0,1})for(int phase=0;phase<2;++phase){
            MasterStationYxEvent event;event.ioa=1;event.channel=channel;event.value=phase==0;event.cause=3;
            event.stage=phase==0?"ACTION":"RESET";event.typeId=30;event.hasFullTimestamp=true;
            event.sourceTime=time.addMSecs(phase*20);event.receivedTime=event.sourceTime;snapshot.master.append(event);
        }
        QVector<HistoryEvent> history;for(int phase=0;phase<2;++phase){HistoryEvent event;event.object=point(1).masterPointName;
            event.action=phase==0?"由分到合":"由合到分";event.time=time.addMSecs(phase*20+5);event.sourceLine=phase+1;history.append(event);}
        auto results=BackendVerifier::verifyAutomatic(snapshot,history,1,60,5);QCOMPARE(results.size(),4);
        for(const auto &result:results){QCOMPARE(result.status,QString("PASS"));QVERIFY(result.hasDelta);QCOMPARE(result.deltaMs,qint64(5));}
        results=BackendVerifier::verifyAutomatic(snapshot,history,1,60,4);for(const auto &result:results)QVERIFY(result.status!="PASS");
        snapshot.master[0].hasFullTimestamp=false;results=BackendVerifier::verifyAutomatic(snapshot,history,1,60,5);
        QVERIFY(results[0].status!="PASS");QVERIFY(results[0].note.contains("CP56"));
        snapshot.master[0].hasFullTimestamp=true;
        history[0].evidence["timeSource"]="RECORDED";results=BackendVerifier::verifyAutomatic(snapshot,history,1,60,5);
        QVERIFY(results[0].status!="PASS");QVERIFY(results[0].note.contains("记录时间"));
        history[0].evidence={};snapshot.master[1].sourceTime=time.addMSecs(-1);
        results=BackendVerifier::verifyAutomatic(snapshot,history,1,60,30);
        QVERIFY(results[1].status!="PASS");QVERIFY(results[1].note.contains("逆序"));
        snapshot.master.removeAt(1);
        results=BackendVerifier::verifyAutomatic(snapshot,history,1,60,5);bool missing=false;
        for(const auto &result:results)missing|=result.channel==0 && result.stage=="RESET" && result.status!="PASS";
        QVERIFY(missing);
    }
    void strictAutomaticSettingFreezesAndReports(){
        QSettings settings;settings.remove("stationRemote/strictSoe");settings.remove("stationRemote/soeToleranceMs");
        ProjectFixture fixture;QVERIFY(configure(fixture));const auto snapshot=StationRemoteCheckRepository::read(fixture.directory.path());
        AutoTransport transport;bind(transport,snapshot);
        ImportPageState imports(nullptr,nullptr,nullptr,nullptr,&transport);imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        auto *simulation=qobject_cast<SimulationPageState*>(imports.simulation());auto *automatic=simulation->automaticState();
        auto *backend=qobject_cast<BackendVerificationState*>(simulation->backend());
        QTRY_VERIFY(automatic->canConfigure());QVERIFY(!automatic->strictSoeEnabled());
        automatic->saveSettings(10,true,5);QTRY_VERIFY(automatic->strictSoeEnabled());
        automatic->start(10);QTRY_VERIFY(backend->canImport());
        QCOMPARE(backend->snapshot().checkKind,QString("SOE"));QCOMPARE(backend->snapshot().context.basis.value("soeToleranceMs").toInt(),5);
        QTRY_VERIFY(automatic->canConfigure());automatic->saveSettings(10,false,0);QTRY_VERIFY(!automatic->strictSoeEnabled());
        const auto csv=historyCsv(snapshot,transport.samples);
        backend->importAndVerifyLog(QUrl::fromLocalFile(fixture.write("strict-auto.csv",csv.toUtf8())));
        QTRY_VERIFY(backend->canExport());QCOMPARE(backend->snapshot().checkKind,QString("SOE"));QCOMPARE(backend->snapshot().toleranceMs,5);
        QCOMPARE(automatic->statistics().value("passed").toInt(),2);
        const auto report=PointMatchReportReader::readCommitted(fixture.directory.path());QVERIFY2(report.error.isEmpty(),qPrintable(report.error));
        QCOMPARE(report.data.backendLog.checkKind,QString("SOE"));QCOMPARE(report.data.backendLog.toleranceMs,5);QCOMPARE(report.data.pass,2);
        auto *reportState=qobject_cast<ReportPageState*>(imports.report());reportState->refresh();
        QTRY_COMPARE(reportState->summary().value("backendLogCheckKind").toString(),QString("SOE"));
        QCOMPARE(reportState->summary().value("backendLogToleranceMs").toInt(),5);
        QString exportError;const auto excel=fixture.source.filePath("strict-report.xlsx");
        QVERIFY2(ReportExcelWriter::write(report.data,excel,&exportError),qPrintable(exportError));
        QXlsx::Document workbook(excel);QVERIFY(workbook.load());QVERIFY(workbook.selectSheet("SOE核对来源"));
        bool foundTolerance=false;for(int row=1;row<=20;++row)if(workbook.read(row,1).toString()==QStringLiteral("源时标容差(ms)"))
            foundTolerance=workbook.read(row,2).toString()==QStringLiteral("5");
        QVERIFY(foundTolerance);
        settings.remove("stationRemote/strictSoe");settings.remove("stationRemote/soeToleranceMs");
    }
    void unchangedInitializationLogCannotReplaceReset(){
        BackendVerificationSnapshot snapshot;snapshot.context.sourceKind="STATION_AUTO_YX";snapshot.context.basis={{"outputSequence","0-1-0"}};
        snapshot.context.channels={0};snapshot.context.mappings={point(1)};const auto time=QDateTime::currentDateTimeUtc();
        StationAutoYxResult initialized{1,"PASS",{},{},{},"INIT"};BackendLifecycleEvent lifecycle;
        lifecycle.action="AUTO_RESULT";lifecycle.reason=StationAutoRepository::resultJson(initialized);lifecycle.timestamp=time;snapshot.lifecycle.append(lifecycle);
        for(bool value:{true,false}){MasterStationYxEvent event;event.ioa=1;event.cause=3;event.value=value;
            event.sourceTime=time.addMSecs(value?20:40);event.receivedTime=event.sourceTime;event.stage=value?"ACTION":"RESET";snapshot.master.append(event);}
        // Explicit task start includes the earlier, real initialization log.
        lifecycle.action="START";lifecycle.reason.clear();snapshot.lifecycle.prepend(lifecycle);
        QVector<HistoryEvent> history;for(int phase=0;phase<3;++phase){HistoryEvent event;event.object=point(1).masterPointName;
            event.action=phase==1?"由分到合":"由合到分";event.time=time.addMSecs(phase*20);event.sourceLine=phase+1;history.append(event);}
        auto results=BackendVerifier::verifyAutomatic(snapshot,history,1,60);QCOMPARE(results.size(),2);
        for(const auto &result:results)QCOMPARE(result.status,QString("PASS"));
        snapshot.context.basis["points"]=QJsonArray{QJsonObject{{"ioa",1},{"initialChanged",false}}};
        MasterStationYxEvent unchanged;unchanged.ioa=1;unchanged.cause=3;unchanged.stage="INIT";unchanged.sourceTime=time;unchanged.receivedTime=time;
        snapshot.master.prepend(unchanged);
        auto transitionsOnly=history;transitionsOnly.removeFirst();results=BackendVerifier::verifyAutomatic(snapshot,transitionsOnly,1,60);
        QCOMPARE(results.size(),2);for(const auto &result:results)QCOMPARE(result.status,QString("PASS"));
        history.removeLast();results=BackendVerifier::verifyAutomatic(snapshot,history,1,60);int missing=0;
        for(const auto &result:results)missing+=result.stage=="RESET" && result.status!="PASS";QCOMPARE(missing,1);
    }
    void cycleSummaryCannotOverwriteActionFailureWithResetPass(){
        BackendVerificationSnapshot snapshot;snapshot.context.sourceKind="STATION_AUTO_YX";snapshot.context.basis={{"outputSequence","0-1-0"}};
        snapshot.context.channels={0};snapshot.context.mappings={point(1)};snapshot.state="VERIFIED";
        for(const QString &stage:{QString("INIT"),QString("BASELINE"),QString("ACTION"),QString("RESET"),QString("FINAL")}){
            StationAutoYxResult result{1,stage=="ACTION"?"FAIL":"PASS",{},{},stage=="ACTION"?"合位异常":"",stage};
            BackendLifecycleEvent event;event.action="AUTO_RESULT";event.reason=StationAutoRepository::resultJson(result);snapshot.lifecycle.append(event);
        }
        for(const QString &stage:{QString("ACTION"),QString("RESET")}){BackendVerifyResult result;result.ioa=1;result.stage=stage;result.status="PASS";snapshot.results.append(result);}
        auto rows=StationAutoSummary::rows(snapshot);QCOMPARE(rows.size(),1);QCOMPARE(rows[0].localStatus,QString("FAIL"));QCOMPARE(rows[0].status,QString("FAIL"));
        QVERIFY(rows[0].detail.contains("ACTION · FAIL"));QVERIFY(rows[0].detail.contains("RESET · PASS"));
        QCOMPARE(rows[0].backendSummary,QString("合一致 / 分一致"));
        StationAutoModel model;model.load(rows);
        QCOMPARE(model.headerData(StationAutoModel::RcdNo,Qt::Horizontal).toString(),QString("RCD 点号"));
        QCOMPARE(model.headerData(StationAutoModel::Automatic,Qt::Horizontal).toString(),QString("自动校核"));
        QCOMPARE(model.data(model.index(0,StationAutoModel::Automatic)).toString(),QString("校核异常"));
        model.checking(1,"FINAL");
        QCOMPARE(model.data(model.index(0,StationAutoModel::Automatic)).toString(),QString("校核异常"));
        QVERIFY(model.data(model.index(0,StationAutoModel::Reason)).toString().contains("合位失败"));
        QVERIFY(rows[0].reason.contains("合位异常"));snapshot.lifecycle.removeAt(2);rows=StationAutoSummary::rows(snapshot);QVERIFY(rows[0].status!="PASS");
    }
    void cycleSummaryUsesFrozenSequenceVersion(){
        BackendVerificationSnapshot snapshot;snapshot.context.sourceKind="STATION_AUTO_YX";
        snapshot.context.basis={{"outputSequence","0-1-0"},{"sequenceVersion",3}};
        snapshot.context.channels={0};snapshot.context.mappings={point(1)};snapshot.state="CAPTURED";
        for(const QString &stage:QStringList{"INIT","ACTION","RESET"}){
            StationAutoYxResult result{1,"PASS",{},{},{},stage};
            BackendLifecycleEvent event;event.action="AUTO_RESULT";event.reason=StationAutoRepository::resultJson(result);snapshot.lifecycle.append(event);
        }
        auto rows=StationAutoSummary::rows(snapshot);QCOMPARE(rows[0].localStatus,QString("PASS"));
        QCOMPARE(rows[0].received,QString("3/3 阶段"));
        snapshot.context.basis["sequenceVersion"]=2;
        rows=StationAutoSummary::rows(snapshot);QCOMPARE(rows[0].localStatus,QString("SKIP"));
        QCOMPARE(rows[0].received,QString("3/5 阶段"));
        for(const QString &stage:QStringList{"BASELINE","FINAL"}){
            StationAutoYxResult result{1,"PASS",{},{},{},stage};
            BackendLifecycleEvent event;event.action="AUTO_RESULT";event.reason=StationAutoRepository::resultJson(result);snapshot.lifecycle.append(event);
        }
        rows=StationAutoSummary::rows(snapshot);QCOMPARE(rows[0].localStatus,QString("PASS"));
        QCOMPARE(rows[0].received,QString("5/5 阶段"));
    }
    void automaticColumnSummarizesAllStages_data(){
        QTest::addColumn<QStringList>("statuses");QTest::addColumn<QString>("expected");QTest::addColumn<QString>("localStatus");
        const QStringList passed{"PASS","PASS","PASS","PASS","PASS"};
        QTest::newRow("not-started")<<QStringList{}<<QString("待校核")<<QString("UNTESTED");
        QTest::newRow("all-passed-awaiting-backend")<<passed<<QString("通过")<<QString("PASS");
        QTest::newRow("final-missing")<<QStringList{"PASS","PASS","PASS","PASS"}<<QString("未完成")<<QString("SKIP");
        const QStringList stages{"initial","baseline","action","reset","final"};
        for(int i=0;i<stages.size();++i){auto statuses=passed;statuses[i]="FAIL";
            QTest::newRow(stages[i].toLatin1().constData())<<statuses<<QString("校核异常")<<QString("FAIL");}
        auto statuses=passed;statuses[3]="TIMEOUT";
        QTest::newRow("reset-timeout")<<statuses<<QString("校核异常")<<QString("TIMEOUT");
        statuses=passed;statuses[2]="UNKNOWN";
        QTest::newRow("action-unknown")<<statuses<<QString("结果未知")<<QString("UNKNOWN");
        statuses=passed;statuses[4]="SKIP";
        QTest::newRow("final-skipped")<<statuses<<QString("未完成")<<QString("SKIP");
    }
    void automaticColumnSummarizesAllStages(){
        QFETCH(QStringList,statuses);QFETCH(QString,expected);QFETCH(QString,localStatus);
        BackendVerificationSnapshot snapshot;snapshot.context.basis={{"outputSequence","0-1-0"}};
        snapshot.context.mappings={point(1)};snapshot.state=statuses.isEmpty()?"":"CAPTURED";
        const QStringList stages{"INIT","BASELINE","ACTION","RESET","FINAL"};
        for(int i=0;i<statuses.size();++i){StationAutoYxResult result{1,statuses[i],{},{},{},stages[i]};
            BackendLifecycleEvent event;event.action="AUTO_RESULT";event.reason=StationAutoRepository::resultJson(result);snapshot.lifecycle.append(event);}
        const auto rows=StationAutoSummary::rows(snapshot);QCOMPARE(rows.size(),1);QCOMPARE(rows[0].localStatus,localStatus);
        StationAutoModel model;model.load(rows);
        QCOMPARE(model.data(model.index(0,StationAutoModel::Automatic)).toString(),expected);
        QCOMPARE(model.data(model.index(0,StationAutoModel::Automatic),Qt::UserRole+2).toString(),
            localStatus=="PASS" || localStatus=="UNTESTED"?localStatus
                :localStatus=="SKIP"?QString("AUTO_INCOMPLETE"):localStatus=="UNKNOWN"?QString("AUTO_UNKNOWN"):QString("FAIL"));
        if(expected=="校核异常" || expected=="未完成" || expected=="结果未知"){
            const auto reason=model.data(model.index(0,StationAutoModel::Reason)).toString();
            QVERIFY(!reason.isEmpty());
            if(!rows[0].automaticSummary.isEmpty())QVERIFY(reason.contains(rows[0].automaticSummary));
        }
        if(localStatus=="PASS")QCOMPARE(model.data(model.index(0,StationAutoModel::Result)).toString(),QString("待后台核对"));
        for(int i=0;i<statuses.size();++i)QVERIFY(rows[0].detail.contains(stages[i]+" · "+statuses[i]));
    }
    void automaticColumnTracksCurrentStage(){
        StationAutoRow row;row.mapping=point(1);StationAutoModel model;model.load({row});
        QSignalSpy changed(&model,&QAbstractItemModel::dataChanged);
        const QStringList stages{"INIT","BASELINE","ACTION","RESET","FINAL","OTHER"};
        const QStringList expected{"初始分位置分中","初始分位总召中","合位校核中","分位校核中","终态分位校核中","执行中"};
        for(int i=0;i<stages.size();++i){model.checking(1,stages[i]);
            QCOMPARE(model.data(model.index(0,StationAutoModel::Automatic)).toString(),expected[i]);
            QCOMPARE(model.data(model.index(0,StationAutoModel::Automatic),Qt::UserRole+2).toString(),QString("SENDING"));
            QCOMPARE(model.data(model.index(0,StationAutoModel::Result)).toString(),QString("执行中"));}
        QCOMPARE(changed.size(),stages.size());model.checking(99,"INIT");QCOMPARE(changed.size(),stages.size());
    }
    void automaticDisplayPreservesFrozenReasonsAndExecutionEvidence(){
        BackendVerificationSnapshot snapshot;snapshot.state="INTERRUPTED";snapshot.context.sourceKind="STATION_AUTO_YX";
        snapshot.context.basis={{"outputSequence","0-1-0"},{"sequenceVersion",3}};
        QJsonArray plans;
        for(int id=1;id<=7;++id){auto mapping=point(id);if(id==1)mapping.scdPointId=0;
            snapshot.context.mappings.append(mapping);
            plans.append(QJsonObject{{"masterId",id},{"error",id==1?QString("缺少映射"):id==2?QString("目标 IED 未接入"):QString()}});}
        snapshot.context.basis["points"]=plans;
        const auto append=[&](int id,const QString &stage,const QString &status){
            StationAutoYxResult result{id,status,{},{},QString("本阶段原因"),stage};
            BackendLifecycleEvent event;event.action="AUTO_RESULT";event.reason=StationAutoRepository::resultJson(result);
            snapshot.lifecycle.append(event);
        };
        append(1,"INIT","SKIP");append(2,"INIT","SKIP");
        append(3,"INIT","PASS");append(3,"ACTION","FAIL");append(3,"RESET","PASS");
        append(4,"INIT","PASS");append(4,"CYCLE","SKIP");append(5,"INIT","UNKNOWN");
        append(7,"INIT","PASS");append(7,"ACTION","FAIL");append(7,"RESET","UNKNOWN");
        auto rows=StationAutoSummary::rows(snapshot);QCOMPARE(rows.size(),7);
        QCOMPARE(rows[6].localStatus,QString("UNKNOWN")); // Persisted aggregation remains unchanged.
        rows[1].readinessReason.clear();rows[2].readinessReason="目标 IED 已断开";
        StationAutoModel model;model.load(rows);StationAutoFilter filter;filter.setSourceModel(&model);filter.filter("",true);
        const QStringList expected{"不可校核","不可校核","校核异常","未完成","结果未知","未完成","校核异常"};
        const QStringList statuses{"BLOCKED","BLOCKED","FAIL","AUTO_INCOMPLETE","AUTO_UNKNOWN","AUTO_INCOMPLETE","FAIL"};
        for(int row=0;row<expected.size();++row){const auto index=model.index(row,StationAutoModel::Automatic);
            QCOMPARE(model.data(index).toString(),expected[row]);QCOMPARE(model.data(index,Qt::UserRole+2).toString(),statuses[row]);}
        QCOMPARE(filter.rowCount(),7);
        QVERIFY(model.data(model.index(1,StationAutoModel::Reason)).toString().contains("目标 IED 未接入"));
        QVERIFY(model.data(model.index(5,StationAutoModel::Reason)).toString().contains("未完成"));
        QVERIFY(!model.data(model.index(5,StationAutoModel::Reason)).toString().contains("待执行"));
        QVERIFY(model.data(model.index(6,StationAutoModel::Reason)).toString().contains("合位失败"));
        QVERIFY(rows[6].detail.contains("RESET · UNKNOWN"));
        StationAutoProjection projection;projection.reset(snapshot);StationAutoModel restored;restored.load(projection.rows());
        for(int row=0;row<expected.size();++row)
            QCOMPARE(restored.data(restored.index(row,StationAutoModel::Automatic)).toString(),expected[row]);
        model.load(rows,true);QCOMPARE(model.data(model.index(1,StationAutoModel::Automatic)).toString(),QString("待校核"));
        QCOMPARE(model.data(model.index(5,StationAutoModel::Automatic)).toString(),QString("待校核"));
    }
    void offlinePointStaysBlockedForCompletedRun(){
        ProjectFixture fixture;QVERIFY(configure(fixture));const auto basis=StationRemoteCheckRepository::read(fixture.directory.path());
        AutoTransport transport;bind(transport,basis);transport.requireRegisteredReferences=true;
        for(const auto &ref:transport.addresses.keys())transport.registeredReferences.insert(ref);
        PointMappingRecord offline;for(const auto &mapping:basis.masterRows)if(mapping.scdPointId>0){offline=mapping;break;}
        QVERIFY(offline.scdPointId>0);transport.registeredReferences.remove(offline.scdReference);
        ImportPageState imports(nullptr,nullptr,nullptr,nullptr,&transport);imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        auto *simulation=qobject_cast<SimulationPageState*>(imports.simulation());auto *automatic=simulation->automaticState();
        auto *backend=qobject_cast<BackendVerificationState*>(simulation->backend());QTRY_VERIFY(automatic->canStart());
        automatic->filter(offline.masterPointName,false);QCOMPARE(automatic->table()->rowCount(),1);
        const auto text=[&]{return automatic->table()->data(automatic->table()->index(0,StationAutoModel::Automatic)).toString();};
        QCOMPARE(text(),QString("不可校核"));automatic->start(10);QTRY_VERIFY(backend->canImport());
        QCOMPARE(text(),QString("不可校核"));QCOMPARE(transport.updates,3);
        transport.registeredReferences.insert(offline.scdReference);emit transport.channelStateChanged();
        QCOMPARE(text(),QString("不可校核"));
        const auto saved=BackendVerificationRepository::read(fixture.directory.path(),backend->snapshot().runId);
        QVERIFY(saved.error.isEmpty());StationAutoModel restored;restored.load(StationAutoSummary::rows(saved));
        const int row=restored.rowForPoint(offline.masterPointId);QVERIFY(row>=0);
        QCOMPARE(restored.data(restored.index(row,StationAutoModel::Automatic)).toString(),QString("不可校核"));
        QVERIFY(restored.data(restored.index(row,StationAutoModel::Reason)).toString().contains("目标 IED"));
    }
    void incrementalProjectionPreservesEvidenceAndMappingErrors(){
        BackendVerificationSnapshot snapshot;snapshot.state="RUNNING";snapshot.context.sourceKind="STATION_AUTO_YX";
        snapshot.context.sourceRunId="frozen-run";snapshot.context.channels={0,1};
        auto duplicate=point(2);duplicate.masterIoa=1;
        snapshot.context.mappings={point(1),duplicate,point(3)};
        snapshot.context.basis={{"outputSequence","0-1-0"},{"points",QJsonArray{
            QJsonObject{{"masterId",1}},QJsonObject{{"masterId",2}},QJsonObject{{"masterId",3},{"children",QJsonArray{QJsonObject{{"id",42},{"text","子信号"}}}}}}}};
        StationAutoProjection projection;projection.reset(snapshot);
        StationAutoModel model;model.load(projection.rows());
        QAbstractItemModelTester tester(&model,QAbstractItemModelTester::FailureReportingMode::QtTest);
        QSignalSpy reset(&model,&QAbstractItemModel::modelReset),changed(&model,&QAbstractItemModel::dataChanged);
        const auto compare=[&]{
            StationAutoModel expected;expected.load(StationAutoSummary::rows(snapshot));
            QCOMPARE(model.rowCount(),expected.rowCount());QCOMPARE(model.statistics(),expected.statistics());
            for(int row=0;row<expected.rowCount();++row){
                QCOMPARE(model.row(row).detail,expected.row(row).detail);
                QCOMPARE(model.row(row).mappingReason,expected.row(row).mappingReason);
                for(int column=0;column<expected.columnCount();++column){
                    const auto actualIndex=model.index(row,column),expectedIndex=expected.index(row,column);
                    QCOMPARE(model.data(actualIndex),expected.data(expectedIndex));
                    for(int role=Qt::UserRole;role<=Qt::UserRole+8;++role)
                        QCOMPARE(model.data(actualIndex,role),expected.data(expectedIndex,role));
                }
            }
        };
        compare();QVERIFY(!model.row(0).mappingReason.isEmpty());QVERIFY(!model.row(1).mappingReason.isEmpty());
        const auto lifecycle=[](int id,const QString &stage,const QString &status){
            StationAutoYxResult result;result.masterId=id;result.stage=stage;result.status=status;
            result.startedAt=QDateTime::fromMSecsSinceEpoch(1000,QTimeZone::UTC);result.finishedAt=result.startedAt.addSecs(1);
            result.reason=status=="FAIL"?QString("阶段失败"):QString();
            BackendLifecycleEvent event;event.action="AUTO_RESULT";event.reason=StationAutoRepository::resultJson(result);
            event.timestamp=result.finishedAt.addSecs(1);return event;
        };
        BackendLifecycleEvent malformed;malformed.action="AUTO_RESULT";malformed.reason="invalid json";
        auto ignored=lifecycle(99,"ACTION","PASS");
        QVERIFY(projection.appendResults({malformed,ignored,{}}).isEmpty());
        snapshot.lifecycle+={malformed,ignored,{}};
        const QVector<BackendLifecycleEvent> first{lifecycle(1,"INIT","PASS"),lifecycle(3,"ACTION","FAIL")};
        snapshot.lifecycle+=first;auto updates=projection.appendResults(first);QCOMPARE(updates.size(),2);
        model.updateRows(updates);compare();
        MasterStationYxEvent event;event.ioa=1;event.value=true;event.channel=1;event.stage="ACTION";
        event.receivedTime=QDateTime::fromMSecsSinceEpoch(3000,QTimeZone::UTC);event.sourceTime=event.receivedTime;
        snapshot.master.append(event);updates=projection.appendCapture({event},snapshot.state);QCOMPARE(updates.size(),2);
        model.updateRows(updates);compare();
        event.ioa=999;QVERIFY(projection.appendCapture({event},snapshot.state).isEmpty());snapshot.master.append(event);
        QVector<BackendLifecycleEvent> final;
        for(const auto &stage:QStringList{"INIT","BASELINE","ACTION","RESET","FINAL"})final.append(lifecycle(3,stage,"PASS"));
        snapshot.lifecycle+=final;model.updateRows(projection.appendResults(final));compare();
        snapshot.state="CAPTURED";updates=projection.appendCapture({},snapshot.state);QCOMPARE(updates.size(),3);
        model.updateRows(updates);compare();QCOMPARE(reset.size(),0);QVERIFY(changed.size()>0);
        model.checking(3,"ACTION");QCOMPARE(model.statistics().value("received").toInt(),0);
        model.updateRows({});QCOMPARE(reset.size(),0);
        snapshot.state="VERIFIED";snapshot.sourceFile="history.csv";snapshot.checkRevisionId=1;
        BackendHistoryEventRecord history;history.sourceLine=8;history.object="主站信号3";snapshot.history={history};
        for(int channel:{0,1})for(const auto &stage:QStringList{"ACTION","RESET"}){
            BackendVerifyResult result;result.ioa=3;result.channel=channel;result.stage=stage;
            result.status="PASS";result.backendEventIndex=0;snapshot.results.append(result);
        }
        projection.reset(snapshot);model.load(projection.rows());compare();QCOMPARE(model.row(2).status,QString("PASS"));
        model.updateRows(projection.rows(),true);QCOMPARE(model.statistics().value("received").toInt(),0);
        QCOMPARE(model.row(2).status,QString("UNTESTED"));QVERIFY(model.row(2).detail.contains("显示已清空"));
        snapshot={};projection.reset(snapshot);model.load(projection.rows());compare();QCOMPARE(model.rowCount(),0);
    }
    void statusNotificationsDoNotResetAutomaticTable(){
        ProjectFixture fixture;QVERIFY(configure(fixture));
        AutoTransport transport;bind(transport,StationRemoteCheckRepository::read(fixture.directory.path()));
        ImportPageState imports(nullptr,nullptr,nullptr,nullptr,&transport);imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        auto *simulation=qobject_cast<SimulationPageState*>(imports.simulation());auto *automatic=simulation->automaticState();
        auto *backend=qobject_cast<BackendVerificationState*>(simulation->backend());QTRY_VERIFY(automatic->canStart());
        QSignalSpy reset(automatic->table(),&QAbstractItemModel::modelReset);
        QSignalSpy changes(automatic->table(),&QAbstractItemModel::dataChanged);
        QSignalSpy appended(backend,&BackendVerificationState::captureAppended);
        for(int i=0;i<10;++i){backend->filter(0,QString::number(i),false);backend->showDetails(-1);
            QVERIFY(QMetaObject::invokeMethod(backend,"changed",Qt::DirectConnection));emit transport.channelStateChanged();}
        QCOMPARE(reset.size(),0);QCOMPARE(changes.size(),0);
        int resetsAtCapture=-1;
        connect(backend,&BackendVerificationState::snapshotChanged,this,[&]{
            if(backend->snapshot().state=="RUNNING")resetsAtCapture=reset.size();
        });
        automatic->start(10);QTRY_VERIFY2(backend->canImport(),qPrintable(automatic->message()+" / "+automatic->phase()+" / "+backend->message()+" / "+backend->snapshot().error+" / "+backend->snapshot().state));
        QVERIFY(resetsAtCapture>=0);QCOMPARE(reset.size(),resetsAtCapture);QVERIFY(appended.size()>0);QVERIFY(changes.size()>0);
        QCOMPARE(automatic->statistics().value("received").toInt(),2);
        const auto expected=StationAutoSummary::rows(backend->snapshot());
        for(int i=0;i<expected.size();++i){
            automatic->showDetails(i);QCOMPARE(automatic->detail(),expected[i].detail);
        }
        backend->filter(0,{},false);QCOMPARE(reset.size(),resetsAtCapture);
    }
    void otherModesCannotDispatchStationAutomaticTasks(){
        ProjectFixture fixture;QVERIFY(configure(fixture));QSqlQuery query(fixture.db);
        QVERIFY(query.exec("UPDATE project SET point_match_mode='master_station_simulation'"));
        AutoTransport transport;ImportPageState imports(nullptr,nullptr,nullptr,nullptr,&transport);
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));QTRY_VERIFY(imports.hasProject());
        auto *automatic=qobject_cast<SimulationPageState*>(imports.simulation())->automaticState();
        QVERIFY(!automatic->canStart());automatic->start(10);QCOMPARE(transport.updates,0);QVERIFY(!automatic->busy());
    }
    void followCurrentPointTracksOnlyActionAndReset(){
        ProjectFixture fixture;QVERIFY(configure(fixture));
        const auto snapshot=StationRemoteCheckRepository::read(fixture.directory.path());
        QVector<PointMappingRecord> executable;
        for(const auto &point:snapshot.masterRows)if(point.scdPointId>0)executable.append(point);
        QCOMPARE(executable.size(),2);
        AutoTransport transport;transport.giDelayMs=100;bind(transport,snapshot);
        ImportPageState imports(nullptr,nullptr,nullptr,nullptr,&transport);
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        auto *simulation=qobject_cast<SimulationPageState*>(imports.simulation());
        auto *automatic=simulation->automaticState();
        auto *backend=qobject_cast<BackendVerificationState*>(simulation->backend());
        QTRY_VERIFY(automatic->canStart());
        QSignalSpy dispatched(automatic,&StationRemoteAutoState::currentPointDispatched);
        connect(&transport,&PointMatchTransport::updateFinished,this,[&](quint64 id,PointMatchTransport::UpdateResult){
            if(id<=2)QCOMPARE(dispatched.size(),0); // Initialization does not select a point.
        });
        automatic->start(10);
        QTRY_VERIFY(backend->canImport());
        QCOMPARE(transport.giCount,0);
        QCOMPARE(dispatched.size(),4);
        for(int i=0;i<executable.size();++i){
            QCOMPARE(dispatched[i*2][0].toInt(),executable[i].masterPointId);
            QCOMPARE(dispatched[i*2+1][0].toInt(),executable[i].masterPointId);
        }
        const int first=executable[0].masterPointId,second=executable[1].masterPointId;
        QVERIFY(automatic->visibleRowForPoint(first)>=0);
        QVERIFY(automatic->visibleRowForPoint(second)>=0);
        automatic->filter(executable[1].masterPointName,false);
        QCOMPARE(automatic->visibleRowForPoint(first),-1);
        QCOMPARE(automatic->visibleRowForPoint(second),0);
        automatic->filter("没有匹配的点",true);
        QCOMPARE(automatic->visibleRowForPoint(second),-1);
        QCOMPARE(automatic->visibleRowForPoint(-1),-1);
    }
    void followCurrentPointRespectsSwitchAndFilter(){
        ProjectFixture fixture;QVERIFY(configure(fixture));
        const auto snapshot=StationRemoteCheckRepository::read(fixture.directory.path());
        AutoTransport transport;bind(transport,snapshot);
        ImportPageState imports(nullptr,nullptr,nullptr,nullptr,&transport);WorkflowState workflow;
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        auto *automatic=qobject_cast<SimulationPageState*>(imports.simulation())->automaticState();
        QTRY_VERIFY(automatic->canStart());workflow.setNavigation(imports.workflowNavigation());workflow.setCurrentPage(3);
        QQmlApplicationEngine engine;QSignalSpy warnings(&engine,&QQmlEngine::warnings);
        engine.setInitialProperties({{"imports",QVariant::fromValue(&imports)},{"workflow",QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml"));QVERIFY(!engine.rootObjects().isEmpty());
        auto *window=qobject_cast<QQuickWindow*>(engine.rootObjects().first());QVERIFY(window);
        auto *follow=find(window->contentItem(),"chk_simulation_follow");QVERIFY(follow);
        auto *table=find(window->contentItem(),"tbv_simulation_points");QVERIFY(table);
        auto *search=find(window->contentItem(),"le_simulation_search");QVERIFY(search);
        QVERIFY(follow->property("checked").toBool());
        QSignalSpy dispatched(automatic,&StationRemoteAutoState::currentPointDispatched);
        automatic->start(200);
        QTRY_VERIFY(!dispatched.isEmpty());
        const int id=dispatched.first().first().toInt();
        const int row=automatic->visibleRowForPoint(id);QVERIFY(row>=0);
        QTRY_COMPARE(table->property("selectedRow").toInt(),row);
        QVERIFY(follow->setProperty("checked",false));
        QTRY_COMPARE(table->property("selectedRow").toInt(),-1);
        QVERIFY(follow->setProperty("checked",true));
        QTRY_COMPARE(table->property("selectedRow").toInt(),row);
        QVERIFY(search->setProperty("text",QString("no matching point")));
        QVERIFY(QMetaObject::invokeMethod(search,"textEdited"));
        QTRY_COMPARE(automatic->table()->rowCount(),0);
        QTRY_VERIFY(dispatched.size()>=2);
        QCOMPARE(table->property("selectedRow").toInt(),-1);
        QCOMPARE(search->property("text").toString(),QString("no matching point"));
        QVERIFY(follow->setProperty("checked",false));
        QTRY_VERIFY(dispatched.size()>=3);
        QCOMPARE(table->property("selectedRow").toInt(),-1);
        automatic->finishSending();QTRY_VERIFY(!automatic->busy());
        QCOMPARE(warnings.size(),0);
    }
    void executionProgressTracksSettledPoints_data(){
        QTest::addColumn<bool>("feedback");
        QTest::newRow("normal-feedback")<<true;
        QTest::newRow("feedback-timeout")<<false;
    }
    void executionProgressTracksSettledPoints(){
        QFETCH(bool,feedback);
        AutoTransport transport;transport.feedback=feedback;
        transport.addresses={{point(1).scdReference,1},{point(2).scdReference,2}};
        auto invalid=point(3);invalid.scdPointId=0;
        StationAutoYx engine(&transport);QSignalSpy finished(&engine,&StationAutoYx::finished);
        QCOMPARE(engine.progress().total,0);QCOMPARE(engine.progress().processed,0);
        int cyclesStarted=0;
        connect(&engine,&StationAutoYx::stageStarted,&engine,[&](int id,const QString &stage){
            const auto progress=engine.progress();
            QCOMPARE(progress.total,2);
            if(stage=="INIT"){
                QCOMPARE(progress.initialized,id-1);QCOMPARE(progress.processed,0);
            }else if(stage=="ACTION" || stage=="RESET"){
                QCOMPARE(progress.initialized,2);QCOMPARE(progress.processed,id-1);
                QCOMPARE(progress.currentPointNo,id);QCOMPARE(progress.currentPointName,point(id).masterPointName);
                ++cyclesStarted;
            }else if(stage=="FINAL")QCOMPARE(progress.processed,2);
        });
        QVERIFY(engine.start(StationAutoYx::prepare({point(1),point(2),invalid},&transport),{0},10,40));
        QCOMPARE(engine.progress().total,2);QCOMPARE(engine.progress().processed,0);
        QTRY_COMPARE(finished.size(),1);QCOMPARE(cyclesStarted,4);
        QCOMPARE(engine.progress().processed,2);QCOMPARE(engine.progress().total,2);
        QVERIFY(engine.progress().currentPointName.isEmpty());
        QVERIFY(engine.start(StationAutoYx::prepare({point(1),point(2)},&transport),{0},10,40));
        QCOMPARE(engine.progress().initialized,0);QCOMPARE(engine.progress().processed,0);
        engine.finishSending();QTRY_COMPARE(finished.size(),2);
        QCOMPARE(engine.progress().processed,0);
    }
    void outputCycleInitializesAllAndWaitsForBothEdges(){
        AutoTransport transport;transport.feedback=false;
        transport.addresses={{point(1).scdReference,1},{point(2).scdReference,2}};
        StationAutoYx engine(&transport);QSignalSpy results(&engine,&StationAutoYx::resultReady),finished(&engine,&StationAutoYx::finished);
        QVERIFY(engine.start(StationAutoYx::prepare({point(1),point(2)},&transport),{0},20,80));
        QTRY_COMPARE(finished.size(),1);QCOMPARE(transport.updates,6);QCOMPARE(transport.giCount,0);
        QCOMPARE(transport.sentValues,QVector<bool>({false,false,true,false,true,false}));
        QCOMPARE(transport.sentReferences,QVector<QString>({point(1).scdReference,point(2).scdReference,point(1).scdReference,
            point(1).scdReference,point(2).scdReference,point(2).scdReference}));
        QCOMPARE(results.size(),6);int missing=0;
        for(const auto &arguments:results){const auto result=qvariant_cast<StationAutoYxResult>(arguments[0]);
            if(result.stage=="ACTION" || result.stage=="RESET"){QCOMPARE(result.status,QString("TIMEOUT"));++missing;}}
        QCOMPARE(missing,4);QVERIFY(finished[0][0].toBool());
    }
    void outputCycleConvertsInvertedInputsAndKeepsChannels(){
        AutoTransport transport;transport.participating={0,1};auto second=point(2);second.rcdNegative=1;
        transport.addresses={{point(1).scdReference,1},{second.scdReference,2}};transport.inverted.insert(second.scdReference);
        StationAutoYx engine(&transport);QSignalSpy results(&engine,&StationAutoYx::resultReady),finished(&engine,&StationAutoYx::finished);
        QSignalSpy displayed(&engine,&StationAutoYx::simulatedValueUpdated);
        QVERIFY(engine.start(StationAutoYx::prepare({point(1),second},&transport),{0,1},10,200));
        QTRY_COMPARE(finished.size(),1);QVERIFY(finished[0][0].toBool());QCOMPARE(transport.updates,6);QCOMPARE(transport.giCount,0);
        QCOMPARE(transport.sentValues,QVector<bool>({false,true,true,false,false,true}));
        QCOMPARE(displayed.size(),6);for(int i=0;i<displayed.size();++i)QCOMPARE(displayed[i][1].toBool(),transport.sentValues[i]);
        QCOMPARE(results.size(),6);for(const auto &arguments:results)QCOMPARE(qvariant_cast<StationAutoYxResult>(arguments[0]).status,QString("PASS"));
        QVERIFY(!transport.values.value(point(1).scdReference));QVERIFY(transport.values.value(second.scdReference));
    }
    void pauseResumeDoesNotResendAndStopSettlesRequest(){
        AutoTransport transport;transport.addresses={{point(1).scdReference,1},{point(2).scdReference,2}};
        StationAutoYx engine(&transport);QSignalSpy finished(&engine,&StationAutoYx::finished);
        connect(&engine,&StationAutoYx::dispatched,&engine,[&](int id,bool,bool,const QString &stage){if(id==1 && stage=="ACTION")engine.pause();});
        QVERIFY(engine.start(StationAutoYx::prepare({point(1),point(2)},&transport),{0},20,200));
        QTRY_VERIFY(engine.paused());QCOMPARE(transport.updates,4);QVERIFY(!transport.values.value(point(1).scdReference));
        QCOMPARE(engine.progress().processed,1);QCOMPARE(engine.progress().total,2);
        QTest::qWait(60);QCOMPARE(transport.updates,4);engine.resume();QTRY_COMPARE(finished.size(),1);QCOMPARE(transport.updates,6);
        transport.ack=false;QSignalSpy results(&engine,&StationAutoYx::resultReady);
        QVERIFY(engine.start(StationAutoYx::prepare({point(1)},&transport),{0},10,200));
        QTRY_COMPARE(transport.updates,7);engine.stop();QVERIFY(engine.active());QTRY_VERIFY(!engine.active());
        QCOMPARE(transport.updates,7);QVERIFY(!finished.last()[0].toBool());QVERIFY(!results.isEmpty());
    }
    void finishSendingWaitsForUpdateAndFeedback_data(){
        QTest::addColumn<bool>("pauseBeforeFinish");QTest::addColumn<bool>("updated");QTest::addColumn<bool>("feedback");
        QTest::addColumn<QString>("expectedStatus");
        QTest::newRow("in-flight-update-and-feedback")<<false<<true<<true<<QString("PASS");
        QTest::newRow("paused-with-missing-feedback")<<true<<true<<false<<QString("TIMEOUT");
        QTest::newRow("rejected-update")<<false<<false<<false<<QString("FAIL");
    }
    void finishSendingWaitsForUpdateAndFeedback(){
        QFETCH(bool,pauseBeforeFinish);QFETCH(bool,updated);QFETCH(bool,feedback);QFETCH(QString,expectedStatus);
        AutoTransport transport;const auto first=point(1);transport.addresses[first.scdReference]=1;
        StationAutoYx engine(&transport);QSignalSpy results(&engine,&StationAutoYx::resultReady),finished(&engine,&StationAutoYx::finished);
        connect(&engine,&StationAutoYx::resultReady,&engine,[&](const StationAutoYxResult &result){if(result.stage=="INIT")transport.ack=false;});
        engine.finishSending();QVERIFY(!engine.active());
        QVERIFY(engine.start(StationAutoYx::prepare({first},&transport),{0},10,100));QTRY_COMPARE(transport.updates,2);
        if(pauseBeforeFinish)engine.pause();engine.finishSending();engine.finishSending();QVERIFY(engine.finishing());QVERIFY(!engine.paused());QVERIFY(finished.isEmpty());
        transport.ack=true;transport.feedback=feedback;
        if(updated)transport.values[first.scdReference]=true;
        emit transport.updateFinished(transport.requests.last(),updated?PointMatchTransport::UpdateResult::Updated:PointMatchTransport::UpdateResult::Rejected);
        if(updated && feedback){PointMatchSoeSample sample;sample.ioa=1;sample.value=true;sample.cause=3;
            sample.sourceTime=transport.sends.last();sample.receivedTime=QDateTime::currentDateTimeUtc();emit transport.soeSampleReceived(sample);}
        QTRY_COMPARE(finished.size(),1);QVERIFY(finished[0][0].toBool());QVERIFY(!engine.active());QCOMPARE(transport.updates,3);
        QCOMPARE(results.size(),3);bool action=false;
        for(const auto &arguments:results){const auto result=qvariant_cast<StationAutoYxResult>(arguments[0]);
            if(result.stage=="ACTION"){action=true;QCOMPARE(result.status,expectedStatus);}}
        QVERIFY(action);QVERIFY(!transport.values.value(first.scdReference));
    }
    void resetUpdateFailureStopsBeforeNextPoint(){
        AutoTransport transport;transport.addresses={{point(1).scdReference,1},{point(2).scdReference,2}};
        StationAutoYx engine(&transport);QSignalSpy results(&engine,&StationAutoYx::resultReady),finished(&engine,&StationAutoYx::finished);
        connect(&engine,&StationAutoYx::resultReady,&engine,[&](const StationAutoYxResult &result){
            if(result.masterId==1 && result.stage=="ACTION")transport.failReference=point(1).scdReference;
        });
        QVERIFY(engine.start(StationAutoYx::prepare({point(1),point(2)},&transport),{0},10,200));
        QTRY_COMPARE(finished.size(),1);QVERIFY(!finished[0][0].toBool());QCOMPARE(transport.updates,4);
        QCOMPARE(engine.progress().processed,1);QCOMPARE(engine.progress().total,2);
        QVERIFY(transport.values.value(point(1).scdReference));QVERIFY(!transport.values.value(point(2).scdReference));
        bool failed=false;for(const auto &arguments:results){const auto result=qvariant_cast<StationAutoYxResult>(arguments[0]);
            failed|=result.stage=="RESET" && result.status=="FAIL";QVERIFY(result.masterId!=2 || result.stage!="ACTION");}QVERIFY(failed);
    }
    void finalStateDoesNotTriggerInterrogation(){
        AutoTransport transport;transport.participating={0,1,2,3};transport.addresses[point(1).scdReference]=1;
        StationAutoYx engine(&transport);QSignalSpy results(&engine,&StationAutoYx::resultReady),finished(&engine,&StationAutoYx::finished);
        QVERIFY(engine.start(StationAutoYx::prepare({point(1)},&transport),{0,1,2,3},10,200));
        QTRY_COMPARE(finished.size(),1);QVERIFY(finished[0][0].toBool());QCOMPARE(transport.updates,3);QCOMPARE(transport.giCount,0);
        QCOMPARE(results.size(),3);for(const auto &arguments:results)QCOMPARE(qvariant_cast<StationAutoYxResult>(arguments[0]).status,QString("PASS"));
    }
    void finishDuringResetDelayPreservesMinimumInterval(){
        AutoTransport transport;transport.addresses={{point(1).scdReference,1},{point(2).scdReference,2}};
        StationAutoYx engine(&transport);QSignalSpy finished(&engine,&StationAutoYx::finished);
        connect(&engine,&StationAutoYx::resultReady,&engine,[&](const StationAutoYxResult &result){
            if(result.masterId==1 && result.stage=="ACTION")QTimer::singleShot(0,&engine,[&]{engine.finishSending();});
        });
        QVERIFY(engine.start(StationAutoYx::prepare({point(1),point(2)},&transport),{0},80,300));
        QTRY_COMPARE(finished.size(),1);QVERIFY(finished[0][0].toBool());QCOMPARE(transport.updates,4);
        QVERIFY(transport.sends[2].msecsTo(transport.sends[3])>=75);
        QVERIFY(!transport.values.value(point(1).scdReference));QVERIFY(!transport.values.value(point(2).scdReference));
    }
    void finishDuringInitializationDoesNotWaitForInterval_data(){
        QTest::addColumn<bool>("pendingAck");QTest::newRow("in-flight-update")<<true;QTest::newRow("settling-before-baseline")<<false;
    }
    void finishDuringInitializationDoesNotWaitForInterval(){
        QFETCH(bool,pendingAck);AutoTransport transport;transport.ack=!pendingAck;transport.addresses[point(1).scdReference]=1;
        StationAutoYx engine(&transport);QSignalSpy finished(&engine,&StationAutoYx::finished);
        QVERIFY(engine.start(StationAutoYx::prepare({point(1)},&transport),{0},1000,500));QTRY_COMPARE(transport.updates,1);
        engine.finishSending();if(pendingAck)emit transport.updateFinished(transport.requests.first(),PointMatchTransport::UpdateResult::Updated);
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(),1,200);QVERIFY(finished[0][0].toBool());QCOMPARE(transport.updates,1);QCOMPARE(transport.giCount,0);
    }
    void finishSendingBeforeDispatchDoesNotSend(){
        AutoTransport transport;StationAutoYx engine(&transport);
        QSignalSpy results(&engine,&StationAutoYx::resultReady),finished(&engine,&StationAutoYx::finished);
        QVERIFY(engine.start(StationAutoYx::prepare({point(1),point(2)},&transport),{0},1000,500));
        engine.finishSending();QTRY_COMPARE(finished.size(),1);QCOMPARE(transport.updates,0);QVERIFY(!engine.active());
        QVERIFY(finished[0][0].toBool());QCOMPARE(results.size(),2);
        for(const auto &arguments:results)QCOMPARE(qvariant_cast<StationAutoYxResult>(arguments[0]).status,QString("SKIP"));
    }
    void rejectedUpdatesAndInvalidInput(){
        AutoTransport transport;transport.failReference=point(1).scdReference;
        StationAutoYx engine(&transport);QSignalSpy results(&engine,&StationAutoYx::resultReady),finished(&engine,&StationAutoYx::finished);
        QVERIFY(!engine.start({}, {0},200,100));QVERIFY(!engine.start(StationAutoYx::prepare({point(1)},&transport),{0},0,100));
        QVERIFY(engine.start(StationAutoYx::prepare({point(1)},&transport),{0},10,100));
        QTRY_VERIFY(!engine.active());QCOMPARE(transport.updates,1);QCOMPARE(results.size(),2);
        const auto failed=qvariant_cast<StationAutoYxResult>(results[0][0]);QCOMPARE(failed.stage,QString("INIT"));QCOMPARE(failed.status,QString("FAIL"));
        QVERIFY(!finished[0][0].toBool());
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
        automatic->start(10);QTRY_VERIFY(backend->canImport());QCOMPARE(transport.updates,6);
        QVERIFY(automatic->logPromptPending());QVERIFY(automatic->needsLogVerification());
        automatic->dismissLogPrompt();automatic->filter("",false);QVERIFY(!automatic->logPromptPending());
        QCOMPARE(automatic->statistics().value("received").toInt(),2);QVERIFY(!automatic->completed());
        QVERIFY(!imports.workflowNavigation()[4].toMap().value("available").toBool());
        const int run=backend->snapshot().runId;
        const auto csv=historyCsv(snapshot,transport.samples);
        backend->importAndVerifyLog(QUrl::fromLocalFile(fixture.write("auto-history.csv",csv.toUtf8())));QTRY_VERIFY(backend->canExport());QVERIFY(automatic->completed());
        QCOMPARE(fixture.scalar("SELECT COUNT(*) FROM station_auto_acceptance WHERE status='PASS'").toInt(),2);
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
        {
            automatic->filter("",false);
            WorkflowState workflow;workflow.setNavigation(imports.workflowNavigation());workflow.setCurrentPage(3);
            QQmlApplicationEngine engine;engine.setInitialProperties({{"imports",QVariant::fromValue(&imports)},{"workflow",QVariant::fromValue(&workflow)}});
            engine.load(QUrl("qrc:/qml/workflowshell.qml"));QVERIFY(!engine.rootObjects().isEmpty());
            auto *window=qobject_cast<QQuickWindow*>(engine.rootObjects().first());QVERIFY(window);window->resize(1440,900);QTest::qWait(100);
            if(!captures.isEmpty()){
                QVERIFY(QFile::copy(fixture.source.filePath("automatic-report.pdf"),captures+"/automatic-report.pdf"));
                QVERIFY(QFile::copy(excel,captures+"/automatic-report.xlsx"));
                QVERIFY(window->grabWindow().save(captures+"/automatic-completed.png"));
            }
            workflow.setCurrentPage(4);QTRY_COMPARE(workflow.currentPage(),4);QTest::qWait(100);
            auto *events=find(window->contentItem(),"lbl_report_backend_events");QVERIFY(events);
            QVERIFY(events->property("text").toString().contains("一致 4 条"));
            QVERIFY(events->property("text").toString().contains("异常 2 条"));
            if(!captures.isEmpty())QVERIFY(window->grabWindow().save(captures+"/automatic-report.png"));
            auto *failures=find(window->contentItem(),"btn_report_filter_failures");QVERIFY(failures);
            QVERIFY(QMetaObject::invokeMethod(failures,"clicked"));QCOMPARE(reportState->table()->rowCount(),1);
            QQuickItem *detailButton=nullptr;
            QTRY_VERIFY((detailButton=find(window->contentItem(),"btn_report_details_0")) && detailButton->isVisible());
            QVERIFY(detailButton->property("activeFocusOnTab").toBool());
            auto *dialog=window->findChild<QObject*>("dlg_report_details");QVERIFY(dialog);
            detailButton->forceActiveFocus();QTest::keyClick(window,Qt::Key_Space);
            QTRY_VERIFY(dialog->property("visible").toBool());
            QVERIFY(reportState->detail().contains("主站-未关联主站点"));
            QVERIFY(reportState->detail().contains("【阶段与通道证据】"));
            if(!captures.isEmpty())QVERIFY(window->grabWindow().save(captures+"/automatic-details.png"));
            auto *scroll=window->findChild<QObject*>("scv_report_details");QVERIFY(scroll);
            QTRY_VERIFY(scroll->property("contentHeight").toReal()>scroll->property("availableHeight").toReal());
            auto *flickable=scroll->property("contentItem").value<QObject*>();QVERIFY(flickable);
            QVERIFY(flickable->setProperty("contentY",scroll->property("contentHeight").toReal()-scroll->property("availableHeight").toReal()));
            QVERIFY(flickable->property("contentY").toReal()>0);
            window->resize(820,600);QTest::qWait(50);
            QVERIFY(dialog->property("x").toReal()>=0);QVERIFY(dialog->property("y").toReal()>=0);
            QVERIFY(dialog->property("x").toReal()+dialog->property("width").toReal()<=window->width());
            QVERIFY(dialog->property("y").toReal()+dialog->property("height").toReal()<=window->height());
            if(!captures.isEmpty())QVERIFY(window->grabWindow().save(captures+"/automatic-details-narrow.png"));
            QVERIFY(QMetaObject::invokeMethod(dialog,"close"));QTRY_VERIFY(!dialog->property("visible").toBool());
            auto *clear=find(window->contentItem(),"btn_report_clear");QVERIFY(clear);
            QVERIFY(QMetaObject::invokeMethod(clear,"clicked"));QCOMPARE(reportState->table()->rowCount(),3);
        }
        const auto frozen=BackendVerificationRepository::read(fixture.directory.path(),run);
        QCOMPARE(frozen.context.mappings[0].masterPointType,1);QVERIFY(!frozen.lifecycle.isEmpty());
        automatic->start(10);QVERIFY(!automatic->completed());QTRY_VERIFY(backend->snapshot().runId>run);QTRY_VERIFY(backend->canImport());
        QVERIFY(backend->snapshot().sourceFile.isEmpty());QVERIFY(!automatic->completed());QCOMPARE(automatic->statistics().value("passed").toInt(),0);
        QCOMPARE(transport.updates,12);QCOMPARE(BackendVerificationRepository::read(fixture.directory.path(),run).state,QString("VERIFIED"));
    }
    void endButtonFinishesCaptureAndAllowsCurrentLog(){
        ProjectFixture fixture;QVERIFY(configure(fixture));const auto snapshot=StationRemoteCheckRepository::read(fixture.directory.path());
        AutoTransport transport;transport.feedback=false;bind(transport,snapshot);
        ImportPageState imports(nullptr,nullptr,nullptr,nullptr,&transport);WorkflowState workflow;
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        auto *simulation=qobject_cast<SimulationPageState*>(imports.simulation());auto *automatic=simulation->automaticState();
        auto *backend=qobject_cast<BackendVerificationState*>(simulation->backend());QTRY_VERIFY(automatic->canStart());
        workflow.setNavigation(imports.workflowNavigation());workflow.setCurrentPage(3);
        QQmlApplicationEngine engine;QSignalSpy warnings(&engine,&QQmlEngine::warnings);
        engine.setInitialProperties({{"imports",QVariant::fromValue(&imports)},{"workflow",QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml"));QVERIFY(!engine.rootObjects().isEmpty());
        auto *window=qobject_cast<QQuickWindow*>(engine.rootObjects().first());QVERIFY(window);
        auto *end=find(window->contentItem(),"btn_simulation_stop");QVERIFY(end);
        auto *pause=find(window->contentItem(),"btn_simulation_pause");QVERIFY(pause);
        QSignalSpy receipts(&transport,&PointMatchTransport::updateFinished);
        automatic->start(10);QTRY_COMPARE(transport.updates,3);QTRY_COMPARE(receipts.size(),3);
        QTRY_COMPARE(transport.values.size(),2);QVERIFY(end->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(end,"clicked"));
        QVERIFY(automatic->running());QVERIFY(!end->isEnabled());QVERIFY(!pause->isEnabled());
        QVERIFY(!backend->canImport());QVERIFY(!imports.workflowNavigation()[4].toMap().value("available").toBool());
        const auto reference=transport.sentReferences.last();
        transport.feedback=true;
        PointMatchSoeSample sample;sample.ioa=quint32(transport.addresses.value(reference));
        sample.value=transport.values.value(reference);sample.sourceTime=transport.sends.last();
        sample.receivedTime=QDateTime::currentDateTimeUtc();sample.typeId=30;sample.cause=3;sample.hasFullTimestamp=true;
        transport.samples.append(sample);emit transport.soeSampleReceived(sample);
        QTRY_VERIFY(backend->canImport());QVERIFY(!automatic->busy());QCOMPARE(transport.updates,4);
        QCOMPARE(backend->snapshot().state,QString("CAPTURED"));QVERIFY(automatic->needsLogVerification());
        auto *prompt=window->findChild<QObject*>("dlg_simulation_log_prompt");QVERIFY(prompt);QTRY_VERIFY(prompt->property("opened").toBool());
        const auto saved=BackendVerificationRepository::read(fixture.directory.path(),backend->snapshot().runId);
        QVERIFY2(saved.error.isEmpty(),qPrintable(saved.error));QCOMPARE(saved.state,QString("CAPTURED"));QCOMPARE(saved.master.size(),2);
        for(const auto &event:saved.master)QCOMPARE(event.cause,3);
        int passed=0,skipped=0;
        for(const auto &row:StationAutoSummary::rows(saved)){
            passed+=row.localStatus=="PASS";
            if(row.localStatus=="SKIP"){++skipped;QVERIFY(!row.reason.isEmpty());}
        }
        QCOMPARE(passed,1);QCOMPARE(skipped,2);QVERIFY(!automatic->completed());
        backend->importAndVerifyLog(QUrl::fromLocalFile(fixture.write("ended-history.csv",historyCsv(snapshot,transport.samples).toUtf8())));
        QTRY_VERIFY(automatic->completed());QTRY_VERIFY(imports.workflowNavigation()[4].toMap().value("available").toBool());
        const auto report=PointMatchReportReader::readCommitted(fixture.directory.path());QVERIFY2(report.error.isEmpty(),qPrintable(report.error));
        QCOMPARE(report.data.total,3);QCOMPARE(report.data.pass,1);QCOMPARE(report.data.fail,2);QCOMPARE(transport.updates,4);
        QCOMPARE(warnings.size(),0);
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
        QTRY_VERIFY(backend->canImport());QCOMPARE(transport.updates,6);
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
        automatic->filter("主站",true);QVERIFY(automatic->problemsOnly());QCOMPARE(automatic->table()->rowCount(),1);
        const auto csv=historyCsv(snapshot,transport.samples);
        backend->importAndVerifyLog(QUrl::fromLocalFile(fixture.write("clear-history.csv",csv.toUtf8())));QTRY_VERIFY(automatic->completed());
        QCOMPARE(automatic->table()->rowCount(),1);QVERIFY(automatic->problemsOnly());
        QCOMPARE(automatic->statistics().value("received").toInt(),2);QCOMPARE(automatic->statistics().value("passed").toInt(),2);
        QTRY_VERIFY(imports.workflowNavigation()[4].toMap().value("available").toBool());
        const int revision=backend->snapshot().checkRevisionId;
        automatic->clear();automatic->clear();QCOMPARE(automatic->table()->rowCount(),1);
        QVERIFY(automatic->completed());QVERIFY(imports.workflowNavigation()[4].toMap().value("available").toBool());
        QCOMPARE(backend->snapshot().checkRevisionId,revision);QCOMPARE(automatic->statistics().value("passed").toInt(),0);
        const auto report=PointMatchReportReader::readCommitted(fixture.directory.path());QVERIFY2(report.error.isEmpty(),qPrintable(report.error));
        QCOMPARE(report.data.total,3);QCOMPARE(report.data.pass,2);QCOMPARE(report.data.fail,1);
        automatic->filter("未关联主站点",false);QCOMPARE(automatic->table()->rowCount(),1);
        QVERIFY(automatic->table()->data(automatic->table()->index(0,StationAutoModel::Backend)).toString().isEmpty());
        QCOMPARE(automatic->table()->data(automatic->table()->index(0,StationAutoModel::Automatic)).toString(),QString("不可校核"));
        QCOMPARE(automatic->table()->data(automatic->table()->index(0,StationAutoModel::Result)).toString(),QString("—"));
        QCOMPARE(automatic->table()->data(automatic->table()->index(0,StationAutoModel::Mapping)).toString(),QString("未关联"));
        automatic->showDetails(0);QVERIFY(automatic->detail().contains("显示已清空"));
        backend->filter(0,"",false);QCOMPARE(automatic->statistics().value("passed").toInt(),0);
        backend->verify(1,60);QVERIFY(backend->executing());automatic->clear();QTRY_VERIFY(backend->canExport());
        QVERIFY(backend->snapshot().checkRevisionId!=revision);QCOMPARE(automatic->statistics().value("passed").toInt(),2);
        QCOMPARE(automatic->table()->rowCount(),1);
        automatic->clear();automatic->start(10);QTRY_VERIFY(backend->snapshot().runId>run);QTRY_VERIFY(backend->canImport());
        QCOMPARE(transport.updates,12);QCOMPARE(automatic->statistics().value("received").toInt(),2);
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
        const auto cleanHistory=historyCsv(snapshot,transport.samples);
        const auto file=QUrl::fromLocalFile(fixture.write("combined.csv",(cleanHistory+"99,变位,not-a-time,测试站,,装置,坏记录,合\n").toUtf8()));
        backend->importAndVerifyLog(file);QTRY_VERIFY(automatic->completed());const int revision=backend->snapshot().historyRevisionId;
        QVERIFY(backend->resultSummary().value("verified").toBool());QVERIFY(!backend->resultSummary().value("failed").toBool());
        QCOMPARE(backend->resultSummary().value("passCount").toInt(),4);QCOMPARE(backend->resultSummary().value("exceptionCount").toInt(),2);
        QCOMPARE(backend->resultSummary().value("masterEventCount").toInt(),4);QCOMPARE(backend->resultSummary().value("historyEventCount").toInt(),4);
        QVERIFY(backend->message().startsWith("比对完成"));QVERIFY(!backend->message().contains("失效"));
        const auto notice=backend->resultSummary().value("importNotice").toString();QVERIFY(notice.contains("跳过 1 条异常记录"));
        backend->importAndVerifyLog(file,std::numeric_limits<double>::quiet_NaN(),60);QTRY_VERIFY(!backend->busy());
        QCOMPARE(backend->snapshot().historyRevisionId,revision);QVERIFY(automatic->completed());
        backend->importAndVerifyLog(QUrl::fromLocalFile(fixture.source.filePath("missing.csv")));QTRY_VERIFY(!backend->busy());
        QCOMPARE(backend->snapshot().historyRevisionId,revision);QVERIFY(automatic->completed());
        QVERIFY(backend->resultSummary().value("verified").toBool());QVERIFY(backend->resultSummary().value("failed").toBool());
        QCOMPARE(backend->resultSummary().value("importNotice").toString(),notice);
        QSqlQuery query(fixture.db);QVERIFY(query.exec("CREATE TRIGGER reject_auto_check BEFORE INSERT ON backend_check_revision BEGIN SELECT RAISE(ABORT,'check failure'); END"));
        backend->importAndVerifyLog(file);QTRY_VERIFY(!backend->busy());
        QVERIFY(backend->snapshot().historyRevisionId>revision);QCOMPARE(backend->snapshot().state,QString("CAPTURED"));
        QVERIFY(!automatic->completed());QVERIFY(automatic->needsLogVerification());QVERIFY(backend->snapshot().results.isEmpty());
        QVERIFY(!backend->resultSummary().value("verified").toBool());QVERIFY(backend->resultSummary().value("failed").toBool());
        QVERIFY(!backend->canExport());QVERIFY(!imports.workflowNavigation()[4].toMap().value("available").toBool());
        QVERIFY(backend->canVerify());QVERIFY(query.exec("DROP TRIGGER reject_auto_check"));
        backend->verify(1,60);QTRY_VERIFY(automatic->completed());
        QVERIFY(backend->resultSummary().value("verified").toBool());QVERIFY(!backend->resultSummary().value("failed").toBool());
        QCOMPARE(backend->resultSummary().value("importNotice").toString(),notice);
        const auto destination=fixture.source.filePath("backend-detail.xlsx");
        backend->exportResults(QUrl::fromLocalFile(destination));QVERIFY(backend->busy());
        QVERIFY(!backend->resultSummary().value("exported").toBool());QVERIFY(!backend->message().contains("已导出"));
        QTRY_VERIFY(!backend->busy());QVERIFY(backend->resultSummary().value("exported").toBool());
        QVERIFY(backend->message().contains(destination));QVERIFY(QFileInfo::exists(destination));
        QCOMPARE(backend->resultSummary().value("importNotice").toString(),notice);
        backend->verify(1,60);QVERIFY(backend->busy());QVERIFY(!backend->resultSummary().value("exported").toBool());
        QVERIFY(backend->message().contains("核对"));QVERIFY(!backend->message().contains("已导出"));QTRY_VERIFY(!backend->busy());
        QCOMPARE(backend->resultSummary().value("importNotice").toString(),notice);
        backend->importAndVerifyLog(QUrl::fromLocalFile(fixture.write("clean.csv",cleanHistory.toUtf8())));QTRY_VERIFY(!backend->busy());
        QVERIFY(backend->resultSummary().value("verified").toBool());QVERIFY(backend->resultSummary().value("importNotice").toString().isEmpty());
    }
    void deferredLogCanBeContinuedAfterReopeningProject(){
        ProjectFixture fixture;QVERIFY(configure(fixture));AutoTransport transport;
        bind(transport,StationRemoteCheckRepository::read(fixture.directory.path()));
        QString savedRange;
        {
            ImportPageState imports(nullptr,nullptr,nullptr,nullptr,&transport);imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
            auto *automatic=qobject_cast<SimulationPageState*>(imports.simulation())->automaticState();QTRY_VERIFY(automatic->canStart());
            automatic->start(10);QTRY_VERIFY(automatic->needsLogVerification());automatic->dismissLogPrompt();
            auto *backend=qobject_cast<BackendVerificationState*>(qobject_cast<SimulationPageState*>(imports.simulation())->backend());
            QTRY_VERIFY(backend->canImport());savedRange=backend->logImportSummary().value("runTimeRange").toString();
            QVERIFY(backend->logImportSummary().value("canCopyRunTime").toBool());
            imports.closeProject();QTRY_VERIFY(!imports.hasProject());
        }
        const int sends=transport.updates;
        ImportPageState imports(nullptr,nullptr,nullptr,nullptr,&transport);imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        auto *simulation=qobject_cast<SimulationPageState*>(imports.simulation());auto *automatic=simulation->automaticState();
        auto *backend=qobject_cast<BackendVerificationState*>(simulation->backend());
        QTRY_VERIFY(automatic->needsLogVerification());QVERIFY(!automatic->logPromptPending());QVERIFY(backend->canImport());
        QVERIFY(!automatic->completed());QCOMPARE(transport.updates,sends);
        QCOMPARE(backend->logImportSummary().value("runTimeRange").toString(),savedRange);
        QCOMPARE(automatic->nextAction().value("text").toString(),QString("导入后台日志"));
        QVERIFY(automatic->nextAction().value("enabled").toBool());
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
    void missingBothEdgesCannotPassWithoutInterrogation(){
        ProjectFixture fixture;QVERIFY(configure(fixture));AutoTransport transport;transport.feedback=false;
        bind(transport,StationRemoteCheckRepository::read(fixture.directory.path()));
        ImportPageState imports(nullptr,nullptr,nullptr,nullptr,&transport);imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        auto *simulation=qobject_cast<SimulationPageState*>(imports.simulation());auto *automatic=simulation->automaticState();
        auto *backend=qobject_cast<BackendVerificationState*>(simulation->backend());QTRY_VERIFY(automatic->canStart());
        automatic->start(10);QTRY_VERIFY(backend->canImport());QVERIFY(backend->snapshot().runId>0);
        QCOMPARE(backend->snapshot().master.size(),0);QCOMPARE(transport.giCount,0);QCOMPARE(transport.updates,6);QVERIFY(!automatic->completed());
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
        QCOMPARE(automatic->nextAction().value("text").toString(),QString("等待证据保存"));
        QVERIFY(!automatic->nextAction().value("enabled").toBool());
        imports.closeProject();QVERIFY(imports.hasProject());const int sent=transport.updates;
        QVERIFY(query.exec("DROP TRIGGER reject_auto_result"));automatic->retrySave();
        QTRY_VERIFY(!automatic->busy());QTRY_VERIFY(!backend->executing());QCOMPARE(transport.updates,sent);
        QCOMPARE(backend->snapshot().state,QString("INTERRUPTED"));QVERIFY(!automatic->completed());
        const auto saved=BackendVerificationRepository::read(fixture.directory.path(),backend->snapshot().runId);
        bool found=false;for(const auto &event:saved.lifecycle)found|=event.action=="AUTO_RESULT";QVERIFY(found);
    }
    void disconnectWhileFinishingRemainsInterrupted(){
        ProjectFixture fixture;QVERIFY(configure(fixture));AutoTransport transport;transport.feedback=false;transport.ack=false;
        bind(transport,StationRemoteCheckRepository::read(fixture.directory.path()));
        ImportPageState imports(nullptr,nullptr,nullptr,nullptr,&transport);imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        auto *simulation=qobject_cast<SimulationPageState*>(imports.simulation());auto *automatic=simulation->automaticState();
        auto *backend=qobject_cast<BackendVerificationState*>(simulation->backend());QTRY_VERIFY(automatic->canStart());
        automatic->start(1000);QTRY_COMPARE(transport.updates,1);automatic->finishSending();QVERIFY(automatic->finishing());
        transport.online=false;emit transport.channelStateChanged();
        QTRY_VERIFY(!automatic->busy());QTRY_VERIFY(!backend->executing());QCOMPARE(transport.updates,1);
        QCOMPARE(backend->snapshot().state,QString("INTERRUPTED"));QVERIFY(!backend->canImport());QVERIFY(!automatic->logPromptPending());
        QVERIFY(!automatic->completed());QVERIFY(!imports.workflowNavigation()[4].toMap().value("available").toBool());
    }
    void failedResultSaveAfterEndingRemainsInterrupted(){
        ProjectFixture fixture;QVERIFY(configure(fixture));AutoTransport transport;transport.ack=false;
        bind(transport,StationRemoteCheckRepository::read(fixture.directory.path()));
        ImportPageState imports(nullptr,nullptr,nullptr,nullptr,&transport);imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        auto *simulation=qobject_cast<SimulationPageState*>(imports.simulation());auto *automatic=simulation->automaticState();
        auto *backend=qobject_cast<BackendVerificationState*>(simulation->backend());QTRY_VERIFY(automatic->canStart());
        automatic->start(1000);QTRY_COMPARE(transport.updates,1);automatic->finishSending();QVERIFY(automatic->finishing());
        QSqlQuery query(fixture.db);QVERIFY(query.exec("CREATE TRIGGER reject_ended_result BEFORE INSERT ON backend_lifecycle_event WHEN NEW.action='AUTO_RESULT' BEGIN SELECT RAISE(ABORT,'end save failure'); END"));
        emit transport.updateFinished(transport.requests.first(),PointMatchTransport::UpdateResult::Updated);
        QTRY_VERIFY(automatic->saveFailed());QVERIFY(imports.pointMatchBusy());QVERIFY(!backend->canImport());
        QVERIFY(query.exec("DROP TRIGGER reject_ended_result"));automatic->retrySave();
        QTRY_VERIFY(!automatic->busy());QTRY_VERIFY(!backend->executing());QCOMPARE(transport.updates,1);
        QCOMPARE(backend->snapshot().state,QString("INTERRUPTED"));QVERIFY(!backend->canImport());QVERIFY(!automatic->logPromptPending());
        QVERIFY(!automatic->completed());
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
        QStringList states;for(int row=0;row<automatic->table()->rowCount();++row)
            states.append(automatic->table()->data(automatic->table()->index(row,StationAutoModel::Automatic)).toString());
        QCOMPARE(states.count("未完成"),2);QCOMPARE(states.count("不可校核"),1);
    }
    void stopAllServicesSettlesAutomaticTask(){
        ProjectFixture fixture;QVERIFY(configure(fixture));AutoTransport transport;transport.ack=false;
        bind(transport,StationRemoteCheckRepository::read(fixture.directory.path()));
        ImportPageState imports(nullptr,nullptr,nullptr,nullptr,&transport);imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        auto *simulation=qobject_cast<SimulationPageState*>(imports.simulation());auto *automatic=simulation->automaticState();
        auto *backend=qobject_cast<BackendVerificationState*>(simulation->backend());
        auto *network=qobject_cast<NetworkPageState*>(imports.network());QTRY_VERIFY(automatic->canStart());
        automatic->start(1000);QTRY_COMPARE(transport.updates,1);QVERIFY(network->canStopServices());
        network->stopAllServices();QVERIFY(network->stoppingServices());
        QTRY_VERIFY(!automatic->busy() && !backend->executing() && !network->stoppingServices());
        QCOMPARE(backend->snapshot().state,QString("INTERRUPTED"));QCOMPARE(transport.updates,1);
    }
    void communicationLossDuringTaskCreationNeverDispatches_data(){
        QTest::addColumn<int>("failure");QTest::addColumn<bool>("reconnect");QTest::addColumn<bool>("notify");
        QTest::newRow("secondary-104-disconnect")<<0<<false<<true;
        QTest::newRow("104-disconnect-then-reconnect")<<0<<true<<true;
        QTest::newRow("61850-stopped")<<1<<false<<true;
        QTest::newRow("receiver-disconnected")<<2<<false<<true;
        QTest::newRow("target-ied-disconnected")<<3<<false<<true;
        QTest::newRow("104-loss-without-notification")<<0<<false<<false;
        QTest::newRow("target-loss-without-notification")<<3<<false<<false;
        QTest::newRow("backend-disconnect-then-reconnect")<<4<<true<<true;
        QTest::newRow("remote-mms-disconnect-then-reconnect")<<5<<true<<true;
    }
    void communicationLossDuringTaskCreationNeverDispatches(){
        QFETCH(int,failure);QFETCH(bool,reconnect);QFETCH(bool,notify);
        ProjectFixture fixture;QVERIFY(configure(fixture));AutoTransport transport;transport.participating={0,1};
        transport.useStationReceivers=failure>=4;
        bind(transport,StationRemoteCheckRepository::read(fixture.directory.path()));
        transport.requireRegisteredReferences=true;
        for(const auto &ref:transport.addresses.keys())transport.registeredReferences.insert(ref);
        ImportPageState imports(nullptr,nullptr,nullptr,nullptr,&transport);imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        auto *simulation=qobject_cast<SimulationPageState*>(imports.simulation());auto *automatic=simulation->automaticState();
        auto *backend=qobject_cast<BackendVerificationState*>(simulation->backend());QTRY_VERIFY(automatic->canStart());
        automatic->start(10);QVERIFY(automatic->busy());
        if(failure==0)transport.disconnectedChannels.insert(1);
        else if(failure==1)transport.server=false;
        else if(failure==2)transport.receiver=false;
        else if(failure==3)transport.registeredReferences.clear();
        else transport.stationSessions.remove(failure==4?QStringLiteral("backend"):QStringLiteral("remote"));
        if(notify)emit transport.channelStateChanged();
        if(reconnect){transport.disconnectedChannels.clear();transport.stationSessions={QStringLiteral("remote"),QStringLiteral("backend")};emit transport.channelStateChanged();}
        QTRY_VERIFY(!automatic->busy());QTRY_VERIFY(!backend->executing());QCOMPARE(transport.updates,0);
        const auto saved=BackendVerificationRepository::read(fixture.directory.path(),backend->snapshot().runId);
        QVERIFY2(saved.error.isEmpty(),qPrintable(saved.error));QCOMPARE(saved.state,QString("INTERRUPTED"));
        QVERIFY(saved.finishReason.contains("尚未发送"));QVERIFY(saved.master.isEmpty());QVERIFY(!automatic->completed());
        if(reconnect){
            QTRY_VERIFY(automatic->canStart());automatic->start(10);QTRY_VERIFY(backend->canImport());
            QCOMPARE(transport.updates,6);QCOMPARE(backend->snapshot().context.basis.value("sequenceVersion").toInt(),3);
            QVERIFY(!backend->snapshot().context.basis.contains("interrogationTimeoutMs"));
        }
    }
    void logImportSummaryHandlesTimeRanges_data(){
        QTest::addColumn<QString>("start");QTest::addColumn<QString>("finish");
        QTest::addColumn<bool>("copyable");QTest::addColumn<int>("historyKind");
        const QString start="2026-10-20T10:00:00.123+08:00",finish="2026-10-20T10:05:00.456+08:00";
        QTest::newRow("normal-and-unsorted-log")<<start<<finish<<true<<2;
        QTest::newRow("instant-and-empty-log")<<start<<start<<true<<0;
        QTest::newRow("missing-start-and-untimed-log")<<QString()<<finish<<false<<1;
        QTest::newRow("missing-finish")<<start<<QString()<<false<<2;
        QTest::newRow("reversed-range")<<finish<<start<<false<<2;
        QTest::newRow("invalid-range")<<QString("invalid")<<QString("invalid")<<false<<2;
    }
    void logImportSummaryHandlesTimeRanges(){
        QFETCH(QString,start);QFETCH(QString,finish);QFETCH(bool,copyable);QFETCH(int,historyKind);
        ProjectFixture fixture;QVERIFY(configure(fixture));
        BackendVerificationStore store;store.setDatabase(fixture.db);
        BackendVerificationContext context;context.sourceKind="STATION_AUTO_YX";
        const int run=store.beginRun(1,context);QVERIFY(run>0);
        auto snapshot=store.loadSnapshot(run);snapshot.directory=fixture.directory.path();
        snapshot.startedAt=QDateTime::fromString(start,Qt::ISODateWithMs);
        snapshot.finishedAt=QDateTime::fromString(finish,Qt::ISODateWithMs);
        const auto early=QDateTime::fromString("2026-10-20T02:00:01.123Z",Qt::ISODateWithMs);
        const auto late=early.addSecs(15);
        if(historyKind>0){
            snapshot.sourceFile=fixture.source.filePath("current-history.csv");
            BackendHistoryEventRecord event;snapshot.history.append(event);
            if(historyKind==2){event.time=late;snapshot.history.append(event);event.time=early;snapshot.history.append(event);}
        }
        ImportPageState imports;BackendVerificationState backend(&imports,nullptr);
        backend.beginAutomaticCapture(snapshot);
        const auto summary=backend.logImportSummary();
        QCOMPARE(summary.value("canCopyRunTime").toBool(),copyable);
        if(copyable){
            const auto expected=snapshot.startedAt.toLocalTime().toString("yyyy-MM-dd HH:mm:ss.zzz")
                +QStringLiteral(" ～ ")+snapshot.finishedAt.toLocalTime().toString("yyyy-MM-dd HH:mm:ss.zzz");
            QCOMPARE(summary.value("runTimeRange").toString(),expected);
        }else QVERIFY(summary.value("runTimeRange").toString().contains("未"));
        QCOMPARE(summary.value("hasLog").toBool(),historyKind>0);
        QCOMPARE(summary.value("eventCount").toInt(),snapshot.history.size());
        QCOMPARE(summary.value("untimedEventCount").toInt(),historyKind>0?1:0);
        if(historyKind==2){
            QCOMPARE(summary.value("fileName").toString(),QString("current-history.csv"));
            QCOMPARE(summary.value("historyTimeRange").toString(),early.toLocalTime().toString("yyyy-MM-dd HH:mm:ss.zzz")
                +QStringLiteral(" ～ ")+late.toLocalTime().toString("yyyy-MM-dd HH:mm:ss.zzz"));
        }else QCOMPARE(summary.value("historyTimeRange").toString(),QString("无有效日志时标"));
        backend.finishAutomaticCapture(false,"summary test");QTRY_VERIFY(!backend.executing());
    }
    void backendLogParametersRejectIncompleteInput_data(){
        QTest::addColumn<QString>("text");QTest::addColumn<bool>("valid");
        QTest::newRow("empty")<<QString()<<false;
        QTest::newRow("decimal-only")<<QString(".")<<false;
        QTest::newRow("above-maximum")<<QString("2.0")<<false;
        QTest::newRow("below-minimum")<<QString("-0.1")<<false;
        QTest::newRow("minimum")<<QString("0")<<true;
        QTest::newRow("maximum")<<QString("1")<<true;
        QTest::newRow("fraction")<<QString("0.875")<<true;
    }
    void backendLogParametersRejectIncompleteInput(){
        QFETCH(QString,text);QFETCH(bool,valid);
        ProjectFixture fixture;QVERIFY(configure(fixture));
        const auto snapshot=StationRemoteCheckRepository::read(fixture.directory.path());
        AutoTransport transport;bind(transport,snapshot);
        ImportPageState imports(nullptr,nullptr,nullptr,nullptr,&transport);WorkflowState workflow;
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        auto *simulation=qobject_cast<SimulationPageState*>(imports.simulation());
        auto *automatic=simulation->automaticState();auto *backend=qobject_cast<BackendVerificationState*>(simulation->backend());
        QTRY_VERIFY(automatic->canStart());automatic->start(10);QTRY_VERIFY(backend->canImport());automatic->dismissLogPrompt();
        const auto source=QUrl::fromLocalFile(fixture.write("parameter-history.csv",historyCsv(snapshot,transport.samples).toUtf8()));
        backend->importAndVerifyLog(source);QTRY_VERIFY(backend->canExport());
        workflow.setNavigation(imports.workflowNavigation());workflow.setCurrentPage(3);
        QQmlApplicationEngine engine;QSignalSpy warnings(&engine,&QQmlEngine::warnings);
        engine.setInitialProperties({{"imports",QVariant::fromValue(&imports)},{"workflow",QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml"));QVERIFY(!engine.rootObjects().isEmpty());
        auto *window=qobject_cast<QQuickWindow*>(engine.rootObjects().first());QVERIFY(window);
        window->resize(1440,900);window->requestActivate();QVERIFY(QTest::qWaitForWindowExposed(window));
        auto *open=find(window->contentItem(),"btn_backend_import");QVERIFY(open && open->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(open,"clicked"));
        auto *logs=window->findChild<QObject*>("dlg_simulation_backend_log");QVERIFY(logs);QTRY_VERIFY(logs->property("opened").toBool());
        auto *rules=find(window->contentItem(),"lbl_backend_rules_summary");QVERIFY(rules);
        const auto appliedRules=rules->property("text").toString();QVERIFY(!appliedRules.isEmpty());
        auto *pending=find(window->contentItem(),"lbl_backend_parameters_pending");QVERIFY(pending && !pending->isVisible());
        auto *advanced=find(window->contentItem(),"btn_backend_advanced");QVERIFY(advanced);QVERIFY(QMetaObject::invokeMethod(advanced,"clicked"));
        auto *threshold=find(window->contentItem(),"le_backend_name_threshold");QVERIFY(threshold && threshold->isVisible());
        threshold->forceActiveFocus();QTest::keyClick(window,Qt::Key_A,Qt::ControlModifier);QTest::keyClick(window,Qt::Key_Backspace);
        QTRY_COMPARE(threshold->property("text").toString(),QString());
        QVERIFY(threshold->setProperty("text",text));QCOMPARE(threshold->property("acceptableInput").toBool(),valid);
        auto *verify=find(window->contentItem(),"btn_backend_verify");QVERIFY(verify);
        auto *choose=find(window->contentItem(),"btn_backend_choose_file");QVERIFY(choose);
        auto *error=find(window->contentItem(),"lbl_backend_name_threshold_error");QVERIFY(error);
        QCOMPARE(verify->isEnabled(),valid);QCOMPARE(choose->isEnabled(),valid);QCOMPARE(error->isVisible(),!valid);
        QCOMPARE(rules->property("text").toString(),appliedRules);
        if(valid)QCOMPARE(pending->isVisible(),text.toDouble()!=1.0);
        int draftWindow=60;
        if(valid && text=="1"){
            auto *windowSeconds=find(window->contentItem(),"spb_backend_window");QVERIFY(windowSeconds);
            draftWindow=61;QVERIFY(windowSeconds->setProperty("value",draftWindow));
            QTRY_VERIFY(pending->isVisible());QCOMPARE(rules->property("text").toString(),appliedRules);
        }
        const auto captures=qEnvironmentVariable("PMG_STATION_AUTO_CAPTURE_DIR");
        if(!captures.isEmpty() && text.isEmpty())QVERIFY(window->grabWindow().save(captures+"/backend-invalid-threshold.png"));
        if(!valid){
            QVERIFY(QMetaObject::invokeMethod(advanced,"clicked"));QTRY_VERIFY(!threshold->isVisible());
            QVERIFY(error->isVisible());QVERIFY(!verify->isEnabled());QVERIFY(!choose->isEnabled());
            auto *detail=find(window->contentItem(),"lbl_backend_status_detail");QVERIFY(detail && detail->isVisible());
            QCOMPARE(detail->property("text").toString(),error->property("text").toString());
            QVERIFY(QRectF(QPointF(),QSizeF(window->size())).contains(QRectF(detail->mapToScene(QPointF()),detail->size())));
            if(!captures.isEmpty() && text.isEmpty())QVERIFY(window->grabWindow().save(captures+"/backend-invalid-threshold-collapsed.png"));
        }
        int check=backend->snapshot().checkRevisionId;const int history=backend->snapshot().historyRevisionId;
        // Exercise the handlers too: a disabled button alone must not be the only validation gate.
        QVERIFY(QMetaObject::invokeMethod(verify,"clicked"));
        if(valid){QTRY_VERIFY(!backend->busy());QVERIFY(backend->snapshot().checkRevisionId!=check);QCOMPARE(backend->snapshot().nameThreshold,text.toDouble());
            QCOMPARE(backend->snapshot().windowSeconds,draftWindow);QTRY_VERIFY(!pending->isVisible());}
        else{QVERIFY(!backend->busy());QCOMPARE(backend->snapshot().checkRevisionId,check);QCOMPARE(backend->snapshot().nameThreshold,1.0);}
        check=backend->snapshot().checkRevisionId;
        auto *file=window->findChild<QObject*>("dlg_simulation_import_log");QVERIFY(file);
        QVERIFY(file->setProperty("selectedFile",source));QVERIFY(QMetaObject::invokeMethod(file,"accepted"));
        if(valid){QTRY_VERIFY(!backend->busy());QVERIFY(backend->snapshot().historyRevisionId!=history);QVERIFY(backend->snapshot().checkRevisionId!=check);QCOMPARE(backend->snapshot().nameThreshold,text.toDouble());}
        else{QVERIFY(!backend->busy());QCOMPARE(backend->snapshot().historyRevisionId,history);QCOMPARE(backend->snapshot().checkRevisionId,check);}
        QCOMPARE(warnings.size(),0);
    }
    void backendNextActionAndLogContext_data(){
        QTest::addColumn<bool>("unmapped");
        QTest::newRow("completed-with-exceptions")<<true;
        QTest::newRow("all-points-passed")<<false;
    }
    void backendNextActionAndLogContext(){
        QFETCH(bool,unmapped);
        ProjectFixture fixture;QVERIFY(configure(fixture));QSqlQuery query(fixture.db);
        if(!unmapped)QVERIFY(query.exec("DELETE FROM master_point WHERE master_point_no=99"));
        const auto snapshot=StationRemoteCheckRepository::read(fixture.directory.path());
        AutoTransport transport;bind(transport,snapshot);
        ImportPageState imports(nullptr,nullptr,nullptr,nullptr,&transport);WorkflowState workflow;
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        auto *simulation=qobject_cast<SimulationPageState*>(imports.simulation());auto *automatic=simulation->automaticState();
        auto *backend=qobject_cast<BackendVerificationState*>(simulation->backend());
        QTRY_VERIFY(automatic->canStart());workflow.setNavigation(imports.workflowNavigation());workflow.setCurrentPage(3);
        QQmlApplicationEngine engine;QSignalSpy warnings(&engine,&QQmlEngine::warnings);
        engine.setInitialProperties({{"imports",QVariant::fromValue(&imports)},{"workflow",QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml"));QVERIFY(!engine.rootObjects().isEmpty());
        auto *window=qobject_cast<QQuickWindow*>(engine.rootObjects().first());QVERIFY(window);
        auto *next=find(window->contentItem(),"btn_workflow_report");QVERIFY(next && !next->isEnabled());
        auto *logAction=find(window->contentItem(),"btn_backend_import");QVERIFY(logAction && !logAction->isEnabled());
        QVERIFY(logAction->property("toolTipText").toString().contains("请先完成本轮自动校核"));
        transport.ack=false;automatic->start(10);QTRY_COMPARE(transport.updates,1);
        QVERIFY(logAction->property("toolTipText").toString().contains("请等待本轮自动校核结束"));
        QCOMPARE(next->property("text").toString(),QString("等待自动校核"));QVERIFY(!next->isEnabled());
        transport.ack=true;transport.values[transport.sentReferences.last()]=transport.sentValues.last();
        emit transport.updateFinished(transport.requests.last(),PointMatchTransport::UpdateResult::Updated);
        QTRY_VERIFY2(backend->canImport(),qPrintable(automatic->message()+" / "+automatic->phase()+" / "+backend->message()+" / "+backend->snapshot().error+" / "+backend->snapshot().state));
        QTRY_COMPARE(next->property("text").toString(),QString("导入后台日志"));QVERIFY(next->isEnabled());
        QTRY_VERIFY(logAction->isEnabled());QCOMPARE(logAction->property("toolTipText").toString(),QString("后台日志核对"));
        QVERIFY(automatic->phase().contains("自动阶段已结束"));
        const auto saved=BackendVerificationRepository::read(fixture.directory.path(),backend->snapshot().runId);
        QVERIFY(saved.error.isEmpty());QVERIFY(saved.startedAt.isValid());QVERIFY(saved.finishedAt.isValid());
        QCOMPARE(backend->snapshot().startedAt,saved.startedAt);QCOMPARE(backend->snapshot().finishedAt,saved.finishedAt);
        const QString range=backend->logImportSummary().value("runTimeRange").toString();
        auto *prompt=window->findChild<QObject*>("dlg_simulation_log_prompt");QVERIFY(prompt);
        QTRY_VERIFY(prompt->property("visible").toBool());QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(!prompt->property("visible").toBool());
        auto *logs=window->findChild<QObject*>("dlg_simulation_backend_log");QVERIFY(logs);
        QVERIFY(QMetaObject::invokeMethod(next,"clicked"));QTRY_VERIFY(logs->property("opened").toBool());
        auto *background=logs->property("background").value<QQuickItem*>();QVERIFY(background);
        auto *titleBar=find(window->contentItem(),"frm_window_titlebar");
        auto *statusTitle=find(window->contentItem(),"lbl_backend_status_title");QVERIFY(statusTitle && statusTitle->isVisible());
        auto *statusDetail=find(window->contentItem(),"lbl_backend_status_detail");QVERIFY(statusDetail);
        QVERIFY((statusTitle->property("text").toString()+statusDetail->property("text").toString()).contains("导入"));
        auto *back=find(window->contentItem(),"btn_backend_back_to_table");QVERIFY(back && back->isVisible());
        auto *verify=find(window->contentItem(),"btn_backend_verify");QVERIFY(verify);
        auto *exportResults=find(window->contentItem(),"btn_backend_export");QVERIFY(exportResults);
        auto *threshold=find(window->contentItem(),"le_backend_name_threshold");QVERIFY(threshold && !threshold->isVisible());
        const auto insideWindow=[window](QQuickItem *item){return item->isVisible()
            && QRectF(QPointF(),QSizeF(window->size())).contains(QRectF(item->mapToScene(QPointF()),item->size()));};
        auto *time=window->findChild<QQuickItem*>("lbl_backend_run_time");QVERIFY(time && time->isVisible());
        QCOMPARE(time->property("text").toString(),range);
        auto *copy=window->findChild<QQuickItem*>("btn_backend_copy_run_time");QVERIFY(copy && copy->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(copy,"clicked"));QCOMPARE(QGuiApplication::clipboard()->text(),range);
        auto *help=window->findChild<QQuickItem*>("lbl_backend_file_help");QVERIFY(help);
        QVERIFY(help->property("text").toString().contains("历史事项表"));
        QVERIFY(time->mapToScene(QPointF()).y()<help->mapToScene(QPointF()).y());
        QVERIFY(!window->findChild<QQuickItem*>("lbl_backend_log_range")->isVisible());
        const auto captures=qEnvironmentVariable("PMG_STATION_AUTO_CAPTURE_DIR");
        auto *content=window->findChild<QQuickItem*>("scv_backend_log_content");QVERIFY(content);
        auto *choose=window->findChild<QQuickItem*>("btn_backend_choose_file");QVERIFY(choose);
        for(const auto &size:{QSize(1440,900),QSize(820,600)}){
            window->resize(size);QTest::qWait(50);
            for(auto *item:{statusTitle,back,verify,exportResults})QVERIFY(insideWindow(item));
            if(titleBar && titleBar->isVisible())QVERIFY(background->mapToScene(QPointF()).y()>=titleBar->mapToScene(QPointF(0,titleBar->height())).y());
            QVERIFY(QRectF(QPointF(),QSizeF(size)).contains(QRectF(copy->mapToScene(QPointF()),copy->size())));
            QVERIFY(choose->mapToScene(QPointF(0,choose->height())).y()
                <=content->mapToScene(QPointF(0,content->height())).y());
            if(!captures.isEmpty())QVERIFY(window->grabWindow().save(captures+QString("/backend-before-import-%1-%2.png").arg(size.width()).arg(unmapped)));
        }
        QVERIFY(query.exec("CREATE TRIGGER reject_context_check BEFORE INSERT ON backend_check_revision BEGIN SELECT RAISE(ABORT,'check failure'); END"));
        const auto source=QUrl::fromLocalFile(fixture.write("current-history.csv",historyCsv(snapshot,transport.samples).toUtf8()));
        backend->importAndVerifyLog(source);QVERIFY(backend->busy());
        QVERIFY(!logAction->isEnabled());QVERIFY(logAction->property("toolTipText").toString().contains("正在处理"));
        QCOMPARE(next->property("text").toString(),QString("处理中"));QVERIFY(!next->isEnabled());
        QTRY_VERIFY(!backend->busy());QVERIFY(!automatic->completed());
        QVERIFY((statusTitle->property("text").toString()+statusDetail->property("text").toString()).contains("失败"));
        QVERIFY(!statusTitle->property("text").toString().contains("核对完成"));
        for(auto *item:{statusTitle,back,verify,exportResults})QVERIFY(insideWindow(item));
        QCOMPARE(next->property("text").toString(),QString("继续核对"));QVERIFY(next->isEnabled());
        QVERIFY(automatic->phase().contains("日志已保存"));
        auto *file=window->findChild<QQuickItem*>("lbl_backend_log_file");QVERIFY(file);
        QVERIFY(file->property("text").toString().contains("current-history.csv"));
        auto *history=window->findChild<QQuickItem*>("lbl_backend_log_range");QVERIFY(history && history->isVisible());
        QCOMPARE(backend->logImportSummary().value("eventCount").toInt(),transport.samples.size());
        QVERIFY(QQmlProperty::read(history,"Accessible.name",QQmlEngine::contextForObject(history)).toString().contains("识别日志"));
        QVERIFY(!history->property("text").toString().contains("无有效日志时标"));
        QCOMPARE(backend->logImportSummary().value("runTimeRange").toString(),range);
        QVERIFY(!imports.workflowNavigation()[4].toMap().value("available").toBool());
        if(!captures.isEmpty())QVERIFY(window->grabWindow().save(captures+QString("/backend-imported-%1.png").arg(unmapped)));
        const int sends=transport.updates,historyRevision=backend->snapshot().historyRevisionId;
        QVERIFY(QMetaObject::invokeMethod(back,"clicked"));QTRY_VERIFY(!logs->property("visible").toBool());
        QCOMPARE(workflow.currentPage(),3);QCOMPARE(backend->snapshot().historyRevisionId,historyRevision);
        QVERIFY(QMetaObject::invokeMethod(next,"clicked"));QTRY_VERIFY(logs->property("opened").toBool());
        QCOMPARE(transport.updates,sends);
        QVERIFY(query.exec("DROP TRIGGER reject_context_check"));backend->verify(1,60);
        QTRY_VERIFY(automatic->completed());QTRY_VERIFY(next->isEnabled());
        QCOMPARE(next->property("text").toString(),QString("查看执行报告"));
        QVERIFY(automatic->phase().contains(unmapped?"存在异常":"全部通过"));
        QVERIFY((statusTitle->property("text").toString()+statusDetail->property("text").toString()).contains(unmapped?"异常":"全部通过"));
        QVERIFY(!statusTitle->property("text").toString().contains("失效"));
        auto *counts=find(window->contentItem(),"lbl_backend_result_counts");QVERIFY(counts && counts->isVisible());
        QVERIFY(counts->property("text").toString().contains("项"));
        QVERIFY(counts->property("text").toString().contains("4"));
        QVERIFY(counts->property("text").toString().contains(unmapped?"2":"0"));
        auto *evidence=find(window->contentItem(),"lbl_backend_evidence_counts");QVERIFY(evidence && evidence->isVisible());
        QVERIFY(evidence->property("text").toString().contains("104"));QVERIFY(evidence->property("text").toString().contains("后台日志"));
        QVERIFY(evidence->property("text").toString().contains("条"));
        window->resize(1440,900);QTest::qWait(50);
        if(!captures.isEmpty()){
            const auto frame=window->grabWindow();QVERIFY(frame.save(captures+QString("/backend-completed-%1.png").arg(unmapped)));
            const auto bounds=QRectF(background->mapToScene(QPointF()),background->size()).toAlignedRect();
            QVERIFY(frame.copy(bounds).save(captures+QString("/backend-completed-dialog-%1.png").arg(unmapped)));
        }
        auto *advanced=find(window->contentItem(),"btn_backend_advanced");QVERIFY(advanced);
        QVERIFY(QMetaObject::invokeMethod(advanced,"clicked"));QTRY_VERIFY(threshold->isVisible());
        if(!captures.isEmpty())QVERIFY(window->grabWindow().save(captures+QString("/backend-expanded-%1.png").arg(unmapped)));
        window->resize(820,600);QTest::qWait(50);
        auto *flickable=content->property("contentItem").value<QQuickItem*>();QVERIFY(flickable);
        const auto bottom=qMax<qreal>(0,flickable->property("contentHeight").toReal()-flickable->height());
        QVERIFY(flickable->setProperty("contentY",bottom));QTest::qWait(50);
        for(auto *item:{statusTitle,back,verify,exportResults})QVERIFY(insideWindow(item));
        if(titleBar && titleBar->isVisible())QVERIFY(background->mapToScene(QPointF()).y()>=titleBar->mapToScene(QPointF(0,titleBar->height())).y());
        if(!captures.isEmpty())QVERIFY(window->grabWindow().save(captures+QString("/backend-completed-small-%1.png").arg(unmapped)));
        automatic->clear();QVERIFY(automatic->phase().contains(unmapped?"存在异常":"全部通过"));
        const int checkRevision=backend->snapshot().checkRevisionId;
        QVERIFY(QMetaObject::invokeMethod(back,"clicked"));QTRY_VERIFY(!logs->property("visible").toBool());
        QCOMPARE(workflow.currentPage(),3);QCOMPARE(transport.updates,sends);QCOMPARE(backend->snapshot().checkRevisionId,checkRevision);
        QVERIFY(QMetaObject::invokeMethod(next,"clicked"));QTRY_COMPARE(workflow.currentPage(),4);
        QCOMPARE(warnings.size(),0);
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
    void statusBarProgressAndSingleRowToolbar(){
        ProjectFixture fixture;QVERIFY(configure(fixture));AutoTransport transport;
        bind(transport,StationRemoteCheckRepository::read(fixture.directory.path()));
        ImportPageState imports(nullptr,nullptr,nullptr,nullptr,&transport);WorkflowState workflow;
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        auto *automatic=qobject_cast<SimulationPageState*>(imports.simulation())->automaticState();
        QTRY_VERIFY(automatic->canStart());workflow.setNavigation(imports.workflowNavigation());workflow.setCurrentPage(3);
        QQmlApplicationEngine engine;QSignalSpy warnings(&engine,&QQmlEngine::warnings);
        engine.setInitialProperties({{"imports",QVariant::fromValue(&imports)},{"workflow",QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml"));QVERIFY(!engine.rootObjects().isEmpty());
        auto *window=qobject_cast<QQuickWindow*>(engine.rootObjects().first());QVERIFY(window);
        auto *bar=find(window->contentItem(),"bar_workflow_status");QVERIFY(bar);
        auto *status=find(bar,"lbl_simulation_status");QVERIFY(status);
        auto *connections=find(bar,"grp_simulation_connections");QVERIFY(connections);
        auto *help=find(bar,"btn_page_help");QVERIFY(help);
        auto *toolbar=find(window->contentItem(),"grp_simulation_toolbar");QVERIFY(toolbar);
        const auto bounds=[](QQuickItem *item){return QRectF(item->mapToScene(QPointF()),item->size());};
        transport.ack=false;automatic->start(20);
        QTRY_COMPARE(transport.updates,1);
        QTRY_VERIFY(status->property("text").toString().contains("全点置分 · 0/2 点 · 当前 3"));
        QCOMPARE(status->property("text").toString(),automatic->progressText());
        const auto progress=automatic->progressText();
        automatic->filter("没有匹配的点",true);QCOMPARE(automatic->table()->rowCount(),0);
        QCOMPARE(automatic->progressText(),progress);
        for(const auto &size:{QSize(1440,900),QSize(820,600)}){
            window->resize(size);QTest::qWait(50);
            QVERIFY(status->isVisible());QVERIFY(status->width()>100);
            QVERIFY(bounds(status).left()>=bounds(connections).right());
            QVERIFY(bounds(status).right()<=bounds(help).left());
            QVERIFY(!toolbar->isAncestorOf(status));
            QList<QQuickItem*> controls;
            for(const auto &name:{"btn_simulation_start","btn_simulation_pause","btn_simulation_stop",
                "btn_simulation_settings","btn_backend_import","le_simulation_search","btn_simulation_clear","btn_simulation_filter"}){
                auto *control=find(toolbar,name);QVERIFY(control);controls.append(control);
                QVERIFY(QRectF(QPointF(),QSizeF(size)).contains(bounds(control)));
                if(toolbar->property("stacked").toBool() && controls.size()>5)
                    QVERIFY(bounds(control).top()>bounds(controls.first()).bottom());
                else QCOMPARE(bounds(control).center().y(),bounds(controls.first()).center().y());
            }
            for(int i=0;i<controls.size();++i)for(int j=0;j<i;++j)
                QVERIFY(!bounds(controls[i]).intersects(bounds(controls[j])));
            const auto captures=qEnvironmentVariable("PMG_STATION_AUTO_CAPTURE_DIR");
            if(!captures.isEmpty())QVERIFY(window->grabWindow().save(captures+QString("/automatic-progress-%1.png").arg(size.width())));
        }
        automatic->filter("",false);transport.ack=true;
        transport.values[transport.sentReferences.last()]=transport.sentValues.last();
        emit transport.updateFinished(transport.requests.last(),PointMatchTransport::UpdateResult::Updated);
        QTRY_VERIFY(automatic->progressText().contains("逐点合分"));
        automatic->pause();QTRY_VERIFY(automatic->paused());
        QVERIFY(automatic->progressText().contains("已暂停"));
        QVERIFY(automatic->progressText().contains("已处理 1/2 点"));
        QCOMPARE(status->property("text").toString(),automatic->progressText());
        automatic->finishSending();QTRY_VERIFY(!automatic->busy());
        auto *backend=qobject_cast<BackendVerificationState*>(qobject_cast<SimulationPageState*>(imports.simulation())->backend());
        QTRY_VERIFY(!backend->executing());QCOMPARE(backend->snapshot().state,QString("CAPTURED"));
        QTRY_COMPARE(status->property("text").toString(),automatic->phase());
        QVERIFY(status->property("text").toString().contains("待导入"));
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
        auto *status=window->findChild<QQuickItem*>("lbl_simulation_status");QVERIFY(status);
        QTRY_VERIFY(!status->isVisible());
        auto *start=find(window->contentItem(),"btn_simulation_start");QVERIFY(start);QVERIFY(start->isVisible());
        QCOMPARE(start->property("text").toString(),QString("▷ 开始"));
        auto *startTip=window->findChild<QObject*>("tip_btn_simulation_start");QVERIFY(startTip);
        transport.connected104=false;transport.server=false;emit transport.channelStateChanged();
        QTRY_VERIFY(!start->isEnabled());
        QTest::mouseMove(window,start->mapToScene(QPointF(start->width()/2,start->height()/2)).toPoint());
        QTRY_VERIFY(startTip->property("visible").toBool());
        QCOMPARE(startTip->property("text").toString(),automatic->startHint());
        QVERIFY(startTip->property("text").toString().contains("104 通道未连接"));
        QVERIFY(startTip->property("text").toString().contains("61850 服务未启动"));
        const auto hintCapture=qEnvironmentVariable("PMG_STATION_AUTO_CAPTURE_DIR");
        if(!hintCapture.isEmpty())QVERIFY(window->grabWindow().save(hintCapture+"/automatic-start-connections.png"));
        QTest::mouseClick(window,Qt::LeftButton,Qt::NoModifier,start->mapToScene(QPointF(start->width()/2,start->height()/2)).toPoint());
        QCOMPARE(transport.updates,0);QVERIFY(!automatic->busy());
        transport.connected104=true;transport.server=true;emit transport.channelStateChanged();
        QTRY_VERIFY(start->isEnabled());
        QTest::mouseMove(window,QPoint(1,1));QTRY_VERIFY(!startTip->property("visible").toBool());
        QVERIFY(!find(window->contentItem(),"spb_simulation_interval"));
        auto *settingsButton=find(window->contentItem(),"btn_simulation_settings");QVERIFY(settingsButton);QTRY_VERIFY(settingsButton->isEnabled());
        auto *backendButton=find(window->contentItem(),"btn_backend_import");QVERIFY(backendButton);
        for(auto *button:{settingsButton,backendButton}){
            const auto description=button==settingsButton?QString("校核设置"):QString("请先完成本轮自动校核，再导入后台日志。");
            QCOMPARE(button->property("toolTipText").toString(),description);
            auto *tip=window->findChild<QObject*>("tip_"+button->objectName());QVERIFY(tip);
            QTest::mouseMove(window,button->mapToScene(QPointF(button->width()/2,button->height()/2)).toPoint());
            QTRY_VERIFY(tip->property("visible").toBool());QCOMPARE(tip->property("text").toString(),description);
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
        toggleExceptions();QVERIFY(automatic->problemsOnly());QCOMPARE(automatic->table()->rowCount(),1);
        QVERIFY(search->setProperty("text","未关联主站点"));QVERIFY(QMetaObject::invokeMethod(search,"textEdited"));QCOMPARE(automatic->table()->rowCount(),1);
        toggleExceptions();QVERIFY(!automatic->problemsOnly());QCOMPARE(automatic->table()->rowCount(),1);
        QVERIFY(QMetaObject::invokeMethod(clear,"clicked"));QCOMPARE(search->property("text").toString(),QString("未关联主站点"));
        QCOMPARE(automatic->table()->rowCount(),1);QCOMPARE(automatic->statistics().value("total").toInt(),3);
        QVERIFY(search->setProperty("text",""));QVERIFY(QMetaObject::invokeMethod(search,"textEdited"));QCOMPARE(automatic->table()->rowCount(),3);
        auto *header=find(table,"header_mode_frozen_points");auto *body=find(table,"tbv_mode_frozen_points");QVERIFY(header && body);
        auto *scrollable=find(table,"tbv_mode_points");QVERIFY(scrollable);
        QCOMPARE(table->property("frozenColumnCount").toInt(),2);
        QTRY_VERIFY(cell(header,1) && cell(body,1));
        QCOMPARE(table->property("visibleColumnCount").toInt(),12);
        QCOMPARE(table->property("statusColumn").toInt(),int(StationAutoModel::Automatic));
        QVERIFY(table->property("statusIcons").toBool());
        const auto presentation=[table](const char *method,const QString &status){
            QVariant value;
            return QMetaObject::invokeMethod(table,method,Q_RETURN_ARG(QVariant,value),Q_ARG(QVariant,QVariant(status)))
                ?value.toString():QString();
        };
        QCOMPARE(presentation("statusTone","AUTO_INCOMPLETE"),QString("warning"));
        QCOMPARE(presentation("statusTone","AUTO_UNKNOWN"),QString("warning"));
        QVERIFY(presentation("statusIconSource","AUTO_INCOMPLETE").endsWith("circleminus.svg"));
        QVERIFY(presentation("statusIconSource","AUTO_UNKNOWN").endsWith("circlequestion.svg"));
        QVERIFY(QFile::exists(":/qml/assets/mode/icons/circleminus.svg"));
        QVERIFY(QFile::exists(":/qml/assets/mode/icons/circlequestion.svg"));
        QVERIFY(!table->property("availabilityIndicators").toBool());
        QCOMPARE(table->property("availabilityMarkerColumn").toInt(),-1);
        QTRY_VERIFY(cell(scrollable,StationAutoModel::Automatic,2));
        QVERIFY(!cell(body,StationAutoModel::MasterName,2)->property("hasAvailabilityMark").toBool());
        QCOMPARE(cell(body,StationAutoModel::MasterName,2)->property("tone").toString(),QString());
        QCOMPARE(cell(scrollable,StationAutoModel::Automatic,2)->property("tone").toString(),QString("disabled"));
        QVERIFY(cell(scrollable,StationAutoModel::Automatic,2)->property("hasStatusIcon").toBool());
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
        auto *timeColumn=columns->findChild<QObject*>(QString("menu_mode_column_%1").arg(StationAutoModel::Time));QVERIFY(timeColumn);
        QCOMPARE(timeColumn->property("text").toString(),QString("最近执行时间"));
        QVERIFY(timeColumn->property("checked").toBool());QVERIFY(!timeColumn->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(timeColumn,"triggered"));
        QCOMPARE(table->property("visibleColumnCount").toInt(),12);QVERIFY(timeColumn->property("checked").toBool());
        auto *reasonColumn=columns->findChild<QObject*>(QString("menu_mode_column_%1").arg(StationAutoModel::Reason));QVERIFY(reasonColumn);
        QCOMPARE(reasonColumn->property("text").toString(),QString("问题说明"));
        QVERIFY(!reasonColumn->property("checked").toBool());
        QVERIFY(QMetaObject::invokeMethod(reasonColumn,"triggered"));
        QTRY_COMPARE(table->property("visibleColumnCount").toInt(),13);
        QVERIFY(reasonColumn->property("checked").toBool());
        QVERIFY(QMetaObject::invokeMethod(reasonColumn,"triggered"));
        QTRY_COMPARE(table->property("visibleColumnCount").toInt(),12);
        QVERIFY(!reasonColumn->property("checked").toBool());
        auto *referenceColumn=columns->findChild<QObject*>(QString("menu_mode_column_%1").arg(StationAutoModel::ScdReference));QVERIFY(referenceColumn);
        QCOMPARE(referenceColumn->property("text").toString(),QString("SCD 61850 Reference"));
        QVERIFY(!referenceColumn->property("checked").toBool());
        QVERIFY(QMetaObject::invokeMethod(referenceColumn,"triggered"));
        QTRY_COMPARE(table->property("visibleColumnCount").toInt(),13);
        auto *mappingColumn=columns->findChild<QObject*>(QString("menu_mode_column_%1").arg(StationAutoModel::Mapping));QVERIFY(mappingColumn);
        QVERIFY(QMetaObject::invokeMethod(mappingColumn,"triggered"));
        QTRY_COMPARE(table->property("visibleColumnCount").toInt(),12);
        QCOMPARE(automatic->table()->columnCount(),StationAutoModel::ColumnCount);QCOMPARE(automatic->table()->rowCount(),3);
        QVERIFY(QMetaObject::invokeMethod(columns,"close"));QTRY_VERIFY(!columns->property("visible").toBool());
        QTRY_VERIFY(!cell(scrollable,StationAutoModel::Mapping) || !cell(scrollable,StationAutoModel::Mapping)->isVisible());
        QSignalSpy clicked(table,SIGNAL(rowClicked(int,int))),doubleClicked(table,SIGNAL(rowDoubleClicked(int,int)));
        auto *copyMenu=table->findChild<QObject*>("menu_table_copy");QVERIFY(copyMenu);
        auto *details=window->findChild<QObject*>("dlg_simulation_point_details");QVERIFY(details);
        QStringList expected;
        for(int column=0;column<StationAutoModel::ColumnCount;++column)expected.append(automatic->table()->data(automatic->table()->index(0,column)).toString());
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
        for(int column=0;column<StationAutoModel::ColumnCount;++column)hidden[QString::number(column)]=true;
        QVERIFY(table->setProperty("hiddenColumns",hidden));QTRY_COMPARE(table->property("visibleColumnCount").toInt(),1);
        QTRY_VERIFY(cell(scrollable,StationAutoModel::Time) && cell(scrollable,StationAutoModel::Time)->isVisible());
        QVERIFY(timeColumn->property("checked").toBool());QVERIFY(!timeColumn->property("enabled").toBool());
        QVERIFY(QMetaObject::invokeMethod(table,"toggleColumn",Q_ARG(QVariant,QVariant(int(StationAutoModel::Time)))));
        QCOMPARE(table->property("visibleColumnCount").toInt(),1);
        QVERIFY(table->setProperty("hiddenColumns",QVariantMap{{"11",true},{"12",true},{"13",true},{"14",true},{"15",true}}));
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
        QTRY_VERIFY(status->isVisible());
        QCOMPARE(status->property("text").toString(),automatic->phase());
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
