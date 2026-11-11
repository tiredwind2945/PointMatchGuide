#include "store/metadata/reacceptancestore.h"
#include "projectdata/report/staticreportexport.h"
#include "pointmatch/report/pointmatchreportexport.h"
#include "report/reportintegrity.h"
#include "ui/qml/states/accountstate.h"
#include "test/projectdata/qmlimportfixture.h"
#include "ui/qml/states/importpagestate.h"
#include "ui/qml/states/preacceptancestate.h"
#include "ui/qml/states/simulationpagestate.h"
#include "ui/qml/states/backendverificationstate.h"
#include "ui/qml/states/reportpagestate.h"
#include "ui/qml/states/mappingpagestate.h"
#include "ui/qml/states/filecomparisonstate.h"
#include "ui/qml/states/validationpagestate.h"
#include "pointmatch/masterstationsimulation/core/preacceptancepolicy.h"
#include "pointmatch/masterstationsimulation/store/preacceptancestore.h"
#include "pointmatch/masterstationsimulation/report/preacceptancereportbuilder.h"
#include "pointmatch/masterstationpointmatch/store/masterstationpointmatchstore.h"
#include "pointmatch/sequenceforwarding/store/sequenceforwardingstore.h"
#include "pointmatch/stationremotecheck/store/backendverificationstore.h"
#include "pointmatch/stationremotecheck/store/backendverificationrepository.h"
#include "pointmatch/stationremotecheck/ui/backendverificationtask.h"
#include "pointmatch/stationremotecheck/core/backendverifier.h"
#include "pointmatch/report/pointmatchreportreader.h"
#include "projectdata/mapping/mappingmaintenance.h"
#include "projectdata/compare/filedifference.h"
#include "projectdata/validate/validationtask.h"
#include "store/configuration/channelconfigstore.h"
#include "store/configuration/pointmatchconfigstore.h"
#include "report/tablereportwriter.h"
#include "report/reportexcelwriter.h"
#include "report/reportpdfwriter.h"
#include "ui/qml/states/workflowstate.h"
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QQuickItem>
#include <QQuickStyle>
#include <QStandardPaths>
#include <QAbstractItemModelTester>
#include <QSignalSpy>
#include <limits>
#include <xlsxcell.h>

class AcceptanceTransport final : public PointMatchTransport
{
public:
    bool connected = true;
    QVariantList multiChannels;
    bool hasChannelSamples() const override { return !multiChannels.isEmpty(); }
    QVariantList acceptanceChannels() const override
    { return multiChannels.isEmpty() ? PointMatchTransport::acceptanceChannels() : multiChannels; }
    bool is104Connected() const override { return connected; }
    int commonAddress() const override { return 1; }
    bool is61850ServerRunning() const override { return false; }
    int clientCount() const override { return 0; }
    bool hasRequiredReportReceivers() const override { return false; }
    bool is61850PointReady(const QString&, int) const override { return false; }
    bool readYXValue(const QString&, bool&) const override { return false; }
    bool simulateYX(const QString&, bool, quint8, const QDateTime&) override { return false; }
    bool simulateYC(const QString&, double, quint8, const QDateTime&) override { return false; }
    bool sendRemoteControl(int, bool) override { return false; }
    bool sendSetpoint(int, double) override { return false; }
};

class QmlEngineeringWorkflowTest final : public QObject
{
    Q_OBJECT
    static QQuickItem* findVisualItem(QQuickItem* root, const QString& name)
    {
        if (root->objectName() == name) return root;
        for (auto* child : root->childItems())
            if (auto* found = findVisualItem(child, name)) return found;
        return nullptr;
    }
    static bool prepare(ProjectFixture& f, bool rcd = false)
    {
        if (!f.init())
            return false;
        QSqlQuery q(f.db);
        if (!q.exec("PRAGMA foreign_keys=ON")
            || !q.exec("UPDATE project SET point_match_mode='master_station_simulation'"))
            return false;
        ChannelConfigStore channel;
        channel.setDatabase(f.db);
        channel.createTables();
        PointMatchConfigStore config;
        config.setDatabase(f.db);
        config.createTables();
        MasterStationPointMatchStore master;
        master.setDatabase(f.db);
        master.createTables();
        BackendVerificationStore backend;
        backend.setDatabase(f.db);
        backend.createTables();
        SequenceForwardingStore sequence;
        sequence.setDatabase(f.db);
        sequence.createTables();
        PreAcceptanceStore pre;
        pre.setDatabase(f.db);
        if (!pre.createTables())
            return false;
        ProjectStore project;
        project.setDatabase(f.db);
        const auto path = f.master();
        if (project.saveProjectFile(4, "v1", "master.xlsx", path, 0, "master-hash") <= 0)
            return false;
        PointTableStore points;
        points.setDatabase(f.db);
        for (int t = 1; t <= 4; ++t)
            if (points.saveMasterPoint(1, t, "点" + QString::number(t), "", t, 7, 1, t == 2 ? 2 : 1) <= 0)
                return false;
        if (rcd)
        {
            if (project.saveProjectFile(2, "v1", "points.rcd", f.rcd(), 0, "rcd-hash") <= 0)
                return false;
            for (int t = 1; t <= 4; ++t)
                if (points.saveRcdPoint(
                        1, 1, 7, t, "点" + QString::number(t), "点" + QString::number(t), "", "", 0, true, "")
                    <= 0)
                    return false;
        }
        return true;
    }
    static PreAcceptanceWrite beginRequest()
    {
        PreAcceptanceWrite r;
        r.begin = true;
        r.run.startedAt = QDateTime::currentDateTimeUtc();
        r.run.operatorName = "测试员";
        r.run.endpoint = "127.0.0.1:2404/1";
        r.run.validationSummary = { "静态校验已跳过可选 RCD" };
        return r;
    }
    static PreAcceptanceEvent sample(int n = 1, int t = 1, int ioa = 7)
    {
        PreAcceptanceEvent e;
        e.sequence = n;
        e.type = t;
        e.ioa = ioa;
        e.value = "1";
        e.receivedAt = QDateTime::currentDateTimeUtc();
        return e;
    }
    static PreAcceptanceConfirmation verdict(const QString& status = "PASS")
    {
        PreAcceptanceConfirmation c;
        c.type = 1;
        c.ioa = 7;
        c.sampleSequence = 1;
        c.status = status;
        c.note = "现场核对";
        c.operatorName = "测试员";
        c.acceptedAt = QDateTime::currentDateTimeUtc();
        return c;
    }
private slots:
    void initTestCase() { QStandardPaths::setTestModeEnabled(true); }

    void preAcceptanceSoeCaptureAndReport()
    {
        ProjectFixture f;QVERIFY(prepare(f));AcceptanceTransport transport;
        transport.multiChannels={QVariantMap{{"channel",0},{"endpoint","a"},{"connected",true}},
                                 QVariantMap{{"channel",1},{"endpoint","b"},{"connected",true}}};
        ImportPageState imports(nullptr,nullptr,nullptr,&transport);imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        auto *state=qobject_cast<PreAcceptanceState*>(imports.preAcceptance());QTRY_VERIFY(state->canStart());
        state->start();QTRY_VERIFY(state->active());
        const int run=f.scalar("SELECT MAX(id) FROM master_simulation_run").toInt();QVERIFY(run>0);
        const auto time=QDateTime::currentDateTimeUtc().addMSecs(100);
        for(int channel:{0,1})for(int value:{1,0}){
            PointMatchSoeSample sample;sample.channel=channel;sample.ioa=7;sample.value=value;
            sample.typeId=30;sample.cause=3;sample.hasFullTimestamp=true;sample.sourceTime=time.addMSecs(value?0:10);
            sample.receivedTime=sample.sourceTime;emit transport.soeSampleReceived(sample);
        }
        PointMatchSoeSample gi;gi.ioa=7;gi.cause=20;gi.receivedTime=time;emit transport.soeSampleReceived(gi);
        state->finish();QTRY_VERIFY(!state->active());
        const auto captured=BackendVerificationRepository::readSoe(f.directory.path(),"MASTER_PREACCEPTANCE",QString::number(run));
        QVERIFY2(captured.error.isEmpty(),qPrintable(captured.error));QCOMPARE(captured.state,QString("CAPTURED"));
        QCOMPARE(captured.master.size(),4);QCOMPARE(captured.context.expectedIoas,QVector<quint32>{7});
        QCOMPARE(captured.master.first().typeId,30);QCOMPARE(captured.master.first().cause,3);
        QVERIFY(captured.master.first().hasFullTimestamp);QCOMPARE(captured.master.last().channel,1);
        WorkflowState workflow;workflow.setNavigation(imports.workflowNavigation());
        QQmlApplicationEngine engine;QSignalSpy warnings(&engine,&QQmlEngine::warnings);
        engine.setInitialProperties({{"workflow",QVariant::fromValue(&workflow)},{"imports",QVariant::fromValue(&imports)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml"));QVERIFY(!engine.rootObjects().isEmpty());
        auto *window=qobject_cast<QQuickWindow*>(engine.rootObjects().first());QVERIFY(window);
        QTRY_VERIFY(workflow.canEnter(3));workflow.setCurrentPage(3);
        QQuickItem *button=nullptr;QTRY_VERIFY((button=findVisualItem(window->contentItem(),"btn_preacceptance_soe")));
        QTRY_VERIFY(button->isEnabled());QVERIFY(QMetaObject::invokeMethod(button,"clicked"));
        auto *dialog=window->findChild<QObject*>("dlg_preacceptance_soe");QVERIFY(dialog);QTRY_VERIFY(dialog->property("opened").toBool());
        auto *backend=qobject_cast<BackendVerificationState*>(qobject_cast<SimulationPageState*>(imports.simulation())->backend());
        QTRY_COMPARE(backend->snapshot().runId,captured.runId);QVERIFY(backend->canImport());
        QVERIFY2(warnings.isEmpty(),warnings.isEmpty()?"":qPrintable(warnings.first().at(0).toString()));
        QVERIFY(QMetaObject::invokeMethod(dialog,"close"));
        const auto local=time.toLocalTime();
        const auto csv=QStringLiteral("序号,等级,发生时间,厂站,间隔,装置,告警对象,告警动作\n1,变位,%1,测试站,,装置,点1,SOE 合\n2,变位,%2,测试站,,装置,点1,SOE 分\n")
            .arg(local.toString("yyyy-MM-dd HH:mm:ss.zzz"),local.addMSecs(10).toString("yyyy-MM-dd HH:mm:ss.zzz"));
        const auto source=f.write("pre-soe.csv",csv.toUtf8());
        auto imported=BackendVerificationTask::importLog(f.directory.path(),captured.runId,source);
        QVERIFY2(imported.error.isEmpty(),qPrintable(imported.error));
        auto checked=BackendVerificationTask::verifySoe(f.directory.path(),captured.runId,1,60,0);
        QVERIFY2(checked.error.isEmpty(),qPrintable(checked.error));QCOMPARE(checked.snapshot.results.size(),4);
        for(const auto &result:checked.snapshot.results)QCOMPARE(result.status,QString("PASS"));
        const auto report=PointMatchReportReader::read(f.directory.path(),run);QVERIFY2(report.error.isEmpty(),qPrintable(report.error));
        QCOMPARE(report.data.soe.status,QString("PASS"));QCOMPARE(report.data.soe.sourceRunId,QString::number(run));
        const auto path=f.source.filePath("pre-soe-report.xlsx");QString error;
        QVERIFY2(ReportExcelWriter::write(report.data,path,&error),qPrintable(error));QXlsx::Document book(path);
        QVERIFY(book.load());QVERIFY(book.selectSheet("SOE专项核对"));
        const auto next=PreAcceptanceRepository::write(f.directory.path(),beginRequest());QVERIFY2(next.error.isEmpty(),qPrintable(next.error));
        PreAcceptanceWrite end;end.runId=next.runId;end.finishState="INCOMPLETE";
        const auto ended=PreAcceptanceRepository::write(f.directory.path(),end);QVERIFY2(ended.error.isEmpty(),qPrintable(ended.error));
        const auto later=PointMatchReportReader::read(f.directory.path(),next.runId);QVERIFY2(later.error.isEmpty(),qPrintable(later.error));
        QCOMPARE(later.data.soe.status,QString("NOT_VERIFIED"));QCOMPARE(later.data.soe.sourceRunId,QString::number(next.runId));
        const auto old=PointMatchReportReader::read(f.directory.path(),run);QVERIFY2(old.error.isEmpty(),qPrintable(old.error));
        QCOMPARE(old.data.soe.status,QString("PASS"));
        PreAcceptanceStore pre;pre.setDatabase(f.db);PreAcceptanceWrite resume;resume.resume=true;resume.runId=run;
        resume.run=pre.run(run,&error);QVERIFY2(error.isEmpty(),qPrintable(error));resume.run.operatorName=QStringLiteral("继验员");
        const auto resumed=PreAcceptanceRepository::write(f.directory.path(),resume);QVERIFY2(resumed.error.isEmpty(),qPrintable(resumed.error));
        const auto resumedSoe=BackendVerificationRepository::readSoe(f.directory.path(),"MASTER_PREACCEPTANCE",QString::number(run));
        QCOMPARE(resumedSoe.state,QString("RUNNING"));QCOMPARE(resumedSoe.checkRevisionId,0);QCOMPARE(resumedSoe.checkRevisions.size(),1);
        end.runId=run;const auto endedResume=PreAcceptanceRepository::write(f.directory.path(),end);QVERIFY2(endedResume.error.isEmpty(),qPrintable(endedResume.error));
    }

    void preAcceptanceSoeWriteRollback()
    {
        ProjectFixture f;QVERIFY(prepare(f));const auto started=PreAcceptanceRepository::write(f.directory.path(),beginRequest());
        QVERIFY2(started.error.isEmpty(),qPrintable(started.error));
        PreAcceptanceWrite request;request.runId=started.runId;request.events={sample()};
        MasterStationYxEvent event;event.ioa=7;event.channel=0;event.cause=3;event.receivedTime=QDateTime::currentDateTimeUtc();request.soeEvents={event};
        QSqlQuery query(f.db);QVERIFY(query.exec("CREATE TRIGGER reject_soe BEFORE INSERT ON backend_master_yx_event BEGIN SELECT RAISE(ABORT,'failure'); END"));
        QVERIFY(!PreAcceptanceRepository::write(f.directory.path(),request).error.isEmpty());
        QCOMPARE(f.scalar("SELECT COUNT(*) FROM master_simulation_event WHERE kind='RECEIVE'").toInt(),0);
        QCOMPARE(f.scalar("SELECT COUNT(*) FROM backend_master_yx_event").toInt(),0);
    }
    void preAcceptanceSoeMissingAndInvalidEvidence()
    {
        BackendVerificationContext context;context.sourceKind="MASTER_PREACCEPTANCE";
        context.sourceRunId="1";context.channels={0,1};context.expectedIoas={7};
        PointMappingRecord point;point.id=1;point.masterPointId=1;point.masterPointType=1;
        point.masterIoa=7;point.masterPointName=QStringLiteral("点1");context.mappings={point};
        const auto time=QDateTime::currentDateTimeUtc();
        MasterStationYxEvent event;event.ioa=7;event.channel=0;event.value=true;event.cause=3;
        event.typeId=1;event.sourceTime=time;event.receivedTime=time;
        HistoryEvent history;history.object=point.masterPointName;history.action=QStringLiteral("SOE 合");history.time=time;
        const auto result=BackendVerifier::verifySoe({event},{history},context,1,60,0);
        bool missingSource=false,missingChannel=false;
        for(const auto &item:result){
            missingSource|=item.channel==0 && item.status!="PASS" && item.note.contains(QStringLiteral("CP56"));
            missingChannel|=item.channel==1 && item.status=="NOT_FOUND";
        }
        QVERIFY(missingSource);QVERIFY(missingChannel);
    }

    void acceptanceReportStandardFieldsAndScopes()
    {
        auto run = beginRequest().run;
        run.channels = {QVariantMap{{"channel",0},{"endpoint","one"}}, QVariantMap{{"channel",1},{"endpoint","two"}}};
        MasterPointRecord yx; yx.pointType=1; yx.ioa=7; yx.masterPointNo=0; yx.name="开关";
        MasterPointRecord yc; yc.pointType=2; yc.ioa=16389; yc.masterPointNo=5; yc.name="电压";
        run.points={yx,yc};
        const auto now=QDateTime::fromString("2026-10-01T12:00:00.000Z",Qt::ISODateWithMs);
        QVector<PreAcceptanceEvent> events;
        for(int i=0;i<6;++i) {
            auto e=sample(i+1,i<4?1:2,i<4?7:16389); e.channel=i%2;
            e.value=i<2?"1":i<4?"0":i==4?"10.1":"10.105";
            e.protocolTime=now.addSecs(i); e.receivedAt=e.protocolTime; events.append(e);
        }
        auto a=verdict(); a.sampleSequence=4; a.acceptedAt=now.addSecs(10);
        auto b=a; b.type=2; b.ioa=16389; b.sampleSequence=6;
        const auto report=PreAcceptanceReportBuilder::build("工程",run,events,{a,b});
        QCOMPARE(report.rows[0].pointNumber,QString("0"));
        QCOMPARE(report.rows[1].pointNumber,QString("5"));
        QVERIFY(report.rows[0].actionTime.contains("通道 1") && report.rows[0].resetTime.contains("通道 2"));
        QVERIFY(report.rows[1].channelResults.contains("值=10.1") && report.rows[1].channelResults.contains("值=10.105"));
        QTemporaryDir dir; QVERIFY(dir.isValid());
        const auto config=dir.filePath("config.db");
        for (int scope=0;scope<=2;++scope) {
            const auto result=PointMatchReportExport::write(report,dir.filePath(QString("report%1.xlsx").arg(scope)),config,scope);
            QVERIFY2(result.error.isEmpty(),qPrintable(result.error));
            QVERIFY(PointMatchReportExport::verify(result.path,config).isEmpty());
            QXlsx::Document book(result.path); QVERIFY(book.load());
            QVERIFY(book.selectSheet("报告总览"));
            QMap<QString,QString> summary;
            for (int line=3;line<35;++line) summary[book.read(line,1).toString()]=book.read(line,2).toString();
            QCOMPARE(summary.value("可测试点"),scope==0?QString("2"):QString("1"));
            QCOMPARE(summary.value("人工确认通过"),scope==0?QString("2"):QString("1"));
            if(scope!=2) {
                QVERIFY(book.selectSheet("遥信验收报告")); QCOMPARE(book.read(2,1).toString(),QString("0"));
                QCOMPARE(book.read(2,2).toString(),QString("开关"));
                QVERIFY(book.read(2,3).toString().contains("通道 1"));
                QVERIFY(book.read(2,4).toString().contains("通道 2"));
                QCOMPARE(book.read(2,6).toString(),QString("测试员"));
            } else QVERIFY(!book.selectSheet("遥信验收报告"));
            if(scope!=1) {
                QVERIFY(book.selectSheet("遥测验收报告")); QCOMPARE(book.read(2,1).toString(),QString("5"));
                QVERIFY(book.read(2,3).toString().contains("通道 1：10.1"));
                QVERIFY(book.read(2,3).toString().contains("通道 2：10.105"));
                QCOMPARE(book.read(2,7).toString(),QString("16389"));
            } else QVERIFY(!book.selectSheet("遥测验收报告"));
            QVERIFY(book.selectSheet("接收与命令记录")); QCOMPARE(book.read(7,1).toString(),QString("6"));
            const auto pdf=PointMatchReportExport::write(report,dir.filePath(QString("report%1.pdf").arg(scope)),config,scope);
            QVERIFY2(pdf.error.isEmpty(),qPrintable(pdf.error));
            QVERIFY(PointMatchReportExport::verify(pdf.path,config).isEmpty());
            const auto capture=qEnvironmentVariable("PMG_STANDARD_REPORT_CAPTURE");
            if (!capture.isEmpty()) QVERIFY(QFile::copy(pdf.path,capture+QString::number(scope)+".pdf"));
        }
        auto missing=report; missing.rows.removeLast();
        QVERIFY(!PreAcceptanceReportBuilder::selectReportType(missing,2).isEmpty());
        QVERIFY(!PreAcceptanceReportBuilder::selectReportType(missing,3).isEmpty());
        auto noTimestamp=events; noTimestamp[0].protocolTime={}; noTimestamp.remove(2,2);
        auto incomplete=a; incomplete.sampleSequence=2;
        const auto truthful=PreAcceptanceReportBuilder::build("工程",run,noTimestamp,{incomplete});
        QVERIFY(truthful.rows[0].actionTime.contains("无协议时标"));
        QVERIFY(truthful.rows[0].resetTime.contains("未收到"));
        noTimestamp.removeLast();
        const auto missingChannel=PreAcceptanceReportBuilder::build("工程",run,noTimestamp,{a,b});
        QVERIFY(missingChannel.rows[1].channelValues.contains("通道 2：未收到"));
    }

    void multiChannelPolicyAndFrozenEvidence()
    {
        auto run=beginRequest().run;
        MasterPointRecord point; point.pointType=1; point.ioa=7; point.name="遥信";
        run.points={point};
        QVector<PreAcceptanceEvent> events;
        const auto now=QDateTime::currentDateTimeUtc();
        for (int i=0;i<4;++i) {
            run.channels.append(QVariantMap{{"channel",i},{"endpoint",QString("host%1").arg(i)}});
            auto e=sample(i+1);e.channel=i;e.receivedAt=now.addMSecs(i);e.protocolTime=now;
            events.append(e);
        }
        QVERIFY(PreAcceptancePolicy::validateRun(run).isEmpty());
        auto c=verdict();c.sampleSequence=4;
        QVERIFY(PreAcceptancePolicy::validateConfirmation(run,events,c).isEmpty());
        auto missing=events;missing.removeLast();
        QVERIFY(PreAcceptancePolicy::validateConfirmation(run,missing,c).size()>0);
        auto mismatch=events;mismatch[0].value="0";
        QVERIFY(PreAcceptancePolicy::validateConfirmation(run,mismatch,c).contains("不一致"));
        mismatch=events;mismatch[0].quality=0x80;
        QVERIFY(PreAcceptancePolicy::validateConfirmation(run,mismatch,c).contains("品质"));
        mismatch=events;mismatch[0].protocolTime=now.addMSecs(-1001);
        QVERIFY(PreAcceptancePolicy::validateConfirmation(run,mismatch,c).contains("时标"));
        mismatch=events;mismatch[0].receivedAt=now.addMSecs(-1001);
        QVERIFY(PreAcceptancePolicy::validateConfirmation(run,mismatch,c).contains("时间"));
        mismatch=events;for(auto &e:mismatch)e.protocolTime={};
        QVERIFY(PreAcceptancePolicy::validateConfirmation(run,mismatch,c).isEmpty());
        // 后续坏样本不改写已引用的四路证据。
        auto late=events[0];late.sequence=5;late.value="0";events.append(late);
        QVERIFY(PreAcceptancePolicy::validateConfirmation(run,events,c).isEmpty());
        const auto report=PreAcceptanceReportBuilder::build("工程",run,events,{c});
        QVERIFY(report.rows[0].channelResults.contains("通道 4"));
        QVERIFY(!report.rows[0].channelResults.contains("值=0"));
        QVERIFY(report.rows[0].actionTime.contains("通道 4"));
        QCOMPARE(report.auditRows[3].last(),QString("4"));
        QTemporaryDir output; QVERIFY(output.isValid()); QString error;
        const auto xlsx=output.filePath("multi.xlsx"), pdf=output.filePath("multi.pdf");
        QVERIFY2(ReportExcelWriter::write(report,xlsx,&error),qPrintable(error));
        QXlsx::Document workbook(xlsx);QVERIFY(workbook.load());
        QVERIFY(workbook.selectSheet("人工预验收明细"));
        QVERIFY(workbook.read(2,12).toString().contains("通道 4"));
        QVERIFY(workbook.read(2,13).toString().contains("通道 4"));
        QVERIFY(workbook.selectSheet("接收与命令记录"));
        QCOMPARE(workbook.read(5,11).toString(),QString("4"));
        QVERIFY2(ReportPdfWriter::write(report,pdf,&error),qPrintable(error));
        const auto capture=qEnvironmentVariable("PMG_MULTICHANNEL_REPORT");
        if(!capture.isEmpty()) { QVERIFY(QFile::copy(pdf,capture+".pdf")); QVERIFY(QFile::copy(xlsx,capture+".xlsx")); }

        run.channels.append(run.channels[0]);
        QVERIFY(!PreAcceptancePolicy::validateRun(run).isEmpty());
        run.channels.removeLast();run.ycTolerancePct=std::numeric_limits<double>::quiet_NaN();
        QVERIFY(!PreAcceptancePolicy::validateRun(run).isEmpty());
    }
    void multiChannelAnalogAndCommands()
    {
        auto run=beginRequest().run;
        run.channels={QVariantMap{{"channel",0},{"endpoint","a"}},QVariantMap{{"channel",1},{"endpoint","b"}}};
        auto a=sample(1,2),b=sample(2,2);b.channel=1;a.value="0";b.value="0.001";
        QVERIFY(PreAcceptancePolicy::compare(run,{a,b},2,7,2).consistent);
        b.value="0.0011";QVERIFY(!PreAcceptancePolicy::compare(run,{a,b},2,7,2).consistent);
        b.value="nan";QVERIFY(!PreAcceptancePolicy::compare(run,{a,b},2,7,2).consistent);
        a.value="-100";b.value="-100.05";QVERIFY(PreAcceptancePolicy::compare(run,{a,b},2,7,2).consistent);
        a.kind="COMMAND";a.type=3;a.value="1";
        QVERIFY(PreAcceptancePolicy::compare(run,{a},3,7,1).consistent);
        a.channel=1;QVERIFY(!PreAcceptancePolicy::validateEvent(run,a).isEmpty());
    }
    void multiChannelPersistenceAndRejection()
    {
        ProjectFixture f;QVERIFY(prepare(f));
        auto request=beginRequest();
        for(int i=0;i<4;++i)request.run.channels.append(QVariantMap{{"channel",i},{"endpoint",QString("host%1").arg(i)}});
        const auto started=PreAcceptanceRepository::write(f.directory.path(),request);
        QVERIFY2(started.error.isEmpty(),qPrintable(started.error));
        request={};request.runId=started.runId;
        for(int i=0;i<4;++i){auto e=sample(i+1);e.channel=i;request.events.append(e);}
        auto c=verdict();c.sampleSequence=4;request.confirmations={c};
        QVERIFY(PreAcceptanceRepository::write(f.directory.path(),request).error.isEmpty());
        PreAcceptanceStore store;store.setDatabase(f.db);
        QCOMPARE(store.run(started.runId,nullptr).channels.size(),4);
        QCOMPARE(store.events(started.runId,nullptr)[3].channel,3);
        QSqlQuery q(f.db);QVERIFY(!q.exec("UPDATE master_simulation_run SET channels_json='[]'"));
        request.events={sample(5)};request.events[0].channel=4;request.confirmations={};
        QVERIFY(!PreAcceptanceRepository::write(f.directory.path(),request).error.isEmpty());
        QCOMPARE(store.events(started.runId,nullptr).size(),4);
        request.events={sample(5)};request.events[0].value="0";c.sampleSequence=5;request.confirmations={c};
        QVERIFY(!PreAcceptanceRepository::write(f.directory.path(),request).error.isEmpty());
        QCOMPARE(store.events(started.runId,nullptr).size(),4); // 事件与失败确认同事务回滚
    }
    void qmlMultiChannelAcceptanceAndNonCurrentDisconnect()
    {
        ProjectFixture f;QVERIFY(prepare(f));
        AcceptanceTransport transport;
        for(int i=0;i<4;++i)transport.multiChannels.append(QVariantMap{{"channel",i},{"endpoint",QString("host%1").arg(i)},{"connected",true}});
        ImportPageState imports(nullptr,nullptr,nullptr,&transport);
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        auto *state=qobject_cast<PreAcceptanceState*>(imports.preAcceptance());
        QTRY_VERIFY(state->canStart());
        auto offline=transport.multiChannels[3].toMap();offline["connected"]=false;transport.multiChannels[3]=offline;
        QVERIFY(!state->canStart());offline["connected"]=true;transport.multiChannels[3]=offline;
        state->configureComparison(30,0.1);state->start();QTRY_VERIFY(state->active());
        QAbstractItemModelTester tester(state->table(),QAbstractItemModelTester::FailureReportingMode::QtTest);
        const auto now=QDateTime::currentDateTimeUtc();
        emit transport.channelYxReceived(0,7,true,0,now);
        QTRY_VERIFY(state->alert().contains("缺报"));
        state->select(0);state->confirm("PASS","现场核对");
        QCOMPARE(f.scalar("SELECT COUNT(*) FROM master_simulation_confirmation").toInt(),0);
        // 重新四路同步发点，不能用上一次超窗的样本拼成通过。
        for(int i=0;i<4;++i)emit transport.channelYxReceived(i,7,true,0,now);
        QTRY_VERIFY(state->canConfirm());state->confirm("PASS","四路核对");
        QTRY_COMPARE(f.scalar("SELECT COUNT(*) FROM master_simulation_confirmation").toInt(),1);
        QVERIFY(state->alert().isEmpty());
        offline["connected"]=false;transport.multiChannels[3]=offline;emit transport.channelStateChanged();
        QTRY_VERIFY(!state->active());
        QCOMPARE(f.scalar("SELECT state FROM master_simulation_run").toString(),QString("INTERRUPTED"));
        const auto report=PointMatchReportReader::read(f.directory.path());
        QVERIFY2(report.error.isEmpty(),qPrintable(report.error));
        QCOMPARE(report.data.pass,1);QVERIFY(report.data.rows[0].channelResults.contains("通道 4"));
    }
    void resumePreservesEvidenceAndRejectsOldSamples()
    {
        ProjectFixture f; QVERIFY(prepare(f));
        auto request = beginRequest();
        for (int i=0; i<4; ++i) request.run.channels.append(QVariantMap{{"channel",i},{"endpoint",QString("host%1").arg(i)}});
        auto started = PreAcceptanceRepository::write(f.directory.path(), request);
        QVERIFY2(started.error.isEmpty(), qPrintable(started.error));
        PreAcceptanceWrite write; write.runId=started.runId;
        for (int i=0; i<4; ++i) { auto e=sample(i+1); e.channel=i; write.events.append(e); }
        auto c=verdict(); c.sampleSequence=4; write.confirmations={c}; write.finishState="INTERRUPTED";
        QVERIFY(PreAcceptanceRepository::write(f.directory.path(),write).error.isEmpty());
        const auto available=PreAcceptanceRepository::read(f.directory.path());
        QCOMPARE(available.resumableRuns.size(),1);
        request.begin=false; request.resume=true; request.runId=started.runId; request.run.operatorName="继验员";
        auto changed=request; changed.run.comparisonWindowMs++;
        QVERIFY(!PreAcceptanceRepository::write(f.directory.path(),changed).error.isEmpty());
        changed=request; changed.run.channel=1;
        QVERIFY(!PreAcceptanceRepository::write(f.directory.path(),changed).error.isEmpty());
        changed=request; changed.run.channels.removeLast();
        QVERIFY(!PreAcceptanceRepository::write(f.directory.path(),changed).error.isEmpty());
        auto resumed=PreAcceptanceRepository::write(f.directory.path(),request);
        QVERIFY2(resumed.error.isEmpty(),qPrintable(resumed.error));
        QCOMPARE(resumed.runId,started.runId); QCOMPARE(resumed.lastSequence,6);
        QCOMPARE(resumed.confirmations.size(),1); QCOMPARE(resumed.confirmations[0].operatorName,QString("测试员"));
        PreAcceptanceStore store; store.setDatabase(f.db); QString error;
        const auto frozenReport=PreAcceptanceReportBuilder::build("工程",resumed.run,store.events(started.runId,&error),resumed.confirmations);
        QVERIFY(error.isEmpty()); QCOMPARE(frozenReport.pass,1);
        QVERIFY(frozenReport.rows[0].channelResults.contains("通道 4"));
        QVERIFY(!frozenReport.rows[0].channelResults.contains("缺报"));
        write.events.clear(); write.finishState.clear();
        QVERIFY(!PreAcceptanceRepository::write(f.directory.path(),write).error.isEmpty()); // old confirmation
        auto e=sample(7); write.events={e}; c.sampleSequence=7; write.confirmations={c};
        QVERIFY(!PreAcceptanceRepository::write(f.directory.path(),write).error.isEmpty()); // three old channels
        write.confirmations.clear();
        QVERIFY(PreAcceptanceRepository::write(f.directory.path(),write).error.isEmpty());
        write.events.clear();
        for (int i=1; i<4; ++i) { auto fresh=sample(7+i); fresh.channel=i; write.events.append(fresh); }
        c.sampleSequence=10; c.operatorName="继验员"; write.confirmations={c}; write.finishState="INCOMPLETE";
        QVERIFY(PreAcceptanceRepository::write(f.directory.path(),write).error.isEmpty());
        const auto report=PointMatchReportReader::read(f.directory.path());
        QVERIFY2(report.error.isEmpty(),qPrintable(report.error)); QCOMPARE(report.data.pass,1);
        QCOMPARE(report.data.rows[0].acceptorName,QString("继验员"));
        bool resumeFound=false;
        for (const auto& row : report.data.auditRows) resumeFound |= row.contains("RESUME") && row.contains("继验员");
        QVERIFY(resumeFound);
        QSqlQuery q(f.db); QVERIFY(!q.exec("DELETE FROM master_simulation_event WHERE kind='LIFECYCLE'"));
        QVERIFY(q.exec("UPDATE master_point SET ratio=3 WHERE point_type=2"));
        QVERIFY(!PreAcceptanceRepository::write(f.directory.path(),request).error.isEmpty());
        QVERIFY(q.exec("UPDATE master_point SET ratio=2 WHERE point_type=2"));
        QVERIFY(q.exec("UPDATE project_file SET version='v2' WHERE file_type=4"));
        QVERIFY(!PreAcceptanceRepository::write(f.directory.path(),request).error.isEmpty());
    }
    void resumeAuditFailureRollsBack()
    {
        ProjectFixture f; QVERIFY(prepare(f));
        auto request=beginRequest(); auto started=PreAcceptanceRepository::write(f.directory.path(),request);
        QVERIFY(started.error.isEmpty());
        PreAcceptanceWrite end; end.runId=started.runId; end.finishState="INTERRUPTED";
        QVERIFY(PreAcceptanceRepository::write(f.directory.path(),end).error.isEmpty());
        QSqlQuery q(f.db);
        QVERIFY(q.exec("CREATE TRIGGER reject_resume BEFORE INSERT ON master_simulation_event WHEN NEW.value='RESUME' BEGIN SELECT RAISE(ABORT,'test audit failure'); END"));
        request.begin=false; request.resume=true; request.runId=started.runId;
        QVERIFY(!PreAcceptanceRepository::write(f.directory.path(),request).error.isEmpty());
        QCOMPARE(f.scalar("SELECT state FROM master_simulation_run").toString(),QString("INTERRUPTED"));
        QCOMPARE(f.scalar("SELECT COUNT(*) FROM master_simulation_event").toInt(),1);
        QVERIFY(q.exec("DROP TRIGGER reject_resume"));
        QVERIFY(PreAcceptanceRepository::write(f.directory.path(),request).error.isEmpty());
        QCOMPARE(f.scalar("SELECT COUNT(*) FROM master_simulation_event").toInt(),2);
        QVERIFY(!q.exec("INSERT INTO master_simulation_event(run_id,sequence,point_type,ioa,kind,channel,value,quality,success,received_at,note) VALUES(1,3,1,7,'LIFECYCLE',0,'RESUME',0,1,'now','invalid')"));
    }
    void resumeCrashAndCompletedBoundaries()
    {
        ProjectFixture f; QVERIFY(prepare(f));
        auto request=beginRequest(); auto started=PreAcceptanceRepository::write(f.directory.path(),request);
        QVERIFY(started.error.isEmpty());
        request.begin=false; request.resume=true; request.runId=started.runId;
        auto resumed=PreAcceptanceRepository::write(f.directory.path(),request);
        QVERIFY2(resumed.error.isEmpty(),qPrintable(resumed.error)); QCOMPARE(resumed.lastSequence,2);
        QCOMPARE(f.scalar("SELECT value FROM master_simulation_event WHERE sequence=1").toString(),QString("RECOVER_INTERRUPTED"));
        PreAcceptanceWrite end; end.runId=started.runId; end.finishState="COMPLETED";
        QVERIFY(PreAcceptanceRepository::write(f.directory.path(),end).error.isEmpty());
        QVERIFY(!PreAcceptanceRepository::write(f.directory.path(),request).error.isEmpty());
        request.runId=999; QVERIFY(!PreAcceptanceRepository::write(f.directory.path(),request).error.isEmpty());
        QVERIFY(PreAcceptanceRepository::read(f.directory.path()).resumableRuns.isEmpty());
    }
    void qmlResumeAfterReopenRequiresFreshChannels()
    {
        ProjectFixture f; QVERIFY(prepare(f)); AcceptanceTransport transport;
        for(int i=0;i<4;++i) transport.multiChannels.append(QVariantMap{{"channel",i},{"endpoint",QString("host%1").arg(i)},{"connected",true}});
        {
            ImportPageState imports(nullptr,nullptr,nullptr,&transport);
            imports.openProject(QUrl::fromLocalFile(f.directory.path()));
            auto* state=qobject_cast<PreAcceptanceState*>(imports.preAcceptance()); QTRY_VERIFY(state->canStart());
            state->start(); QTRY_VERIFY(state->active());
            for(int i=0;i<4;++i) emit transport.channelYxReceived(i,7,true,0,{});
            state->select(0); QTRY_VERIFY(state->canConfirm()); state->confirm("PASS","原确认");
            QTRY_COMPARE(f.scalar("SELECT COUNT(*) FROM master_simulation_confirmation").toInt(),1);
            state->finish(); QTRY_VERIFY(!state->active());
        }
        ImportPageState imports(nullptr,nullptr,nullptr,&transport);
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        auto* state=qobject_cast<PreAcceptanceState*>(imports.preAcceptance()); QTRY_VERIFY(state->canStart());
        QCOMPARE(state->resumableRuns().size(),1); state->resume(1); QTRY_VERIFY(state->active());
        QVERIFY(state->counts().contains("人工通过 1")); state->select(0); state->confirm("PASS","不能复用");
        QCOMPARE(f.scalar("SELECT COUNT(*) FROM master_simulation_confirmation").toInt(),1);
        emit transport.channelYxReceived(0,7,true,0,{}); state->confirm("PASS","仍然缺报");
        QCOMPARE(f.scalar("SELECT COUNT(*) FROM master_simulation_confirmation").toInt(),1);
        for(int i=1;i<4;++i) emit transport.channelYxReceived(i,7,true,0,{});
        QTRY_VERIFY(state->canConfirm()); state->confirm("PASS","恢复后四路确认");
        QTRY_COMPARE(f.scalar("SELECT COUNT(*) FROM master_simulation_confirmation").toInt(),2);
        state->finish(); QTRY_VERIFY(!state->active());
        QCOMPARE(f.scalar("SELECT COUNT(*) FROM master_simulation_run").toInt(),1);
    }
    void basisAndConfirmationBoundaries()
    {
        MasterPointRecord p;
        p.pointType = 1;
        p.ioa = 7;
        p.name = "信号";
        QVariantList files { QVariantMap { { "file_type", 4 } } };
        QVERIFY(PreAcceptancePolicy::validateBasis({ p }, files).isEmpty());
        QVERIFY(!PreAcceptancePolicy::validateBasis({ }, files).isEmpty());
        QVERIFY(!PreAcceptancePolicy::validateBasis({ p }, { }).isEmpty());
        QVERIFY(!PreAcceptancePolicy::validateBasis({ p, p }, files).isEmpty());
        auto bad = p;
        bad.ioa = 0;
        QVERIFY(!PreAcceptancePolicy::validateBasis({ bad }, files).isEmpty());
        bad = p;
        bad.pointType = 2;
        bad.ratio = 0;
        QVERIFY(!PreAcceptancePolicy::validateBasis({ bad }, files).isEmpty());
        PreAcceptanceRun run;
        run.points = { p };
        auto c = verdict();
        auto e = sample();
        QVERIFY(PreAcceptancePolicy::validateConfirmation(run, { e }, c).isEmpty());
        e.quality = 0x80;
        QVERIFY(!PreAcceptancePolicy::validateConfirmation(run, { e }, c).isEmpty());
        QVERIFY(!PreAcceptancePolicy::validateConfirmation(run, { }, c).isEmpty());
        c.note.clear();
        QVERIFY(!PreAcceptancePolicy::validateConfirmation(run, { sample() }, c).isEmpty());
        c = verdict("FAIL");
        c.sampleSequence = 0;
        QVERIFY(PreAcceptancePolicy::validateConfirmation(run, { }, c).isEmpty());
        c.ioa = 99;
        QVERIFY(!PreAcceptancePolicy::validateConfirmation(run, { }, c).isEmpty());
        c = verdict("UNTESTED");
        c.note.clear();
        QVERIFY(PreAcceptancePolicy::validateConfirmation(run, { }, c).isEmpty());
    }
    void repositoryAtomicityAuditAndFrozenReport()
    {
        ProjectFixture f;
        QVERIFY(prepare(f));
        auto out = PreAcceptanceRepository::write(f.directory.path(), beginRequest());
        QVERIFY2(out.error.isEmpty(), qPrintable(out.error));
        QVERIFY(out.runId > 0);
        const int id = out.runId;
        QSqlQuery q(f.db);
        QVERIFY(q.exec("UPDATE master_point SET name='已修改'"));
        QVERIFY(!q.exec("UPDATE master_simulation_run SET points_json='[]'"));
        PreAcceptanceWrite r;
        r.runId = id;
        r.events = { sample() };
        r.confirmations = { verdict() };
        QVERIFY(PreAcceptanceRepository::write(f.directory.path(), r).error.isEmpty());
        QVERIFY(!q.exec("DELETE FROM master_simulation_event"));
        QVERIFY(!q.exec("UPDATE master_simulation_confirmation SET status='FAIL'"));
        r.events = { sample(2) };
        auto invalid = verdict();
        invalid.ioa = 99;
        r.confirmations = { invalid };
        QVERIFY(!PreAcceptanceRepository::write(f.directory.path(), r).error.isEmpty());
        QCOMPARE(f.scalar("SELECT COUNT(*) FROM master_simulation_event").toInt(), 1);
        auto later = sample(2);
        later.value = "0";
        later.quality = 0x80;
        const auto frozen
            = PreAcceptanceReportBuilder::build("工程", out.run, { sample(), later }, { verdict() });
        QCOMPARE(frozen.rows[0].recv, QString("1"));
        QCOMPARE(frozen.rows[0].status, QString("PASS"));
        r.events = { sample(2, 1, 99) };
        r.confirmations = { };
        r.finishState = "INCOMPLETE";
        QVERIFY(PreAcceptanceRepository::write(f.directory.path(), r).error.isEmpty());
        const auto report = PointMatchReportReader::read(f.directory.path());
        QVERIFY2(report.error.isEmpty(), qPrintable(report.error));
        QCOMPARE(report.data.total, 4);
        QCOMPARE(report.data.pass, 1);
        QCOMPARE(report.data.unexecuted, 3);
        QCOMPARE(report.data.rows[0].name, QString("点1"));
        QCOMPARE(report.data.auditRows.size(), 3);
        QVERIFY(report.data.contextNotes.contains("静态校验已跳过可选 RCD"));
        QString error;
        const auto xlsx = f.source.filePath("acceptance.xlsx");
        QVERIFY2(ReportExcelWriter::write(report.data, xlsx, &error), qPrintable(error));
        QXlsx::Document workbook(xlsx);
        QVERIFY(workbook.load());
        QVERIFY(workbook.selectSheet("人工预验收明细"));
        QCOMPARE(workbook.read(2, 1).toString(), QString("PASS"));
        QCOMPARE(workbook.read(2, 2).toString(), QString("点1"));
        QVERIFY(workbook.selectSheet("接收与命令记录"));
        QCOMPARE(workbook.dimension().lastRow(), 4);
        const auto pdf = f.source.filePath("acceptance.pdf");
        QVERIFY2(ReportPdfWriter::write(report.data, pdf, &error), qPrintable(error));
        QFile pdfFile(pdf);
        QVERIFY(pdfFile.open(QIODevice::ReadOnly));
        QVERIFY(pdfFile.read(5) == "%PDF-");
        r.events = { sample(3) };
        r.finishState.clear();
        QVERIFY(!PreAcceptanceRepository::write(f.directory.path(), r).error.isEmpty());
    }
    void incompleteRecoveryAndOptionalRcd()
    {
        ProjectFixture f;
        QVERIFY(prepare(f));
        auto out = PreAcceptanceRepository::write(f.directory.path(), beginRequest());
        QVERIFY(out.error.isEmpty());
        const auto second = PreAcceptanceRepository::write(f.directory.path(), beginRequest());
        QVERIFY(second.error.isEmpty());
        QCOMPARE(f.scalar("SELECT state FROM master_simulation_run WHERE id=1").toString(),
            QString("INTERRUPTED"));
        const auto validation = ValidationTask::run(f.directory.path());
        QVERIFY2(validation.completed, qPrintable(validation.error));
        QCOMPARE(validation.snapshot.coherence.coherenceScope, CoherenceCheckScope::MasterToRcd);
        QVERIFY(validation.coherence.isEmpty());
        QVERIFY(!validation.snapshot.categories.contains("SCD"));
    }
    void masterRcdTypeAndIoaScope()
    {
        ProjectFixture f;
        QVERIFY(prepare(f, true));
        const auto validation = ValidationTask::run(f.directory.path());
        QVERIFY2(validation.completed, qPrintable(validation.error));
        QCOMPARE(validation.coherence.size(), 4);
        for (const auto& v : validation.coherence)
            QCOMPARE(v.role, CoherenceRowResult::Status::Pass);
        QSqlQuery q(f.db);
        QVERIFY(q.exec("UPDATE rcd_point SET point_no=8 WHERE point_type=1"));
        const auto failed = ValidationTask::run(f.directory.path());
        QVERIFY2(failed.completed, qPrintable(failed.error));
        QVERIFY(failed.coherence[0].role == CoherenceRowResult::Status::Different);
        MappingStore maps;
        maps.setDatabase(f.db);
        const int mid = maps.savePointMapping(1, 0, 1, 1, 0, 0, "MANUAL");
        QVERIFY(mid > 0);
        QVERIFY(maps.setMappingManualConfirmed(mid, true, "测试员"));
        const auto confirmed = ValidationTask::run(f.directory.path());
        QVERIFY(confirmed.completed);
        QCOMPARE(confirmed.coherence[0].role, CoherenceRowResult::Status::Manual);
    }
    void mappingCreateEditResetAndRollback()
    {
        ProjectFixture f;
        QVERIFY(prepare(f, true));
        MappingMaintenanceWrite r;
        r.rcdId = 1;
        r.masterId = 1;
        r.notes = "原备注";
        r.operatorName = "测试员";
        QVERIFY(MappingMaintenance::write(f.directory.path(), r).isEmpty());
        auto snapshot = MappingMaintenance::read(f.directory.path());
        QVERIFY(snapshot.error.isEmpty());
        QCOMPARE(snapshot.mappings.size(), 1);
        r.expected = snapshot.mappings.first();
        r.kind = MappingMaintenanceWrite::Confirm;
        r.confirmed = true;
        QVERIFY(MappingMaintenance::write(f.directory.path(), r).isEmpty());
        QVERIFY(!MappingMaintenance::write(f.directory.path(), r)
                .isEmpty()); // stale operator / confirmation snapshot
        r.expected = MappingMaintenance::read(f.directory.path()).mappings.first();
        r.kind = MappingMaintenanceWrite::Save;
        r.masterId = 2;
        QVERIFY(!MappingMaintenance::write(f.directory.path(), r).isEmpty()); // type mismatch
        QSqlQuery q(f.db);
        QVERIFY(q.exec(
            "INSERT INTO point_acceptance_record(project_id,mapping_id,status,acceptance_time,acceptor_name) "
            "VALUES(1,1,'PASS','2026-10-02','测试员')"));
        QVERIFY(q.exec("UPDATE point_mapping SET check_status='PASS',test_value_recv='1'"));
        r.expected = MappingMaintenance::read(f.directory.path()).mappings.first();
        r.masterId = 0;
        r.notes = "解绑";
        QVERIFY(MappingMaintenance::write(f.directory.path(), r).isEmpty());
        QCOMPARE(f.scalar("SELECT check_status FROM point_mapping").toString(), QString("UNTESTED"));
        QCOMPARE(f.scalar("SELECT manual_confirmed FROM point_mapping").toInt(), 0);
        QCOMPARE(f.scalar("SELECT COUNT(*) FROM point_acceptance_record").toInt(), 1);
        r.expected = MappingMaintenance::read(f.directory.path()).mappings.first();
        r.kind = MappingMaintenanceWrite::Reset;
        QVERIFY(q.exec("CREATE TRIGGER injected_mapping BEFORE UPDATE OF notes ON point_mapping BEGIN SELECT "
                       "RAISE(ABORT,'injected'); END"));
        QVERIFY(!MappingMaintenance::write(f.directory.path(), r).isEmpty());
        QCOMPARE(f.scalar("SELECT notes FROM point_mapping").toString(), QString("解绑"));
        QVERIFY(q.exec("DROP TRIGGER injected_mapping"));
        QVERIFY(MappingMaintenance::write(f.directory.path(), r).isEmpty());
        QCOMPARE(f.scalar("SELECT mapping_status FROM point_mapping").toString(), QString("UNMAPPED"));
        r = { };
        r.rcdId = 999;
        QVERIFY(!MappingMaintenance::write(f.directory.path(), r).isEmpty());
    }
    void extendedVersionComparison() {
        ProjectFixture f;QVERIFY(f.init());QVERIFY(f.importScd());QString error;FileDifference::RecordMap rcd,master;
        const auto prepared=EngineeringImportTask::prepare(f.directory.path(),f.rcd(),2);QVERIFY(prepared.isValid());QVERIFY(EngineeringImportTask::commit(prepared.prepared,{}, {0,0,0,0}).committed);
        QSqlQuery query(f.db);QVERIFY(query.exec("UPDATE point_mapping SET check_status='PASS' WHERE rcd_point_id IS NOT NULL"));
        QVERIFY(FileDifference::collectRcd(f.rcd(),&rcd,&error));QVERIFY(rcd.contains("YK#30"));QVERIFY(rcd.contains("YT#40"));
        QVERIFY2(FileDifference::collectMaster(f.master(),&master,&error),qPrintable(error));QVERIFY(!master.isEmpty());
        FileDifference::RecordMap a{{"point",{{"类型","点"},{"描述","same"}}}},b=a;b["point"]["新增字段"]="new";
        QVector<FileDifferenceRow> rows;FileDifference::computeDiff(a,b,&rows);QCOMPARE(rows.size(),1);QCOMPARE(rows[0].field,QString("新增字段"));
        ImportPageState imports;imports.openProject(QUrl::fromLocalFile(f.directory.path()));QTRY_VERIFY(imports.hasProject());
        auto* state=qobject_cast<FileComparisonState*>(imports.fileComparison());QTRY_VERIFY(!state->busy());
        const auto oldFile=f.master();QFile input(oldFile);QVERIFY(input.open(QIODevice::ReadOnly));const auto oldCopy=f.write("old.xlsx",input.readAll());input.close();
        QXlsx::Document workbook(oldFile);QVERIFY(workbook.load());QVERIFY(workbook.selectSheet("遥信"));workbook.write(2,2,"改名");QVERIFY(workbook.save());
        state->comparePaths(3,oldCopy,oldFile);QTRY_VERIFY(!state->busy());QVERIFY2(state->canExport(),qPrintable(state->message()));QVERIFY(state->table()->rowCount()>0);
        QVERIFY(!state->reacceptance().isEmpty());const auto count=state->reacceptance().size();
        QCOMPARE(f.scalar("SELECT COUNT(*) FROM point_mapping WHERE check_status='PASS'").toInt(),count);
        state->comparePaths(3,"/missing.xlsx",oldFile);QTRY_VERIFY(!state->busy());QVERIFY(!state->canExport());QVERIFY(state->reacceptance().isEmpty());
    }
    void fileDifferenceAndLiteralWorkbook()
    {
        FileDifference::RecordMap a { { "same", { { "类型", "点" }, { "描述", "旧" } } },
            { "deleted", { { "类型", "点" } } } };
        FileDifference::RecordMap b { { "same", { { "类型", "点" }, { "描述", "新" } } },
            { "added", { { "类型", "点" } } } };
        QVector<FileDifferenceRow> rows;
        FileDifference::computeDiff(a, b, &rows);
        QCOMPARE(rows.size(), 3);
        QVector<FileDifferenceRow> identical;
        FileDifference::computeDiff(a, a, &identical);
        QVERIFY(identical.isEmpty());
        QString error;
        FileDifference::RecordMap parsed;
        QVERIFY(!FileDifference::collectRcd("/nonexistent.rcd", &parsed, &error));
        QVERIFY(!error.isEmpty());
        ProjectFixture f;
        QVERIFY(f.init());
        QVERIFY(FileDifference::collectScd(f.scd(), &parsed, &error));
        QVERIFY(!parsed.isEmpty());
        TableReport r;
        r.title = "报表";
        r.headers = { "输入" };
        r.rows = { { "=1+1" }, { "完整隐藏行" } };
        const auto path = f.source.filePath("literal.xlsx");
        QVERIFY(TableReportWriter::write(r, path).isEmpty());
        QXlsx::Document workbook(path);
        QVERIFY(workbook.load());
        QCOMPARE(workbook.read(4, 1).toString(), QString("=1+1"));
        QVERIFY(!workbook.cellAt(4, 1)->hasFormula());
        QCOMPARE(workbook.read(5, 1).toString(), QString("完整隐藏行"));
        QFile existing(path);
        QVERIFY(existing.open(QIODevice::ReadOnly));
        const auto bytes = existing.readAll();
        existing.close();
        QVERIFY(!TableReportWriter::write(r, path).isEmpty());
        QVERIFY(existing.open(QIODevice::ReadOnly));
        QCOMPARE(existing.readAll(), bytes);
        QVERIFY(!TableReportWriter::write(r, f.source.filePath("bad.pdf")).isEmpty());
        r.headers.clear();
        QVERIFY(!TableReportWriter::write(r, f.source.filePath("empty.xlsx")).isEmpty());
    }
    void versionReacceptanceImportKinds_data() {
        QTest::addColumn<int>("type");QTest::newRow("SCD")<<1;QTest::newRow("RCD")<<2;QTest::newRow("pointtable")<<4;
    }
    void versionReacceptanceImportKinds() {
        QFETCH(int,type);ProjectFixture f;QVERIFY(f.init());QVERIFY(f.importScd());
        BackendVerificationStore backend;backend.setDatabase(f.db);backend.createTables();
        auto p=EngineeringImportTask::prepare(f.directory.path(),f.rcd(),2);QVERIFY(p.isValid());QVERIFY(EngineeringImportTask::commit(p.prepared,{}, {0,0,0,0}).committed);
        MappingStore mappings;mappings.setDatabase(f.db);const auto points=mappings.loadPointMappings(1);QVERIFY(!points.isEmpty());
        PointAcceptanceMetadata metadata;metadata.acceptorName="operator";metadata.acceptanceTime="2026-10-09T10:00:00Z";
        QVERIFY(mappings.updateMappingTestResult(points.first().id,"PASS","1","1",0,"",metadata));
        p=EngineeringImportTask::prepare(f.directory.path(),type==1?f.scd():type==2?f.rcd():f.master(),type);QVERIFY(p.isValid());
        const auto result=EngineeringImportTask::commit(p.prepared,type==1?QVector<int>{0,1}:QVector<int>{},type==4?QVector<int>{0,0,0}:QVector<int>{0,0,0,0});
        QVERIFY2(result.committed,qPrintable(result.error));
        QCOMPARE(f.scalar("SELECT COUNT(*) FROM reacceptance_task WHERE status='PENDING'").toInt(),1);
        const auto report=PointMatchReportReader::read(f.directory.path());QVERIFY2(report.error.isEmpty(),qPrintable(report.error));
        QVERIFY(report.data.contextNotes.join("\n").contains("未完成 1 项"));
        QCOMPARE(f.scalar("SELECT COUNT(*) FROM point_acceptance_record WHERE status='PASS'").toInt(),1);
    }
    void versionReacceptanceLifecycle() {
        ProjectFixture f;QVERIFY(f.init());QVERIFY(f.importScd());
        PreAcceptanceStore manual;manual.setDatabase(f.db);QVERIFY(manual.createTables());
        const auto importRcd=[&]{
            auto p=EngineeringImportTask::prepare(f.directory.path(),f.rcd(),2);
            if(!p.isValid()){qWarning()<<p.error;return false;}
            const auto result=EngineeringImportTask::commit(p.prepared,{}, {0,0,0,0});
            if(!result.committed)qWarning()<<result.error;return result.committed;
        };
        QVERIFY(importRcd());
        MappingStore mappings;mappings.setDatabase(f.db);auto points=mappings.loadPointMappings(1);
        QVERIFY(!points.isEmpty());const auto point=points.first();
        PointAcceptanceMetadata metadata;metadata.acceptorName="operator";metadata.acceptanceTime="2026-10-09T10:00:00Z";
        QVERIFY(mappings.updateMappingTestResult(point.id,"PASS","1","1",0,"",metadata));
        const auto oldEvidence=f.scalar("SELECT MAX(id) FROM point_acceptance_record").toLongLong();
        const auto oldRun=manual.begin(beginRequest().run);QVERIFY(oldRun>0);
        auto confirmation=verdict();confirmation.sampleSequence=0;QVERIFY(manual.confirm(oldRun,confirmation));
        QVERIFY(importRcd());QString error;
        auto tasks=ReacceptanceStore::tasks(f.db,&error);QVERIFY2(error.isEmpty(),qPrintable(error));QCOMPARE(tasks.size(),2);
        for(const auto &v:tasks)QCOMPARE(v.toMap().value("status").toString(),QString("PENDING"));
        const int firstTask=tasks.first().toMap().value("id").toInt();
        QVERIFY(ReacceptanceStore::recordMapping(f.db,oldEvidence));
        QCOMPARE(f.scalar("SELECT status FROM reacceptance_task WHERE source='mapping'").toString(),QString("PENDING"));
        // Old batch confirmations cannot discharge a task created for a newer file basis.
        QVERIFY(manual.confirm(oldRun,confirmation));
        QCOMPARE(f.scalar("SELECT status FROM reacceptance_task WHERE source='manual'").toString(),QString("PENDING"));
        const auto newRun=manual.begin(beginRequest().run);QVERIFY(newRun>oldRun);
        confirmation.status="FAIL";QVERIFY(manual.confirm(newRun,confirmation));
        QCOMPARE(f.scalar("SELECT status FROM reacceptance_task WHERE source='manual'").toString(),QString("FAIL"));
        confirmation.status="PASS";QVERIFY(manual.confirm(newRun,confirmation));
        QCOMPARE(f.scalar("SELECT status FROM reacceptance_task WHERE source='manual'").toString(),QString("PASS"));
        points=mappings.loadPointMappings(1);int newId=0;
        for(const auto &p:points)if(p.rcdPointType==point.rcdPointType && p.rcdPointNo==point.rcdPointNo)newId=p.id;
        QVERIFY(newId>0);QVERIFY(mappings.updateMappingTestResult(newId,"FAIL","1","0",1,"mismatch",metadata));
        QCOMPARE(f.scalar("SELECT status FROM reacceptance_task WHERE source='mapping'").toString(),QString("FAIL"));
        QVERIFY(mappings.updateMappingTestResult(newId,"PASS","1","1",0,"",metadata));
        QCOMPARE(f.scalar("SELECT status FROM reacceptance_task WHERE source='mapping'").toString(),QString("PASS"));
        QVERIFY(f.scalar("SELECT evidence_id FROM reacceptance_task WHERE source='mapping'").toInt()>0);
        const auto notes=ReacceptanceStore::reportNotes(f.db,&error).join("\n");QVERIFY(notes.contains("未完成 0 项"));
        // New versions start a new task even when a previous version passed; unfinished tasks carry forward.
        QVERIFY(importRcd());QVERIFY(importRcd());
        QCOMPARE(f.scalar("SELECT COUNT(*) FROM reacceptance_task WHERE status='PENDING'").toInt(),2);
        QCOMPARE(f.scalar("SELECT COUNT(*) FROM reacceptance_task WHERE status='SUPERSEDED'").toInt(),2);
        QVERIFY(f.scalar(QString("SELECT COUNT(*) FROM reacceptance_task WHERE id=%1").arg(firstTask)).toInt()==1);
        const auto beforeFiles=f.scalar("SELECT COUNT(*) FROM project_file").toInt(),beforeTasks=f.scalar("SELECT COUNT(*) FROM reacceptance_task").toInt();
        QSqlQuery q(f.db);QVERIFY(q.exec("CREATE TRIGGER fail_retest BEFORE INSERT ON reacceptance_task BEGIN SELECT RAISE(ABORT,'injected'); END"));
        QVERIFY(!importRcd());QCOMPARE(f.scalar("SELECT COUNT(*) FROM project_file").toInt(),beforeFiles);QCOMPARE(f.scalar("SELECT COUNT(*) FROM reacceptance_task").toInt(),beforeTasks);
        QVERIFY(q.exec("DROP TRIGGER fail_retest"));
        QVERIFY(!q.exec("UPDATE reacceptance_task SET basis='[]'"));QVERIFY(!q.exec("DELETE FROM reacceptance_task"));
        // The persisted ledger is available after reopening, without performing a comparison again.
        ImportPageState imports;imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        QTRY_VERIFY(imports.hasProject());QTRY_VERIFY(!imports.busy());
        auto *comparison=qobject_cast<FileComparisonState*>(imports.fileComparison());QTRY_VERIFY(!comparison->busy());comparison->reload();QTRY_VERIFY(!comparison->busy());
        QVERIFY(!comparison->retestTasks().isEmpty());QVERIFY(comparison->canExport());
        const auto path=f.source.filePath("retests.xlsx");comparison->exportReport(QUrl::fromLocalFile(path));QTRY_VERIFY(!comparison->busy());
        QVERIFY2(PointMatchReportExport::verify(path,imports.accounts()->configPath()).isEmpty(),qPrintable(comparison->message()));
    }
    void staticRecordSealing() {
        ProjectFixture f;QVERIFY(f.init());
        const auto config=f.source.filePath("audit.db");
        TableReport report;report.title="静态校验";report.headers={"结论"};report.rows={{"PASS"}};
        const auto path=f.source.filePath("sealed.xlsx");
        auto error=StaticReportExport::write(report,path,config);QVERIFY2(error.isEmpty(),qPrintable(error));
        QVERIFY(PointMatchReportExport::verify(path,config).isEmpty());
        QVERIFY(!(QFile::permissions(path)&QFile::WriteOwner));
        QVERIFY(!(QFile::permissions(path+".sha256.json")&QFile::WriteOwner));
        QVERIFY(!StaticReportExport::write(report,path,config).isEmpty());
        // A stranded manifest must not be overwritten or paired with a different report.
        const auto occupied=f.source.filePath("occupied.xlsx");
        QFile manifest(occupied+".sha256.json");QVERIFY(manifest.open(QIODevice::WriteOnly));manifest.write("existing");manifest.close();
        QVERIFY(!StaticReportExport::write(report,occupied,config).isEmpty());QVERIFY(!QFileInfo::exists(occupied));
        // Audit failure withdraws both newly published files.
        const auto failed=f.source.filePath("failed.xlsx");
        QVERIFY(!StaticReportExport::write(report,failed,f.source.path()).isEmpty());
        QVERIFY(!QFileInfo::exists(failed));QVERIFY(!QFileInfo::exists(failed+".sha256.json"));
        TableReport empty;QVERIFY(!StaticReportExport::write(empty,failed,config).isEmpty());QVERIFY(!QFileInfo::exists(failed));
        QVERIFY(QFile::setPermissions(path,QFile::ReadOwner|QFile::WriteOwner));
        QFile changed(path);QVERIFY(changed.open(QIODevice::Append));changed.write("tamper");changed.close();
        QVERIFY(!PointMatchReportExport::verify(path,config).isEmpty());
        // Replacing the digest does not replace the independently stored audit evidence.
        QVERIFY(QFile::setPermissions(path+".sha256.json",QFile::ReadOwner|QFile::WriteOwner));
        QVERIFY(ReportIntegrity::seal(path,"forged","operator","now"));
        QVERIFY(ReportIntegrity::verify(path));QVERIFY(!PointMatchReportExport::verify(path,config).isEmpty());
    }
    void qmlPreAcceptanceConnectionPersistenceAndCloseGuard()
    {
        ProjectFixture f;
        QVERIFY(prepare(f));
        AcceptanceTransport transport;
        ImportPageState imports(nullptr, nullptr, nullptr, &transport);
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        auto* state = qobject_cast<PreAcceptanceState*>(imports.preAcceptance());
        QVERIFY(state);
        QTRY_VERIFY(state->canStart());
        QAbstractItemModelTester tester(
            state->table(), QAbstractItemModelTester::FailureReportingMode::QtTest);
        emit transport.yxReceived(7, true, 0, { });
        QCOMPARE(f.scalar("SELECT COUNT(*) FROM master_simulation_event").toInt(), 0);
        state->start();
        QTRY_VERIFY(state->active());
        QVERIFY(imports.pointMatchBusy());
        imports.closeProject();
        QVERIFY(imports.hasProject());
        state->select(0);
        state->confirm("PASS", "现场核对");
        QVERIFY(state->message().contains("有效接收"));
        emit transport.yxReceived(7, true, 0x80, { });
        state->confirm("PASS", "现场核对");
        QVERIFY(state->message().contains("有效接收"));
        emit transport.yxReceived(7, true, 0, { });
        QTRY_VERIFY(state->canConfirm());
        state->confirm("PASS", "现场核对");
        QTRY_COMPARE(f.scalar("SELECT COUNT(*) FROM master_simulation_confirmation").toInt(), 1);
        emit transport.yxReceived(99, true, 0, { });
        transport.connected = false;
        emit transport.channelStateChanged();
        QTRY_VERIFY(!state->active());
        QCOMPARE(f.scalar("SELECT state FROM master_simulation_run").toString(), QString("INTERRUPTED"));
        const auto report = PointMatchReportReader::read(f.directory.path());
        QVERIFY2(report.error.isEmpty(), qPrintable(report.error));
        QCOMPARE(report.data.pass, 1);
        QCOMPARE(report.data.auditRows.size(), 4);
    }
    void qmlPersistenceFailureRetainsRecordsAndRetry()
    {
        ProjectFixture f;
        QVERIFY(prepare(f));
        AcceptanceTransport transport;
        ImportPageState imports(nullptr, nullptr, nullptr, &transport);
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        auto* state = qobject_cast<PreAcceptanceState*>(imports.preAcceptance());
        QTRY_VERIFY(state->canStart());
        state->start();
        QTRY_VERIFY(state->active());
        QSqlQuery q(f.db);
        QVERIFY(q.exec("CREATE TRIGGER fail_event BEFORE INSERT ON master_simulation_event BEGIN SELECT "
                       "RAISE(ABORT,'injected'); END"));
        emit transport.yxReceived(7, true, 0, { });
        QTRY_VERIFY(state->persistenceFailed());
        QVERIFY(state->active());
        QVERIFY(!state->canConfirm());
        QVERIFY(q.exec("DROP TRIGGER fail_event"));
        state->retrySave();
        QTRY_VERIFY(!state->active());
        QCOMPARE(f.scalar("SELECT COUNT(*) FROM master_simulation_event WHERE kind='RECEIVE'").toInt(), 1);
        QCOMPARE(f.scalar("SELECT COUNT(*) FROM master_simulation_event WHERE kind='LIFECYCLE' AND value='INTERRUPTED'").toInt(), 1);
        QCOMPARE(f.scalar("SELECT state FROM master_simulation_run").toString(), QString("INTERRUPTED"));
    }
    void qmlManualCompletionAndValidationExport()
    {
#ifdef Q_OS_LINUX
        QTemporaryDir configDirectory;QVERIFY(configDirectory.isValid());
        const bool hadConfig=qEnvironmentVariableIsSet("XDG_CONFIG_HOME");
        const auto oldConfig=qgetenv("XDG_CONFIG_HOME");
        qputenv("XDG_CONFIG_HOME",configDirectory.path().toUtf8());QStandardPaths::setTestModeEnabled(false);
        const auto restoreConfig=qScopeGuard([&]{QStandardPaths::setTestModeEnabled(true);
            if(hadConfig)qputenv("XDG_CONFIG_HOME",oldConfig);else qunsetenv("XDG_CONFIG_HOME");});
#endif
        ProjectFixture f;
        QVERIFY(prepare(f, true));
        AcceptanceTransport transport;
        ImportPageState imports(nullptr, nullptr, nullptr, &transport);
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        auto* state = qobject_cast<PreAcceptanceState*>(imports.preAcceptance());
        auto* validation = qobject_cast<ValidationPageState*>(imports.validation());
        QTRY_VERIFY(state->canStart());
        QTRY_VERIFY(validation->canStart());
        validation->start();
        QTRY_VERIFY(!validation->running());
        QVERIFY(validation->completed());
        validation->setTab(2);
        validation->setSearch("no rows");
        QVERIFY(validation->rows().isEmpty());
        const auto exportPath = f.source.filePath("coherence.xlsx");
        validation->exportReport(1, QUrl::fromLocalFile(exportPath));
        QTRY_VERIFY(!validation->exporting());
        QXlsx::Document workbook(exportPath);
        QVERIFY(workbook.load());
        QCOMPARE(workbook.dimension().lastRow(), 14);
        QCOMPARE(workbook.read(11, 9).toString(), QString("一致"));
        QVERIFY(PointMatchReportExport::verify(exportPath,imports.accounts()->configPath()).isEmpty());
        QTRY_VERIFY(state->canStart());
        state->start();
        QTRY_VERIFY(state->active());
        emit transport.yxReceived(7, true, 0, { });
        emit transport.ycReceived(0x4007, 2.5f, 0, { });
        state->commandObserved(3, 7, "1", true, "肯定执行确认");
        state->commandObserved(4, 7, "2", false, "执行失败");
        for (int row = 0; row < 4; ++row)
        {
            state->select(row);
            QTRY_VERIFY(state->canConfirm());
            state->confirm(row == 3 ? "FAIL" : "PASS", "现场核对");
            if (row < 3)
                QTRY_VERIFY(state->canConfirm());
        }
        state->finish();
        QTRY_VERIFY(!state->active());
        const auto report = PointMatchReportReader::read(f.directory.path());
        QVERIFY(report.error.isEmpty());
        QCOMPARE(report.data.runState, QString("COMPLETED"));
        QCOMPARE(report.data.pass, 3);
        QCOMPARE(report.data.fail, 1);
        QCOMPARE(report.data.rows[1].converted, QString("5"));
        QVERIFY(report.data.contextNotes.join("\n").contains("静态校验"));
        WorkflowState workflow;
        QQmlApplicationEngine engine;
        engine.setInitialProperties({{"workflow",QVariant::fromValue(&workflow)}, {"imports",QVariant::fromValue(&imports)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto* window=qobject_cast<QQuickWindow*>(engine.rootObjects().first()); QVERIFY(window);
        auto* reportState=qobject_cast<ReportPageState*>(imports.report()); QVERIFY(reportState);
        QTRY_VERIFY(workflow.canEnter(4)); workflow.setCurrentPage(4);
        QTRY_VERIFY(!reportState->busy() && reportState->canExport());
        auto* scope=findVisualItem(window->contentItem(),"cmb_report_export_scope"); QVERIFY(scope);
        QVERIFY(scope->isVisible()); QVERIFY(scope->setProperty("currentIndex",2));
        auto* dialog=window->findChild<QObject*>("dlg_report_excel"); QVERIFY(dialog);
        const auto scopedPath=f.source.filePath("analog-only.xlsx");
        QVERIFY(dialog->setProperty("selectedFile",QUrl::fromLocalFile(scopedPath)));
        QVERIFY(QMetaObject::invokeMethod(dialog,"accepted"));
        QTRY_VERIFY(!reportState->busy()); QVERIFY2(QFileInfo::exists(scopedPath),qPrintable(reportState->message()));
        QXlsx::Document scoped(scopedPath); QVERIFY(scoped.load());
        QVERIFY(scoped.selectSheet("遥测验收报告")); QVERIFY(!scoped.selectSheet("遥信验收报告"));
    }
    void mappingPageRefreshAndFailedEditPreservation()
    {
        ProjectFixture f;
        QVERIFY(prepare(f, true));
        ImportPageState imports;
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        auto* mapping = qobject_cast<MappingPageState*>(imports.mappings());
        auto* validation = qobject_cast<ValidationPageState*>(imports.validation());
        QTRY_VERIFY(mapping->editable());
        QTRY_VERIFY(validation->canStart());
        validation->start();
        QTRY_VERIFY(!validation->running());
        QVERIFY(validation->completed());
        mapping->save(1, 0, 1, "人工维护");
        QTRY_VERIFY(!mapping->busy());
        QVERIFY(!validation->completed());
        QCOMPARE(mapping->table()->rowCount(), 1);
        mapping->select(0);
        QCOMPARE(mapping->selection().value("notes").toString(), QString("人工维护"));
        mapping->save(1, 0, 2, "错误类型");
        QTRY_VERIFY(!mapping->busy());
        QCOMPARE(mapping->selection().value("masterId").toInt(), 1);
        QVERIFY(mapping->message().contains("类型"));
        QCOMPARE(f.scalar("SELECT master_point_id FROM point_mapping").toInt(), 1);
        mapping->confirm(true);
        QTRY_VERIFY(!mapping->busy());
        QCOMPARE(f.scalar("SELECT manual_confirmed FROM point_mapping").toInt(), 1);
        mapping->select(0);
        mapping->confirm(false);
        QTRY_VERIFY(!mapping->busy());
        QCOMPARE(f.scalar("SELECT manual_confirmed FROM point_mapping").toInt(), 0);
    }
    void embeddedPanelsAndNarrowWindow()
    {
        ProjectFixture f;
        QVERIFY(prepare(f, true));
        AcceptanceTransport transport;
        WorkflowState workflow;
        ImportPageState imports(nullptr, nullptr, nullptr, &transport);
        QQmlApplicationEngine engine;
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.setInitialProperties(
            { { "workflow", QVariant::fromValue(&workflow) }, { "imports", QVariant::fromValue(&imports) } });
        engine.load(QUrl("qrc:/qml/workflowshell.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto* root = engine.rootObjects().first();
        auto* window = qobject_cast<QQuickWindow*>(root);
        QVERIFY(window);
        const auto clickControl = [&](QQuickItem* item) {
            if (!item)
                return false;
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
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        QTRY_VERIFY(imports.hasProject());
        QTRY_VERIFY(!imports.busy());
        QTRY_VERIFY(workflow.canEnter(3));
        window->resize(1280, 760);
        workflow.setCurrentPage(3);
        QVERIFY(!root->findChild<QObject*>("btn_master_import"));
        QVERIFY(!root->findChild<QObject*>("btn_master_project_points"));
        auto* settings = root->findChild<QQuickItem*>("btn_preacceptance_settings");
        QVERIFY(clickControl(settings));
        QTRY_VERIFY(settings->property("checked").toBool());
        auto* importButton = root->findChild<QQuickItem*>("btn_master_data_import");
        QVERIFY(clickControl(importButton));
        QCOMPARE(workflow.currentPage(), 0);
        workflow.setCurrentPage(3);
        auto* tab = root->findChild<QQuickItem*>("btn_master_preacceptance");
        QVERIFY(clickControl(tab));
        QTRY_VERIFY(!settings->property("checked").toBool());
        auto* start = root->findChild<QQuickItem*>("btn_preacceptance_start");
        QVERIFY(start);
        QTRY_VERIFY(start->isVisible());
        window->resize(1280, 760);
        QTest::qWait(50);
        auto* acceptancePanel = start->parentItem()->parentItem();
        auto* header = acceptancePanel->findChild<QQuickItem*>("header_mode_points");
        auto* table = acceptancePanel->findChild<QQuickItem*>("tbv_mode_points");
        auto* columnMenu = acceptancePanel->findChild<QObject*>("menu_mode_columns");
        QVERIFY(header && table && columnMenu);
        QTRY_COMPARE(table->property("columns").toInt(), 13);
        auto* valueTable = table->parentItem();
        while (valueTable && !valueTable->property("visibleColumnCount").isValid())
            valueTable = valueTable->parentItem();
        QVERIFY(valueTable);
        auto* acceptance = qobject_cast<PreAcceptanceState*>(imports.preAcceptance());
        QVERIFY(acceptance);
        auto* type = acceptancePanel->findChild<QQuickItem*>("tab_preacceptance_type");
        auto* search = acceptancePanel->findChild<QQuickItem*>("le_preacceptance_search");
        QVERIFY(type && search);
        QCOMPARE(type->property("count").toInt(), 4);
        QCOMPARE(type->property("currentIndex").toInt(), 0);
        QTRY_COMPARE(acceptance->table()->rowCount(), 1);
        QCOMPARE(acceptance->table()->data(acceptance->table()->index(0, 0)).toString(), QString("遥信"));
        const auto basisCounts = acceptance->counts();
        for (const auto& pointType : QVector<QPair<int, QString>>{{2, "遥控"}, {3, "遥调"}})
        {
            auto* segment = findVisualItem(type, "tab_preacceptance_type_" + QString::number(pointType.first));
            QVERIFY(clickControl(segment));
            QTRY_COMPARE(type->property("currentIndex").toInt(), pointType.first);
            QTRY_COMPARE(acceptance->table()->rowCount(), 1);
            QCOMPARE(acceptance->table()->data(acceptance->table()->index(0, 0)).toString(), pointType.second);
            QCOMPARE(acceptance->counts(), basisCounts);
        }
        QTRY_VERIFY(findVisualItem(type, "tab_preacceptance_type_1"));
        auto* yc = findVisualItem(type, "tab_preacceptance_type_1");
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
            yc->mapToScene(QPointF(yc->width() / 2, yc->height() / 2)).toPoint());
        QTRY_COMPARE(type->property("currentIndex").toInt(), 1);
        QTRY_COMPARE(acceptance->table()->rowCount(), 1);
        QCOMPARE(acceptance->table()->data(acceptance->table()->index(0, 0)).toString(), QString("遥测"));
        search->setProperty("text", "no matching point");
        QVERIFY(QMetaObject::invokeMethod(search, "textEdited"));
        QCOMPARE(acceptance->table()->rowCount(), 0);
        for (int index : {2, 3, 1})
        {
            auto* segment = findVisualItem(type, "tab_preacceptance_type_" + QString::number(index));
            QVERIFY(clickControl(segment));
            QTRY_COMPARE(type->property("currentIndex").toInt(), index);
            QCOMPARE(acceptance->table()->rowCount(), 0);
            QCOMPARE(acceptance->counts(), basisCounts);
            QCOMPARE(search->property("text").toString(), QString("no matching point"));
        }
        QTRY_VERIFY(findVisualItem(type, "tab_preacceptance_type_0"));
        auto* yx = findVisualItem(type, "tab_preacceptance_type_0");
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
            yx->mapToScene(QPointF(yx->width() / 2, yx->height() / 2)).toPoint());
        QTRY_COMPARE(type->property("currentIndex").toInt(), 0);
        QCOMPARE(acceptance->table()->rowCount(), 0);
        search->setProperty("text", "");
        QVERIFY(QMetaObject::invokeMethod(search, "textEdited"));
        QCOMPARE(acceptance->table()->rowCount(), 1);
        acceptance->reload();
        QTRY_VERIFY(!acceptance->busy());
        QTRY_COMPARE(acceptance->table()->rowCount(), 1);
        QCOMPARE(acceptance->table()->data(acceptance->table()->index(0, 0)).toString(), QString("遥信"));
        workflow.setCurrentPage(3);
        QTRY_VERIFY(start->isVisible() && type->isVisible() && header->isVisible());
        const auto openColumnsMenu = [&] {
            QTest::mouseClick(window, Qt::RightButton, Qt::NoModifier,
                header->mapToScene(QPointF(20, header->height() / 2)).toPoint());
        };
        const auto clickMenuItem = [&](QQuickItem* item) {
            if (!item)
                return false;
            // Opening a popup precedes delegate polish and reparenting into its list.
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
        openColumnsMenu();
        QTRY_VERIFY(columnMenu->property("opened").toBool());
        for (int column = 0; column < 13; ++column)
        {
            auto* item = acceptancePanel->findChild<QObject*>("menu_mode_column_" + QString::number(column));
            QVERIFY(item);
            QCOMPARE(item->property("text").toString(),
                acceptance->table()->headerData(column, Qt::Horizontal, Qt::DisplayRole).toString());
            QVERIFY(item->property("checked").toBool());
        }
        auto* firstColumn = acceptancePanel->findChild<QQuickItem*>("menu_mode_column_0");
        QVERIFY(clickMenuItem(firstColumn));
        QTRY_VERIFY(!columnMenu->property("visible").toBool());
        QTRY_COMPARE(valueTable->property("visibleColumnCount").toInt(), 12);
        QVERIFY(!firstColumn->property("checked").toBool());
        QCOMPARE(acceptance->table()->columnCount(), 13);
        openColumnsMenu();
        QTRY_VERIFY(columnMenu->property("opened").toBool());
        auto* menuList = columnMenu->property("contentItem").value<QQuickItem*>();
        auto* allColumns = acceptancePanel->findChild<QQuickItem*>("menu_mode_columns_all");
        QVERIFY(menuList && allColumns);
        QVERIFY(QMetaObject::invokeMethod(menuList, "positionViewAtIndex",
            Q_ARG(int, columnMenu->property("count").toInt() - 1), Q_ARG(int, 4))); // ListView.Contain
        QTRY_VERIFY(menuList->contains(menuList->mapFromItem(allColumns,
            QPointF(allColumns->width() / 2, allColumns->height() / 2))));
        QVERIFY(clickMenuItem(allColumns));
        QTRY_VERIFY(!columnMenu->property("visible").toBool());
        QTRY_COMPARE(valueTable->property("visibleColumnCount").toInt(), 13);
        QVERIFY(firstColumn->property("checked").toBool());
        const auto capture = qEnvironmentVariable("PMG_QML_ENGINEERING_CAPTURE");
        for (int width : { 1280, 820 })
        {
            window->resize(width, 760);
            workflow.setCurrentPage(3);
            QTest::qWait(50);
            QVERIFY(start->isVisible());
            if (!capture.isEmpty())
                QVERIFY(window->grabWindow().save(capture + QString("-pre-%1.png").arg(width)));
            workflow.setCurrentPage(1);
            QTest::qWait(30);
            for (const auto& pair :
                QVector<QPair<QString, QString>> { { "btn_mapping_maintenance", "dlg_mapping_maintenance" },
                    { "btn_file_comparison", "dlg_file_comparison" } })
            {
                auto* button = root->findChild<QObject*>(pair.first);
                auto* dialog = root->findChild<QObject*>(pair.second);
                QVERIFY(button);
                QVERIFY(dialog);
                QVERIFY(QMetaObject::invokeMethod(button, "clicked"));
                QTRY_VERIFY(dialog->property("visible").toBool());
                QTest::qWait(50);
                auto* comparisonWindow = qobject_cast<QQuickWindow*>(dialog);
                QVERIFY(comparisonWindow);
                QCOMPARE(comparisonWindow->transientParent(), window);
                if (!capture.isEmpty())
                    QVERIFY((comparisonWindow ? comparisonWindow : window)->grabWindow().save(
                        capture + QString("-%1-%2.png").arg(pair.second).arg(width)));
                QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
            }
        }
        QCOMPARE(warnings.size(),0);
    }
    void fileComparisonRejectsInvalidRequest_data()
    {
        QTest::addColumn<int>("type");
        QTest::addColumn<QString>("oldPath");
        QTest::addColumn<QString>("newPath");
        QTest::newRow("empty-old") << 1 << QString() << QString("valid");
        QTest::newRow("empty-new") << 1 << QString("valid") << QString();
        QTest::newRow("empty-both") << 1 << QString() << QString();
        QTest::newRow("invalid-type") << 0 << QString("valid") << QString("valid");
    }
    void fileComparisonRejectsInvalidRequest()
    {
        QFETCH(int, type);
        QFETCH(QString, oldPath);
        QFETCH(QString, newPath);
        ProjectFixture f;
        QVERIFY(f.init());
        QVERIFY(f.importScd());
        ImportPageState imports;
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        QTRY_VERIFY(imports.hasProject() && !imports.busy());
        auto* state = qobject_cast<FileComparisonState*>(imports.fileComparison());
        QTRY_VERIFY(!state->busy());
        const auto a = f.scd();
        QFile file(a);
        QVERIFY(file.open(QIODevice::ReadOnly));
        auto contents = file.readAll();
        contents.replace("IED1", "Changed");
        const auto b = f.write("changed.scd", contents);
        state->comparePaths(1, a, b);
        QTRY_VERIFY(!state->busy());
        QVERIFY(state->canExport());
        QVERIFY(state->table()->rowCount() > 0);
        state->showDetails(0);
        QVERIFY(!state->detail().isEmpty());
        state->comparePaths(type, oldPath.isEmpty() ? oldPath : a, newPath.isEmpty() ? newPath : b);
        QTRY_VERIFY(!state->busy());
        QVERIFY(!state->canExport());
        QCOMPARE(state->table()->rowCount(), 0);
        QVERIFY(state->detail().isEmpty());
        QVERIFY(state->reacceptance().isEmpty());
        QVERIFY(!state->message().isEmpty());
        state->comparePaths(1, a, b);
        QTRY_VERIFY(!state->busy());
        QVERIFY(state->canExport());
    }
    void rcdComparisonPreservesAnalogPrecision_data()
    {
        QTest::addColumn<QByteArray>("oldValues");
        QTest::addColumn<QByteArray>("newValues");
        QTest::addColumn<QStringList>("fields");
        QTest::newRow("factor") << QByteArray("1.000001 0") << QByteArray("1.000002 0") << QStringList{"系数"};
        QTest::newRow("offset") << QByteArray("1 1000001") << QByteArray("1 1000002") << QStringList{"基准值"};
        QTest::newRow("negative") << QByteArray("-1.000001 -1.000001") << QByteArray("-1.000002 -1.000002") << QStringList{"基准值", "系数"};
        QTest::newRow("zero") << QByteArray("0 0") << QByteArray("0 0") << QStringList{};
        QTest::newRow("equivalent") << QByteArray("1.000001 1.0") << QByteArray("1.0000010 1") << QStringList{};
    }
    void rcdComparisonPreservesAnalogPrecision()
    {
        QFETCH(QByteArray, oldValues);
        QFETCH(QByteArray, newValues);
        QFETCH(QStringList, fields);
        ProjectFixture f;
        QFile file(f.rcd());
        QVERIFY(file.open(QIODevice::ReadOnly));
        const auto contents = file.readAll();
        auto oldContents = contents, newContents = contents;
        oldContents.replace("true 1 0 0 NULL", "true " + oldValues + " 0 NULL");
        newContents.replace("true 1 0 0 NULL", "true " + newValues + " 0 NULL");
        FileDifference::RecordMap oldRecords, newRecords;
        QString error;
        QVERIFY2(FileDifference::collectRcd(f.write("old.rcd", oldContents), &oldRecords, &error), qPrintable(error));
        QVERIFY2(FileDifference::collectRcd(f.write("new.rcd", newContents), &newRecords, &error), qPrintable(error));
        QVector<FileDifferenceRow> differences;
        FileDifference::computeDiff(oldRecords, newRecords, &differences);
        QStringList actual;
        for (const auto& difference : differences)
        {
            QCOMPARE(difference.key, QString("YC#20"));
            actual.append(difference.field);
        }
        QCOMPARE(actual, fields);
    }
    void fileComparisonRefreshPreservesSnapshot()
    {
        ProjectFixture f;
        QVERIFY(f.init());
        QVERIFY(f.importScd());
        const auto importRcd = [&] {
            const auto prepared = EngineeringImportTask::prepare(f.directory.path(), f.rcd(), 2);
            return prepared.isValid() && EngineeringImportTask::commit(prepared.prepared, {}, {0,0,0,0}).committed;
        };
        QVERIFY(importRcd());
        QSqlQuery query(f.db);
        QVERIFY(query.exec("UPDATE point_mapping SET check_status='PASS' WHERE rcd_point_id IS NOT NULL"));
        QVERIFY(importRcd());
        QVERIFY(query.exec("UPDATE point_mapping SET check_status='PASS' WHERE rcd_point_id IS NOT NULL"));
        ImportPageState imports;
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        QTRY_VERIFY(imports.hasProject() && !imports.busy());
        auto* state = qobject_cast<FileComparisonState*>(imports.fileComparison());
        QTRY_VERIFY(!state->busy());
        QVERIFY(!state->retestTasks().isEmpty());
        const auto a = f.scd();
        QFile file(a);
        QVERIFY(file.open(QIODevice::ReadOnly));
        auto contents = file.readAll();
        file.close();
        contents.replace("IED1", "Changed");
        const auto b = f.write("changed.scd", contents);
        state->comparePaths(1, a, b);
        QTRY_VERIFY(!state->busy());
        QVERIFY(state->canExport());
        const int count = state->table()->rowCount();
        QVERIFY(count > 0);
        state->showDetails(0);
        const auto detail = state->detail();
        const auto candidates = state->reacceptance();
        QVERIFY(!detail.isEmpty());
        QVERIFY(!candidates.isEmpty());
        state->filter("no matching difference");
        QVERIFY(query.exec("UPDATE reacceptance_task SET status='FAIL' WHERE status='PENDING'"));
        // Refresh must not parse the source files again or discard the frozen comparison.
        QVERIFY(QFile::remove(a));
        QVERIFY(QFile::remove(b));
        state->reload();
        QTRY_VERIFY(!state->busy());
        QVERIFY(state->canExport());
        QCOMPARE(state->detail(), detail);
        QCOMPARE(state->reacceptance(), candidates);
        QCOMPARE(state->table()->rowCount(), 0);
        for (const auto& task : state->retestTasks())
            QCOMPARE(task.toMap().value("status").toString(), QString("FAIL"));
        QVERIFY(!state->retestTasks().isEmpty());
        state->filter("");
        QCOMPARE(state->table()->rowCount(), count);
        const auto report = f.source.filePath("refreshed-differences.xlsx");
        state->exportReport(QUrl::fromLocalFile(report));
        QTRY_VERIFY(!state->busy());
        QVERIFY2(QFileInfo::exists(report), qPrintable(state->message()));
        QVERIFY(PointMatchReportExport::verify(report, imports.accounts()->configPath()).isEmpty());
        QXlsx::Document book(report);
        QVERIFY(book.load());
        QCOMPARE(book.dimension().lastRow(), count + candidates.size() + state->retestTasks().size() + 10);
        QVERIFY(query.exec("ALTER TABLE reacceptance_task RENAME TO unavailable_tasks"));
        state->reload();
        QTRY_VERIFY(!state->busy());
        QVERIFY(!state->message().isEmpty());
        QCOMPARE(state->table()->rowCount(), count);
        QCOMPARE(state->detail(), detail);
        QVERIFY(state->retestTasks().isEmpty());
        imports.closeProject();
        QTRY_VERIFY(!imports.hasProject());
        QVERIFY(!state->canExport());
        QCOMPARE(state->table()->rowCount(), 0);
    }
    void mappingWindowControlsAndLifetime()
    {
        ProjectFixture f;
        QVERIFY(prepare(f, true));
        MappingMaintenanceWrite request;
        request.rcdId = 1; request.masterId = 1; request.notes = "原备注";
        QVERIFY(MappingMaintenance::write(f.directory.path(), request).isEmpty());
        WorkflowState workflow;
        ImportPageState imports;
        QQmlApplicationEngine engine;
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.setInitialProperties({{"workflow", QVariant::fromValue(&workflow)}, {"imports", QVariant::fromValue(&imports)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto* owner = qobject_cast<QQuickWindow*>(engine.rootObjects().first()); QVERIFY(owner);
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        QTRY_VERIFY(imports.hasProject() && !imports.busy());
        workflow.setCurrentPage(1);
        auto* button = owner->findChild<QObject*>("btn_mapping_maintenance");
        auto* window = owner->findChild<QQuickWindow*>("dlg_mapping_maintenance");
        QVERIFY(button && window);
        QVERIFY(QMetaObject::invokeMethod(button, "clicked"));
        QTRY_VERIFY(window->isVisible());
        QCOMPARE(window->transientParent(), owner);
        QCOMPARE(window->modality(), Qt::NonModal);
        QVERIFY(window->findChild<QObject*>("area_window_drag"));
        auto* maximize = findVisualItem(window->contentItem(), "btn_window_maximize");
        auto* minimize = findVisualItem(window->contentItem(), "btn_window_minimize");
        auto* close = findVisualItem(window->contentItem(), "btn_window_close");
        QVERIFY(maximize && minimize && close);
        auto* mapping = qobject_cast<MappingPageState*>(imports.mappings()); QVERIFY(mapping);
        QTRY_VERIFY(mapping->editable());
        QVERIFY(mapping->table()->rowCount() > 0);
        mapping->select(0);
        auto* notes = window->findChild<QObject*>("le_mapping_notes"); QVERIFY(notes);
        QVERIFY(notes->setProperty("text", "未保存的备注"));
        QVERIFY(QMetaObject::invokeMethod(button, "clicked"));
        QCOMPARE(notes->property("text").toString(), QString("未保存的备注"));
        QVERIFY(QMetaObject::invokeMethod(maximize, "clicked"));
        QTRY_COMPARE(window->visibility(), QWindow::Maximized);
        QVERIFY(QMetaObject::invokeMethod(maximize, "clicked"));
        QTRY_COMPARE(window->visibility(), QWindow::Windowed);
        QVERIFY(QMetaObject::invokeMethod(minimize, "clicked"));
        QTRY_COMPARE(window->visibility(), QWindow::Minimized);
        QVERIFY(QMetaObject::invokeMethod(button, "clicked"));
        QTRY_COMPARE(window->visibility(), QWindow::Windowed);
        QCOMPARE(notes->property("text").toString(), QString("未保存的备注"));
        auto* reset = window->findChild<QObject*>("btn_mapping_reset"); QVERIFY(reset);
        QVERIFY(QMetaObject::invokeMethod(reset, "clicked"));
        auto* confirmation = window->findChild<QObject*>("dlg_mapping_reset"); QVERIFY(confirmation);
        QTRY_VERIFY(confirmation->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(close, "clicked"));
        QTRY_VERIFY(!window->isVisible());
        QVERIFY(!confirmation->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(button, "clicked"));
        QTRY_VERIFY(window->isVisible());
        QTRY_VERIFY(!mapping->busy());
        ProjectFixture other;
        QVERIFY(prepare(other, true));
        imports.openProject(QUrl::fromLocalFile(other.directory.path()));
        QTRY_COMPARE(imports.projectDirectory(), other.directory.path());
        QTRY_VERIFY(!window->isVisible());
        QTRY_VERIFY(!imports.busy());
        QVERIFY(QMetaObject::invokeMethod(button, "clicked"));
        QTRY_VERIFY(window->isVisible());
        QTRY_VERIFY(!mapping->busy());
        imports.closeProject();
        QTRY_VERIFY(!imports.hasProject());
        QTRY_VERIFY(!window->isVisible());
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        QTRY_VERIFY(imports.hasProject() && !imports.busy());
        QVERIFY(QMetaObject::invokeMethod(button, "clicked"));
        QTRY_VERIFY(window->isVisible());
        QTRY_VERIFY(!owner->property("shutdownBlocked").toBool());
        QVERIFY(owner->close());
        QTRY_VERIFY(!window->isVisible());
        QCOMPARE(warnings.size(), 0);
    }
    void fileComparisonWindowControlsAndLifetime()
    {
        ProjectFixture f;
        QVERIFY(prepare(f, true));
        WorkflowState workflow;
        ImportPageState imports;
        QQmlApplicationEngine engine;
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.setInitialProperties({{"workflow", QVariant::fromValue(&workflow)}, {"imports", QVariant::fromValue(&imports)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto* mainWindow = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(mainWindow);
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        QTRY_VERIFY(imports.hasProject() && !imports.busy());
        workflow.setCurrentPage(1);
        auto* button = mainWindow->findChild<QObject*>("btn_file_comparison");
        auto* window = mainWindow->findChild<QQuickWindow*>("dlg_file_comparison");
        QVERIFY(button && window);
        QVERIFY(QMetaObject::invokeMethod(button, "clicked"));
        QTRY_VERIFY(window->isVisible());
        QCOMPARE(window->transientParent(), mainWindow);
        QCOMPARE(window->modality(), Qt::NonModal);
        QCOMPARE(window->title(), QString("工程文件版本比较"));
        QVERIFY(window->findChild<QObject*>("area_window_drag"));
        QTRY_VERIFY(findVisualItem(window->contentItem(), "btn_window_maximize"));
        QTRY_VERIFY(findVisualItem(window->contentItem(), "btn_window_close"));
        auto* maximize = findVisualItem(window->contentItem(), "btn_window_maximize");
        auto* close = findVisualItem(window->contentItem(), "btn_window_close");
        const auto capture = qEnvironmentVariable("PMG_QML_ENGINEERING_CAPTURE");
        if (!capture.isEmpty())
        {
            QTest::qWait(100);
            QVERIFY(window->grabWindow().save(capture + "-comparison-window.png"));
        }
        QVERIFY(QMetaObject::invokeMethod(maximize, "clicked"));
        QTRY_COMPARE(window->visibility(), QWindow::Maximized);
        QVERIFY(QMetaObject::invokeMethod(maximize, "clicked"));
        QTRY_COMPARE(window->visibility(), QWindow::Windowed);
        QVERIFY(QMetaObject::invokeMethod(close, "clicked"));
        QTRY_VERIFY(!window->isVisible());
        QVERIFY(mainWindow->isVisible());
        QVERIFY(QMetaObject::invokeMethod(button, "clicked"));
        QTRY_VERIFY(window->isVisible());
        imports.closeProject();
        QTRY_VERIFY(!imports.hasProject());
        QTRY_VERIFY(!window->isVisible());
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        QTRY_VERIFY(imports.hasProject() && !imports.busy());
        QVERIFY(QMetaObject::invokeMethod(button, "clicked"));
        QTRY_VERIFY(window->isVisible());
        QTRY_VERIFY(!mainWindow->property("shutdownBlocked").toBool());
        QVERIFY(mainWindow->close());
        QTRY_VERIFY(!window->isVisible());
        QCOMPARE(warnings.size(), 0);
    }
    void qmlFileComparisonPathFailuresAndFullExport()
    {
        ProjectFixture f;
        QVERIFY(prepare(f));
        ImportPageState imports;
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        QTRY_VERIFY(imports.hasProject());
        auto* state = qobject_cast<FileComparisonState*>(imports.fileComparison());
        QVERIFY(state);
        QTRY_VERIFY(!state->busy());
        const QString a = f.scd();
        QFile file(a);
        QVERIFY(file.open(QIODevice::ReadOnly));
        auto contents = file.readAll();
        file.close();
        contents.replace("IED1", "Changed");
        const QString b = f.write("版本 #2?.scd", contents);
        state->comparePaths(1, a, b);
        QTRY_VERIFY(!state->busy());
        QVERIFY2(state->canExport(), qPrintable(state->message()));
        const int count = state->table()->rowCount();
        QVERIFY(count > 0);
        state->filter("no rows");
        QCOMPARE(state->table()->rowCount(), 0);
        const QString report = f.source.filePath("difference.xlsx");
        state->exportReport(QUrl::fromLocalFile(report));
        QTRY_VERIFY(!state->busy());
        QVERIFY(QFileInfo::exists(report));
        QVERIFY(PointMatchReportExport::verify(report,imports.accounts()->configPath()).isEmpty());
        QXlsx::Document book(report);
        QVERIFY(book.load());
        QCOMPARE(book.dimension().lastRow(), count + 10);
        QVERIFY(book.read(6,1).toString().startsWith("报告编号："));
        QCOMPARE(book.read(7,1).toString(),QString("签署人：本地操作员"));
        QVERIFY(book.read(8,1).toString().startsWith("签署时间："));
        state->comparePaths(1, a, "/nonexistent.scd");
        QTRY_VERIFY(!state->busy());
        // 新比较失败后不得导出上一比较的重验候选，避免把旧结论当作新版本结果。
        QVERIFY(!state->canExport());
        QVERIFY(state->message().contains("不存在"));
        state->filter("");
        QCOMPARE(state->table()->rowCount(), 0);
        QVERIFY(state->reacceptance().isEmpty());
        state->comparePaths(1,a,b);QTRY_VERIFY(!state->busy());QVERIFY(state->canExport());
        QCOMPARE(state->table()->rowCount(),count);
    }
};
QTEST_MAIN(QmlEngineeringWorkflowTest)
#include "qmlengineeringworkflowtest.moc"
