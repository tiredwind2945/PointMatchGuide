#include "test/projectdata/qmlimportfixture.h"
#include <QJsonArray>
#include "pointmatch/report/pointmatchreportbuilder.h"
#include "pointmatch/report/pointmatchreportreader.h"
#include "pointmatch/report/pointmatchreportexport.h"
#include "pointmatch/report/pointmatchreportmodel.h"
#include "pointmatch/masterstationpointmatch/report/masterstationreportbuilder.h"
#include "pointmatch/stationremotecheck/store/backendverificationstore.h"
#include "pointmatch/stationremotecheck/report/backendverificationexport.h"
#include "store/metadata/configstore.h"
#include "ui/qml/states/reportpagestate.h"
#include "ui/qml/states/importpagestate.h"
#include "ui/qml/states/workflowstate.h"
#include "report/reportintegrity.h"
#include "report/reportpdfwriter.h"
#include <QRegularExpression>
#include <QAbstractItemModelTester>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QQuickItem>
#include <QQmlApplicationEngine>
#include <QQmlExpression>
#include <QStandardPaths>
#include <QLockFile>
#include <QJsonDocument>
#include <QJsonObject>

class QmlReportTest final : public QObject {
    Q_OBJECT
    static ReportData data(){
        ReportData seed;seed.mode="station_remote_check";seed.title=QStringLiteral("站内远动校核验收报告");seed.projectName=QStringLiteral("报告测试工程");seed.generatedTime="2026-09-29 15:00:00";
        QVector<PointMappingRecord> points;
        for(int i=1;i<=3;++i){PointMappingRecord p;p.id=i;p.rcdPointId=i;p.rcdPointNo=i;p.rcdPointType=1;p.rcdPointName=QStringLiteral("测试点 %1").arg(i);p.scdPointId=i;p.scdPointType=1;p.scdReference=QString("IED%1/LD/GGIO$ST$Ind$stVal").arg(i);p.mappingStatus="AUTO";p.checkStatus=i==1?"PASS":i==2?"TIMEOUT":"UNTESTED";if(i<3)p.lastTestTime="2026-09-29 14:30:00";p.testValueSent="合";p.testValueRecv=i==1?"合":"分";p.testReason=i==2?"链路等待超时":"";p.acceptorName="本地操作员";p.channelResults="远动机 2 (198.51.100.22)";p.acceptanceTime=p.lastTestTime;points.append(p);}
        PointMappingRecord unmapped;unmapped.id=4;unmapped.rcdPointNo=4;unmapped.rcdPointType=1;points.append(unmapped);
        BackendVerifyResult b;b.name="后台点";b.ioa=1;b.status="PASS";
        return PointMatchReportBuilder::buildSnapshot(seed,points,{b,b});
    }
    static bool configure(ProjectFixture&f){
        if(!f.init()||!f.importScd())return false;
        BackendVerificationStore backend;backend.setDatabase(f.db);backend.createTables();
        const auto preview=EngineeringImportTask::prepare(f.directory.path(),f.rcd(),2);
        if(!preview.isValid()||!EngineeringImportTask::commit(preview.prepared,{}, {0,0,0,0}).committed)return false;
        QSqlQuery q(f.db);return q.exec("UPDATE point_mapping SET check_status='PASS',last_test_time='2026-09-29 14:30:00',test_value_sent='合',test_value_recv='合',acceptor_name='本地操作员',channel_results='远动机 1' WHERE scd_point_id IS NOT NULL") && q.exec("UPDATE point_mapping SET check_status='TIMEOUT',test_reason='等待远动机回传超时' WHERE id=(SELECT MAX(id) FROM point_mapping WHERE scd_point_id IS NOT NULL)");
    }
    static BackendVerificationSnapshot soeSnapshot(){
        BackendVerificationSnapshot snapshot;snapshot.runId=17;snapshot.state="VERIFIED";snapshot.checkKind="SOE";
        snapshot.toleranceMs=10;snapshot.nameThreshold=.75;snapshot.windowSeconds=30;
        snapshot.context.sourceKind="STATION_SEQUENCE";snapshot.context.sourceRunId="original-soe-run";snapshot.context.operatorName="original-operator";
        snapshot.context.channels={0};snapshot.context.expectedIoas={7};snapshot.context.basis={{"file","original-version"}};
        PointMappingRecord mapping;mapping.id=1;mapping.masterPointId=11;mapping.masterPointName="frozen-name";mapping.rcdPointId=21;
        mapping.rcdPointNo=7;mapping.rcdPointType=1;mapping.rcdPointName="frozen-rcd-name";mapping.rcdReference="frozen-reference";snapshot.context.mappings={mapping};
        MasterStationYxEvent event;event.ioa=7;event.value=true;event.channel=0;event.cause=3;event.typeId=30;event.hasFullTimestamp=true;
        event.sourceTime=QDateTime::fromString("2026-10-13T10:00:00.123Z",Qt::ISODateWithMs);event.receivedTime=event.sourceTime.addMSecs(100);event.captureStartedAt=event.sourceTime.addSecs(-1);event.stage="action-stage";snapshot.master={event};
        BackendHistoryEventRecord history;history.seq=42;history.level="SOE";history.time=event.sourceTime.addMSecs(10);
        history.station="station";history.bay="bay";history.device="device";history.object="frozen-name";history.action="SOE 由分到合";
        history.sourceLine=476;history.evidence={{"objectId","backend-point"},{"rawText","original-row"}};snapshot.history={history};
        BackendVerifyResult result;result.mappingId=1;result.masterEventIndex=0;result.backendEventIndex=0;result.channel=0;
        result.ioa=7;result.name="frozen-name";result.sent="合";result.sourceTime=event.sourceTime;result.receivedTime=event.receivedTime;
        result.backendTime=history.time;result.backendStation=history.station;result.backendBay=history.bay;result.backendDevice=history.device;
        result.backendObject=history.object;result.backendAction=history.action;result.status="PASS";result.deltaMs=10;result.hasDelta=true;result.timeQuality="FULL";result.stage=event.stage;snapshot.results={result};
        return snapshot;
    }
private slots:
    void initTestCase(){QQuickStyle::setStyle("Basic");QStandardPaths::setTestModeEnabled(true);QCoreApplication::setApplicationName("QmlReportTest-"+QUuid::createUuid().toString(QUuid::WithoutBraces));}
    void statisticsAndFilters(){
        const auto d=data();QCOMPARE(d.total,3);QCOMPARE(d.executed,2);QCOMPARE(d.pass,1);QCOMPARE(d.fail,1);QCOMPARE(d.unexecuted,1);QCOMPARE(d.rate,50.0);QCOMPARE(d.backendResults.size(),2);QCOMPARE(d.backendPass,2);
        PointMatchReportModel model;QAbstractItemModelTester tester(&model,QAbstractItemModelTester::FailureReportingMode::QtTest);model.setReport(d);QCOMPARE(model.rowCount(),2);
        model.filter(1,"遥信","");QCOMPARE(model.rowCount(),1);QVERIFY(model.details(0).contains("远动机 2"));QVERIFY(model.details(0).contains("链路等待超时"));
        model.filter(2,"","");QCOMPARE(model.rowCount(),1);model.filter(0,"遥控","");QCOMPARE(model.rowCount(),0);model.filter(0,"","测试点 1");QCOMPARE(model.rowCount(),1);
        model.setReport({});QCOMPARE(model.rowCount(),0);QVERIFY(model.details(-1).isEmpty());
    }
    void stationReportScopeAndEventUnits_data(){
        QTest::addColumn<bool>("automatic");
        QTest::newRow("current-automatic-task")<<true;
        QTest::newRow("legacy-recent-results")<<false;
    }
    void stationReportScopeAndEventUnits(){
        QFETCH(bool,automatic);
        auto report=data();
        if(automatic){
            report.title=QStringLiteral("站内自动遥信与后台日志校核报告");
            report.backendLog.sourceKind="STATION_AUTO_YX";
        }
        QTemporaryDir directory;
        const auto exported=PointMatchReportExport::write(report,directory.filePath("scope.xlsx"),directory.filePath("config.db"));
        QVERIFY2(exported.error.isEmpty(),qPrintable(exported.error));
        QXlsx::Document book(exported.path);QVERIFY(book.load());QVERIFY(book.selectSheet("报告总览"));
        QCOMPARE(book.read(1,1).toString(),report.title+(automatic?QString():QStringLiteral("（最近结果汇总）")));
        QMap<QString,QString> summary;
        for(int row=3;row<40;++row)summary[book.read(row,1).toString()]=book.read(row,2).toString();
        if(automatic){
            QCOMPARE(summary.value("通过（点）"),QString("1"));
            QCOMPARE(summary.value("异常（点）"),QString("1"));
            QCOMPARE(summary.value("后台一致（条）"),QString("2"));
            QCOMPARE(summary.value("后台可疑（条）"),QString("0"));
            QCOMPARE(summary.value("后台缺报/多报等异常（条）"),QString("0"));
            QVERIFY(summary.value("后台统计口径").contains("各通道、各变位阶段"));
            QVERIFY(summary.value("统计范围").contains("同一任务"));
        }else{
            QCOMPARE(summary.value("通过"),QString("1"));
            QVERIFY(summary.value("统计范围").contains("非单轮任务"));
        }
    }
    void automaticDetailsKeepConclusionAndEvidence(){
        auto report=data();report.backendLog.sourceKind="STATION_AUTO_YX";report.backendLog.sourceRunId="task-17";
        report.rows[1].channelResults=QStringLiteral("自动执行阶段：\n合位 · TIMEOUT\n逐通道后台核对：\n通道 2 · 缺报\n104 实收事件：\n完整证据末尾");
        PointMatchReportModel model;model.setReport(report);model.filter(1,"","");
        const auto details=model.details(0);
        QVERIFY(details.startsWith("【本点结论】"));QVERIFY(details.contains("问题说明：链路等待超时"));
        QVERIFY(details.contains("【点位与任务】"));QVERIFY(details.contains("本轮任务：task-17"));
        QVERIFY(details.contains("【阶段与通道证据】"));QVERIFY(details.contains("完整证据末尾"));
        QVERIFY(!details.contains("测试点 1"));QVERIFY(model.details(-1).isEmpty());QVERIFY(model.details(1).isEmpty());
    }
    void stationPdfRetainsLongEvidenceAcrossPages(){
        QTemporaryDir directory;QString error;
        auto report=data();
        report.rows[0].name=QStringLiteral("很长的主站遥信点名用于核对完整输出")+QString(80,'N')+"name-tail";
        report.rows[0].ref=QString(240,'R')+"reference-tail";
        report.rows[0].reason=QString(300,'E')+"reason-tail";
        const auto normal=directory.filePath("normal.pdf");
        QVERIFY2(ReportPdfWriter::write(report,normal,&error),qPrintable(error));
        const auto pages=[](const QString &path){
            QFile file(path);if(!file.open(QIODevice::ReadOnly))return 0;
            auto matches=QRegularExpression("/Type\\s*/Page\\b").globalMatch(QString::fromLatin1(file.readAll()));
            int count=0;while(matches.hasNext()){matches.next();++count;}return count;
        };
        const int normalPages=pages(normal);QVERIFY(normalPages>0);
        for(int i=0;i<180;++i)report.rows[0].channelResults+=QStringLiteral("通道 2 · 合位阶段 · 完整过程证据 %1\n").arg(i);
        report.rows[0].channelResults+="channel-evidence-tail";
        report.rows[0].reason+=QString(12000,'Z')+"oversized-cell-tail";
        const auto longEvidence=directory.filePath("long.pdf");
        QVERIFY2(ReportPdfWriter::write(report,longEvidence,&error),qPrintable(error));
        QVERIFY(pages(longEvidence)>normalPages+2);
        auto point=report.rows[0];point.reason=QString(300,'E')+"reason-tail";report.rows.clear();
        for(int i=0;i<45;++i){auto row=point;row.ioa=100+i;row.channelResults.clear();report.rows.append(row);}
        const auto many=directory.filePath("many.pdf");
        QVERIFY2(ReportPdfWriter::write(report,many,&error),qPrintable(error));QVERIFY(pages(many)>normalPages);
        report.rows.clear();
        QVERIFY2(ReportPdfWriter::write(report,directory.filePath("empty.pdf"),&error),qPrintable(error));
        QVERIFY(pages(directory.filePath("empty.pdf"))>0);
        const auto captures=qEnvironmentVariable("PMG_STATION_REPORT_CAPTURE_DIR");
        if(!captures.isEmpty())for(const auto &name:{"normal.pdf","long.pdf","many.pdf","empty.pdf"})
            QVERIFY(QFile::copy(directory.filePath(name),QDir(captures).filePath(name)));
    }
    void soeEvidenceKeepsExecutionSeparate(){
        auto report=data();const auto localPass=report.pass;auto snapshot=soeSnapshot();
        PointMatchReportBuilder::appendSoeEvidence(report,snapshot,true);
        QCOMPARE(report.soe.status,QString("PASS"));QCOMPARE(report.pass,localPass);QCOMPARE(report.rows[0].backendStatus,QString("PASS"));
        QVERIFY(report.soe.basis.contains("frozen-reference"));QCOMPARE(report.soe.masterRows[0][7],QString("30"));
        QCOMPARE(report.soe.resultRows[0][16],QString("10"));QCOMPARE(report.soe.historyRows[0][6],QString("device"));
        QCOMPARE(report.soe.historyRows[0][9],QString("476"));QVERIFY(report.soe.historyRows[0][10].contains("backend-point"));
        auto secondEvent=snapshot.master[0];secondEvent.value=false;secondEvent.sourceTime=secondEvent.sourceTime.addSecs(1);snapshot.master.append(secondEvent);
        auto missing=snapshot.results[0];missing.masterEventIndex=1;missing.backendEventIndex=-1;missing.status="NOT_FOUND";missing.note="missing-reset";snapshot.results.append(missing);
        PointMatchReportBuilder::appendSoeEvidence(report,snapshot,true);
        QCOMPARE(report.soe.status,QString("FAILED"));QCOMPARE(report.rows[0].backendStatus,QString("NOT_FOUND"));QCOMPARE(report.pass,localPass);
        QCOMPARE(report.soe.pass,1);QCOMPARE(report.soe.missing,1);QCOMPARE(report.soe.resultRows.size(),2);
        PointMatchReportModel model;model.setReport(report);QVERIFY(model.details(0).contains("SOE 专项结论：FAILED"));
        PointMatchReportBuilder::appendSoeEvidence(report,snapshot,false);
        QCOMPARE(report.soe.sourceRunId,QString("original-soe-run"));
    }
    void missingSoeCannotBePassed_data(){
        QTest::addColumn<QString>("missing");for(const auto &value:{"no-run","not-verified","wrong-check","no-results","no-source","missing-point","missing-channel","gi","missing-time","master-input"})QTest::newRow(value)<<QString(value);
    }
    void missingSoeCannotBePassed(){
        QFETCH(QString,missing);auto snapshot=soeSnapshot();
        if(missing=="no-run")snapshot.runId=-1;
        if(missing=="not-verified")snapshot.state="CAPTURED";
        if(missing=="wrong-check")snapshot.checkKind="LOG";
        if(missing=="no-results")snapshot.results.clear();
        if(missing=="no-source")snapshot.context.sourceRunId.clear();
        if(missing=="missing-point")snapshot.context.expectedIoas.append(8);
        if(missing=="missing-channel")snapshot.context.channels.append(1);
        if(missing=="gi")snapshot.master[0].cause=20;
        if(missing=="missing-time")snapshot.master[0].hasFullTimestamp=false;
        if(missing=="master-input")snapshot.context.sourceKind="MASTER_STATION_TASK";
        auto report=data();PointMatchReportBuilder::appendSoeEvidence(report,snapshot);
        QVERIFY(report.soe.status!="PASS");QCOMPARE(report.pass,1);QVERIFY(report.rows[0].backendStatus.isEmpty());
    }
    void soeSourceIsolationInReader(){
        ProjectFixture fixture;QVERIFY(configure(fixture));BackendVerificationStore store;store.setDatabase(fixture.db);
        auto original=soeSnapshot();int run=store.beginSoeRun(1,original.context);QVERIFY(run>0);
        QVERIFY(store.appendMasterEvent(run,original.master[0]));QVERIFY(store.finishCapture(run,true,"complete"));
        QVERIFY(store.replaceHistoryEvents(run,original.history,"frozen-backend.csv"));QVERIFY(store.replaceResults(run,original.results,"SOE",.75,30,10));
        const int logRun=store.beginRun(1);QVERIFY(logRun>run);QVERIFY(store.finishRun(logRun));
        QVERIFY(store.replaceHistoryEvents(logRun,original.history,"log-backend.csv"));
        QVERIFY(store.replaceResults(logRun,original.results));
        QSqlQuery query(fixture.db);QVERIFY(query.exec("UPDATE point_mapping SET check_status='FAIL',last_test_time='2026-10-13 12:00:00',test_reason='new-task-failed'"));
        const auto read=PointMatchReportReader::readCommitted(fixture.directory.path());QVERIFY2(read.error.isEmpty(),qPrintable(read.error));
        QCOMPARE(read.soe.runId,run);QCOMPARE(read.data.soe.sourceRunId,original.context.sourceRunId);QCOMPARE(read.data.soe.status,QString("PASS"));
        QCOMPARE(read.data.backendLog.runId,logRun);QCOMPARE(read.data.backendPass,1);QCOMPARE(read.data.backendResults.size(),1);
        for(const auto &row:read.data.rows)QVERIFY(row.backendStatus.isEmpty());QCOMPARE(read.data.pass,0);
        QVERIFY(query.exec("UPDATE project SET point_match_mode='master_station_point_match'"));MasterStationPointMatchStore master;master.setDatabase(fixture.db);QVERIFY(master.createTables());
        MasterStationTaskPoint point;point.masterPointId=123;point.ioa=7;point.pointType=PointType::YX;point.pointName="same-address-new-task";
        const int masterRun=master.beginRun(1,{}, {point},"operator");QVERIFY(masterRun>0);QVERIFY(master.finishRun(masterRun,"STOPPED"));
        const auto masterReport=PointMatchReportReader::readCommitted(fixture.directory.path(),masterRun);QVERIFY2(masterReport.error.isEmpty(),qPrintable(masterReport.error));
        QCOMPARE(masterReport.data.soe.status,QString("NOT_VERIFIED"));QVERIFY(masterReport.data.backendResults.isEmpty());QCOMPARE(masterReport.data.soe.sourceRunId,masterReport.masterStationRun.taskId);
    }
    void completeSoeEvidenceExports(){
        QTemporaryDir directory;auto report=data();auto snapshot=soeSnapshot();snapshot.results[0].note=QString(2200,'x')+"complete-evidence-tail";
        PointMatchReportBuilder::appendSoeEvidence(report,snapshot);
        const auto path=directory.filePath("soe.xlsx");const auto exported=PointMatchReportExport::write(report,path,directory.filePath("config.db"));QVERIFY2(exported.error.isEmpty(),qPrintable(exported.error));
        QXlsx::Document book(path);QVERIFY(book.load());QVERIFY(book.selectSheet("SOE专项核对"));QCOMPARE(book.read(1,2).toString(),QString("PASS"));QCOMPARE(book.read(3,2).toString(),snapshot.context.sourceRunId);
        QVERIFY(book.selectSheet("SOE事件级结果"));QCOMPARE(book.read(2,20).toString(),snapshot.results[0].note);QCOMPARE(book.read(2,17).toString(),QString("10"));
        QVERIFY(book.selectSheet("SOE实收原始事件"));QCOMPARE(book.read(2,8).toString(),QString("30"));QCOMPARE(book.read(2,9).toString(),QString("3"));
        QVERIFY(book.selectSheet("SOE后台原始日志"));QCOMPARE(book.read(2,7).toString(),QString("device"));
        QCOMPARE(book.read(2,10).toString(),QString("476"));QVERIFY(book.read(2,11).toString().contains("backend-point"));
        QVERIFY(BackendVerificationExport::write(directory.filePath("backend.xlsx"),snapshot).isEmpty());QXlsx::Document details(directory.filePath("backend.xlsx"));QVERIFY(details.load());
        QVERIFY(details.selectSheet("Sheet1"));QCOMPARE(details.read(2,13).toString(),snapshot.results[0].note);QCOMPARE(details.read(2,15).toString(),QString("10"));
        QVERIFY(details.selectSheet("104实收SOE"));QCOMPARE(details.read(2,8).toString(),QString("30"));
        const auto pdf=PointMatchReportExport::write(report,directory.filePath("soe.pdf"),directory.filePath("config.db"));QVERIFY2(pdf.error.isEmpty(),qPrintable(pdf.error));
        const auto capture=qEnvironmentVariable("PMG_SOE_REPORT_PDF");if(!capture.isEmpty())QVERIFY(QFile::copy(pdf.path,capture));
    }
    void historicalSoeAuditRetainsEveryRevision(){
        auto snapshot=soeSnapshot();snapshot.historyRevisionId=701;snapshot.checkRevisionId=901;snapshot.sourceSha256="original-sha";
        snapshot.context.mappings[0].bayId=9;snapshot.context.mappings[0].bayName=QStringLiteral("110kV 原间隔");
        snapshot.context.mappings[0].baySource="MASTER_INHERITED";
        snapshot.context.mappings[0].masterBayId=9;snapshot.context.mappings[0].masterBayName=QStringLiteral("110kV 原间隔");
        BackendHistoryRevision original;original.id=701;original.runId=snapshot.runId;original.revision=1;original.operatorName="original-importer";
        original.createdAt=snapshot.master[0].sourceTime;original.sourceFile="original-file.csv";original.sha256=snapshot.sourceSha256;original.events=snapshot.history;
        auto replacement=original;replacement.id=702;replacement.revision=2;replacement.operatorName="later-importer";replacement.sha256="later-sha";replacement.events[0].action="later-log-action";
        snapshot.historyRevisions={original,replacement};
        BackendCheckRevision first;first.id=901;first.runId=snapshot.runId;first.revision=1;first.historyRevisionId=701;first.sourceEventCount=1;
        first.operatorName="original-checker";first.createdAt=original.createdAt;first.checkKind="SOE";first.toleranceMs=10;first.results=snapshot.results;
        auto second=first;second.id=902;second.revision=2;second.historyRevisionId=702;second.sourceEventCount=2;second.operatorName="later-checker";second.toleranceMs=1000;second.results[0].status="SUSPECT";
        snapshot.checkRevisions={first,second};snapshot.allMaster=snapshot.master;auto later=snapshot.master[0];later.value=false;later.stage="later-resume-stage";snapshot.allMaster.append(later);
        BackendLifecycleEvent resumed;resumed.id=10;resumed.runId=snapshot.runId;resumed.action="RESUME";resumed.state="RUNNING";resumed.operatorName="resume-operator";resumed.reason="resume-reason";resumed.timestamp=original.createdAt;resumed.sourceEventCount=1;snapshot.lifecycle={resumed};
        auto report=data();PointMatchReportBuilder::appendSoeEvidence(report,snapshot);
        QCOMPARE(report.soe.status,QString("PASS"));QCOMPARE(report.soe.checkedBy,first.operatorName);QCOMPARE(report.soe.sourceEventCount,1);
        QCOMPARE(report.soe.masterRows.size(),1);QCOMPARE(report.soe.allMasterRows.size(),2);QCOMPARE(report.soe.historyRevisionRows.size(),2);QCOMPARE(report.soe.checkRevisionRows.size(),2);
        QCOMPARE(report.soe.historicalResultRows[0][4],QString("PASS"));QCOMPARE(report.soe.historicalResultRows[1][4],QString("SUSPECT"));
        const auto frozenMappings=QJsonDocument::fromJson(report.soe.basis.toUtf8()).object().value("mappings").toArray();
        QCOMPARE(frozenMappings[0].toObject().value("bayId").toInt(),9);
        QCOMPARE(frozenMappings[0].toObject().value("bayName").toString(),QStringLiteral("110kV 原间隔"));
        QTemporaryDir directory;const auto file=directory.filePath("history.xlsx");const auto exported=PointMatchReportExport::write(report,file,directory.filePath("config.db"));QVERIFY2(exported.error.isEmpty(),qPrintable(exported.error));
        QXlsx::Document book(file);QVERIFY(book.load());QVERIFY(book.selectSheet("SOE日志修订台账"));QCOMPARE(book.read(2,7).toString(),QString("original-sha"));QCOMPARE(book.read(3,7).toString(),QString("later-sha"));
        QVERIFY(book.selectSheet("SOE核对修订台账"));QCOMPARE(book.read(2,6).toString(),QString("original-checker"));QCOMPARE(book.read(3,11).toString(),QString("1000"));
        QVERIFY(book.selectSheet("SOE历史核对结果"));QCOMPARE(book.read(2,5).toString(),QString("PASS"));QCOMPARE(book.read(3,5).toString(),QString("SUSPECT"));
        QVERIFY(book.selectSheet("SOE全过程审计"));QCOMPARE(book.read(2,3).toString(),QString("RESUME"));QCOMPARE(book.read(2,8).toString(),QString("resume-reason"));
        QVERIFY(book.selectSheet("SOE全程源事件"));QCOMPARE(book.read(3,11).toString(),QString("later-resume-stage"));
        QVERIFY(BackendVerificationExport::write(directory.filePath("backend-history.xlsx"),snapshot).isEmpty());QXlsx::Document backendBook(directory.filePath("backend-history.xlsx"));QVERIFY(backendBook.load());
        QVERIFY(backendBook.selectSheet("历史核对完整结果"));QCOMPARE(backendBook.read(2,5).toString(),QString("PASS"));QCOMPARE(backendBook.read(3,5).toString(),QString("SUSPECT"));
        QVERIFY(backendBook.selectSheet("全过程源事件"));QCOMPARE(backendBook.read(3,11).toString(),QString("later-resume-stage"));
        QVERIFY(backendBook.selectSheet("核对依据"));
        bool hasFrozenBay=false;for(int row=1;row<=backendBook.dimension().lastRow();++row)
            hasFrozenBay|=backendBook.read(row,10).toString()==QStringLiteral("110kV 原间隔");
        QVERIFY(hasFrozenBay);
        const auto pdf=PointMatchReportExport::write(report,directory.filePath("history.pdf"),directory.filePath("config.db"));
        QVERIFY2(pdf.error.isEmpty(),qPrintable(pdf.error));
        const auto capture=qEnvironmentVariable("PMG_SOE_ARCHIVE_PDF");if(!capture.isEmpty())QVERIFY(QFile::copy(pdf.path,capture));
    }
    void pausedMasterEventsAreNotFailures(){
        ReportData report;report.mode="master_station_point_match";
        for(const auto& status : {QString("UPDATED"),QString("PAUSED"),QString("SEND_FAILED")}){
            ReportRow row;row.status=status;row.type=QStringLiteral("遥信");report.rows.append(row);
        }
        PointMatchReportModel model;model.setReport(report);QCOMPARE(model.rowCount(),3);
        QCOMPARE(model.data(model.index(1,5)).toString(),QStringLiteral("暂停未转发"));
        model.filter(1,"","");QCOMPARE(model.rowCount(),1);
        QCOMPARE(model.data(model.index(0,5)).toString(),QStringLiteral("异常"));
        model.filter(2,"","");QCOMPARE(model.rowCount(),1);
        model.filter(0,"",QStringLiteral("暂停未转发"));QCOMPARE(model.rowCount(),1);
        model.filter(0,"","");report.mode="station_remote_check";model.setReport(report);
        QCOMPARE(model.data(model.index(1,5)).toString(),QStringLiteral("异常"));
        model.filter(1,"","");QCOMPARE(model.rowCount(),2);
    }
    void unreceivedMasterTaskPointsAreUnexecuted(){
        ReportData report;report.mode="master_station_point_match";
        for(const auto& status : {QString("NOT_RECEIVED"),QString("PENDING"),QString("CANCELLED"),QString("PAUSED"),QString("SEND_FAILED"),QString("UPDATED")}){
            ReportRow row;row.status=status;row.type=QStringLiteral("遥信");report.rows.append(row);
        }
        PointMatchReportModel model;model.setReport(report);QCOMPARE(model.rowCount(),6);
        QCOMPARE(model.data(model.index(0,5)).toString(),QStringLiteral("未收到"));
        QCOMPARE(model.data(model.index(1,5)).toString(),QStringLiteral("待处理"));
        QCOMPARE(model.data(model.index(2,5)).toString(),QStringLiteral("取消未转发"));
        model.filter(1,"","");QCOMPARE(model.rowCount(),1);
        QCOMPARE(model.data(model.index(0,5)).toString(),QStringLiteral("异常"));
        model.filter(2,"","");QCOMPARE(model.rowCount(),1);
        QCOMPARE(model.data(model.index(0,5)).toString(),QStringLiteral("模型已更新"));
    }
    void historicalMasterTaskSnapshot(){
        ProjectFixture f;QVERIFY(configure(f));
        QSqlQuery query(f.db);QVERIFY(query.exec("UPDATE project SET point_match_mode='master_station_point_match'"));
        MasterStationPointMatchStore store;store.setDatabase(f.db);QVERIFY(store.createTables());
        MasterStationTaskPoint first;first.masterPointId=501;first.ioa=1001;first.pointType=PointType::YX;
        first.pointName=QStringLiteral("原任务点名");first.iedName="original-IED";first.reference="original/LLN0$ST$Alm$stVal";
        auto unreceived=first;unreceived.masterPointId=502;unreceived.ioa=1002;unreceived.pointName=QStringLiteral("原任务未收点");
        const QJsonObject originalBasis{{"project",QJsonObject{{"name","原任务工程名称"}}},
            {"files",QJsonObject{{"SCD","original-scd-version"},{"RCD","original-rcd-version"}}}};
        const int oldRun=store.beginRun(1,originalBasis,{first,unreceived},"original-operator");QVERIFY(oldRun>0);
        MasterStationPointMatchResult sample;sample.sequence=1;sample.masterPointId=first.masterPointId;
        sample.ioa=first.ioa;sample.pointType=first.pointType;sample.pointName="event-name";sample.status="UPDATED";
        sample.reference=first.reference;sample.iedName=first.iedName;sample.timestamp=QDateTime::currentDateTimeUtc();
        QVERIFY(store.saveResult(oldRun,1,sample));QVERIFY(store.finishRun(oldRun,"STOPPED"));
        auto currentPoint=first;currentPoint.pointName="new-point-name";currentPoint.reference="new-reference";
        const int newRun=store.beginRun(1,QJsonObject{{"files","new-version"}},{currentPoint},"new-operator");QVERIFY(newRun>oldRun);
        QVERIFY(store.finishRun(newRun,"STOPPED"));
        QVERIFY(query.exec("UPDATE project SET name='当前工程新名称'"));
        QVERIFY(query.exec("UPDATE scd_point SET name='当前文件新点名'"));
        const auto snapshot=PointMatchReportReader::read(f.directory.path(),oldRun);
        QVERIFY2(snapshot.error.isEmpty(),qPrintable(snapshot.error));
        QCOMPARE(snapshot.masterStationRuns.size(),2);QCOMPARE(snapshot.masterStationRun.id,oldRun);
        QCOMPARE(snapshot.masterStationRun.basis,originalBasis);QCOMPARE(snapshot.masterStationEvents.size(),2);
        QCOMPARE(snapshot.data.runId,oldRun);QCOMPARE(snapshot.data.operatorName,QString("original-operator"));
        QCOMPARE(snapshot.data.projectName,QStringLiteral("原任务工程名称"));
        QCOMPARE(snapshot.data.total,2);QCOMPARE(snapshot.data.pass,1);QCOMPARE(snapshot.data.unexecuted,1);
        QCOMPARE(snapshot.data.rows[0].name,first.pointName);QCOMPARE(snapshot.data.rows[0].ref,first.reference);
        QCOMPARE(snapshot.data.rows[1].status,QString("NOT_RECEIVED"));QCOMPARE(snapshot.data.auditRows.size(),1);
        QVERIFY(snapshot.data.taskBasis.contains("original-scd-version"));QVERIFY(!snapshot.data.taskBasis.contains("new-version"));
        const auto current=PointMatchReportReader::readCommitted(f.directory.path());
        QVERIFY(current.error.isEmpty());QCOMPARE(current.masterStationRun.id,newRun);QCOMPARE(current.data.rows[0].name,currentPoint.pointName);
        QVERIFY(!PointMatchReportReader::readCommitted(f.directory.path(),newRun+1000).error.isEmpty());
    }
    void masterTaskReaderDoesNotRepairMissingSchema(){
        ProjectFixture f;QVERIFY(configure(f));
        QSqlQuery query(f.db);QVERIFY(query.exec("UPDATE project SET point_match_mode='master_station_point_match'"));
        MasterStationPointMatchStore store;store.setDatabase(f.db);QVERIFY(store.createTables());
        QVERIFY(query.exec("ALTER TABLE master_station_task_event RENAME TO missing_task_event"));
        const auto snapshot=PointMatchReportReader::readCommitted(f.directory.path());
        QVERIFY(!snapshot.error.isEmpty());
        QVERIFY(query.exec("SELECT COUNT(*) FROM sqlite_master WHERE type='table' AND name='master_station_task_event'"));
        QVERIFY(query.next());QCOMPARE(query.value(0).toInt(),0);
    }
    void masterTaskEvidenceWriters_data(){QTest::addColumn<QString>("format");QTest::newRow("excel")<<QString("xlsx");QTest::newRow("pdf")<<QString("pdf");}
    void masterTaskEvidenceWriters(){
        QFETCH(QString,format);QTemporaryDir directory;
        ReportData base;base.mode="master_station_point_match";base.title=QStringLiteral("厂站任务执行报告");base.projectName="test-project";
        MasterStationPointMatchRunRecord run;run.id=12;run.taskId="task-uuid";run.operatorName="task-creator";
        run.state="STOPPED";run.basis=QJsonObject{{"SCD","frozen-version"}};
        MasterStationTaskPoint point;point.masterPointId=101;point.ioa=1001;point.pointType=PointType::YX;
        point.pointName=QStringLiteral("任务点");point.reference="frozen-reference";run.points.append(point);
        MasterStationPointMatchResult outside;outside.sequence=1;outside.masterPointId=999;outside.ioa=9999;
        outside.pointType=PointType::YX;outside.status="UNMAPPED";outside.reason=QStringLiteral("范围外证据不可丢弃");
        MasterStationTaskEvent start;start.action="START";start.operatorName=run.operatorName;start.timestamp=QDateTime::currentDateTimeUtc();
        const auto report=PointMatchReport::buildMasterStation(base,run,{outside},{start});
        const auto path=directory.filePath("task."+format);
        const auto exported=PointMatchReportExport::write(report,path,directory.filePath("config.db"));
        QVERIFY2(exported.error.isEmpty(),qPrintable(exported.error));
        if(format=="xlsx"){
            QXlsx::Document book(path);QVERIFY(book.load());QVERIFY(book.selectSheet("主厂站执行明细"));
            QCOMPARE(book.read(2,1).toString(),QString("NOT_RECEIVED"));QCOMPARE(book.read(2,2).toString(),point.pointName);
            QVERIFY(book.selectSheet("104接收与重试记录"));QCOMPARE(book.read(2,3).toString(),QStringLiteral("任务范围外"));
            QCOMPARE(book.read(2,16).toString(),outside.reason);
            QVERIFY(book.selectSheet("任务生命周期"));QCOMPARE(book.read(2,1).toString(),QString("START"));
            QCOMPARE(book.read(2,2).toString(),run.operatorName);
            QVERIFY(book.selectSheet("任务依据快照"));QCOMPARE(book.read(1,2).toString(),run.taskId);
            QStringList lines;for(int i=4;i<12;++i)lines.append(book.read(i,1).toString());QVERIFY(lines.join('\n').contains("frozen-version"));
        }else{
            QFile file(path);QVERIFY(file.open(QIODevice::ReadOnly));QVERIFY(file.read(5).startsWith("%PDF"));
            const auto capture=qEnvironmentVariable("PMG_MASTER_TASK_REPORT_PDF");if(!capture.isEmpty())QVERIFY(QFile::copy(path,capture));
        }
    }
    void snapshotAndFailures(){
        ProjectFixture f;QVERIFY(configure(f));const auto snapshot=PointMatchReportReader::read(f.directory.path());QVERIFY2(snapshot.error.isEmpty(),qPrintable(snapshot.error));QVERIFY(snapshot.data.executed>0);QCOMPARE(snapshot.data.projectName,QString("导入测试"));
        QLockFile lock(f.directory.filePath(".qmlimport.lock"));QVERIFY(lock.tryLock());QVERIFY(!PointMatchReportReader::read(f.directory.path()).error.isEmpty());lock.unlock();
        QSqlQuery q(f.db);QVERIFY(q.exec("UPDATE project SET point_match_mode='sequence_forwarding'"));QVERIFY(!PointMatchReportReader::read(f.directory.path()).error.isEmpty());QVERIFY(q.exec("UPDATE project SET point_match_mode='station_remote_check'"));
        QVERIFY(q.exec("DROP TABLE backend_verify_run"));QVERIFY(!PointMatchReportReader::read(f.directory.path()).error.isEmpty());
        QTemporaryDir missing;QVERIFY(!PointMatchReportReader::read(missing.path()).error.isEmpty());QVERIFY(!QFileInfo::exists(missing.filePath("project.db")));
    }
    void committedSnapshotDoesNotTakeOperationLock(){
        ProjectFixture f;QVERIFY(configure(f));
        const auto before=PointMatchReportReader::read(f.directory.path());QVERIFY(before.error.isEmpty());
        QLockFile lock(f.directory.filePath(".qmlimport.lock"));QVERIFY(lock.tryLock());
        QVERIFY(f.db.transaction());
        QSqlQuery query(f.db);QVERIFY(query.exec("UPDATE point_mapping SET check_status='FAIL',last_test_time='2026-09-29 15:00:00'"));
        const auto during=PointMatchReportReader::readCommitted(f.directory.path());
        QVERIFY2(during.error.isEmpty(),qPrintable(during.error));
        QCOMPARE(during.data.executed,before.data.executed);QCOMPARE(during.data.pass,before.data.pass);QCOMPARE(during.data.fail,before.data.fail);
        QVERIFY(!PointMatchReportReader::read(f.directory.path()).error.isEmpty());
        QVERIFY(f.db.commit());
        const auto after=PointMatchReportReader::readCommitted(f.directory.path());
        QVERIFY(after.error.isEmpty());QCOMPARE(after.data.pass,0);QVERIFY(after.data.fail>before.data.fail);
    }
    void exportsAndTampering_data(){QTest::addColumn<QString>("format");QTest::newRow("excel")<<QString("xlsx");QTest::newRow("pdf")<<QString("pdf");}
    void exportsAndTampering(){
        QFETCH(QString,format);QTemporaryDir dir;const auto path=dir.filePath("report."+format),config=dir.filePath("config.db");
        auto d=data();d.rows[0].name="=SUM(1,2)";
        const auto exported=PointMatchReportExport::write(d,path,config);QVERIFY2(exported.error.isEmpty(),qPrintable(exported.error));QVERIFY(!exported.reportId.isEmpty());QVERIFY(PointMatchReportExport::verify(path,config).isEmpty());
        QVERIFY(!(QFile::permissions(path)&QFile::WriteOwner));
        if(format=="xlsx"){QXlsx::Document book(path);QVERIFY(book.load());QVERIFY(book.selectSheet("逐点验收明细"));QCOMPARE(book.read(2,2).toString(),QString("=SUM(1,2)"));QCOMPARE(book.read(3,1).toString(),QString("TIMEOUT"));QVERIFY(book.selectSheet("后台事件核对"));QCOMPARE(book.read(3,6).toString(),QString("PASS"));}
        else {QFile file(path);QVERIFY(file.open(QIODevice::ReadOnly));QVERIFY(file.read(5).startsWith("%PDF"));const auto copy=qEnvironmentVariable("PMG_QML_REPORT_PDF");if(!copy.isEmpty())QVERIFY(QFile::copy(path,copy));}
        QVERIFY(!PointMatchReportExport::write(d,path,config).error.isEmpty());QVERIFY(PointMatchReportExport::verify(path,config).isEmpty());
        QVERIFY(QFile::setPermissions(path,QFile::ReadOwner|QFile::WriteOwner));QFile changed(path);QVERIFY(changed.open(QIODevice::Append));changed.write("tamper");changed.close();QVERIFY(!PointMatchReportExport::verify(path,config).isEmpty());
        QVERIFY(QFile::setPermissions(path+".sha256.json",QFile::ReadOwner|QFile::WriteOwner));ReportSealResult reseal;QVERIFY(ReportIntegrity::seal(path,exported.reportId,"本地操作员","2026-09-29",&reseal));QVERIFY(ReportIntegrity::verify(path));QVERIFY(!PointMatchReportExport::verify(path,config).isEmpty());
    }
    void failedExportKeepsExisting(){
        QTemporaryDir dir;auto d=data();const auto config=dir.filePath("broken.db");QFile broken(config);QVERIFY(broken.open(QIODevice::WriteOnly));broken.write("not sqlite");broken.close();
        const auto path=dir.filePath("report.xlsx");QVERIFY(!PointMatchReportExport::write(d,path,config).error.isEmpty());QVERIFY(!QFileInfo::exists(path));QVERIFY(!QFileInfo::exists(path+".sha256.json"));
        QVERIFY(!PointMatchReportExport::write({},path,config).error.isEmpty());QVERIFY(!PointMatchReportExport::write(d,dir.filePath("report.csv"),config).error.isEmpty());
        QFile original(path);QVERIFY(original.open(QIODevice::WriteOnly));original.write("keep");original.close();QVERIFY(!PointMatchReportExport::write(d,path,config).error.isEmpty());QVERIFY(original.open(QIODevice::ReadOnly));QCOMPARE(original.readAll(),QByteArray("keep"));
    }
    void auditTransactionRollback(){
        QTemporaryDir dir;const auto config=dir.filePath("config.db");const auto name=QUuid::createUuid().toString();
        {
            auto db=QSqlDatabase::addDatabase("QSQLITE",name);db.setDatabaseName(config);QVERIFY(db.open());
            ConfigStore store;store.setDatabase(db);store.createTables();QSqlQuery q(db);
            QVERIFY(q.exec("CREATE TRIGGER reject_seal BEFORE INSERT ON security_audit_log WHEN NEW.action='SEAL_REPORT' BEGIN SELECT RAISE(ABORT,'injected'); END"));
            const auto path=dir.filePath("rollback.xlsx");const auto result=PointMatchReportExport::write(data(),path,config);
            QVERIFY(!result.error.isEmpty());QVERIFY(!QFileInfo::exists(path));QVERIFY(!QFileInfo::exists(path+".sha256.json"));
            QVERIFY(q.exec("SELECT COUNT(*) FROM security_audit_log"));QVERIFY(q.next());QCOMPARE(q.value(0).toInt(),0);
        }
        QSqlDatabase::removeDatabase(name);
    }
    void reportHeaderLayout(){
        ProjectFixture f; QVERIFY(configure(f));
        ImportPageState imports; WorkflowState workflow;
        workflow.setTheme(0);
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        QTRY_VERIFY(imports.hasProject());
        auto *report = qobject_cast<ReportPageState *>(imports.report()); QVERIFY(report);
        report->refresh(); QTRY_VERIFY(report->canExport());
        QQmlApplicationEngine engine;
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.setInitialProperties({{"imports", QVariant::fromValue(&imports)}, {"workflow", QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml")); QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first()); QVERIFY(window);
        auto *binding = window->findChild<QObject *>("binding_workflow_navigation"); QVERIFY(binding);
        QVERIFY(binding->setProperty("when", false));
        QVariantList navigation = imports.workflowNavigation();
        for (auto &entry : navigation) { auto step = entry.toMap(); step.insert("available", true); entry = step; }
        workflow.setNavigation(navigation); workflow.setCurrentPage(4);
        const auto find = [](auto &&self, QQuickItem *item, const QString &name) -> QQuickItem * {
            if (item->objectName() == name) return item;
            for (auto *child : item->childItems()) if (auto *found = self(self, child, name)) return found;
            return nullptr;
        };
        auto *bar = find(find, window->contentItem(), "bar_report_header"); QVERIFY(bar);
        auto *title = find(find, window->contentItem(), "lbl_page_title"); QVERIFY(title);
        QList<QQuickItem *> buttons;
        for (const auto &name : {"btn_report_back", "btn_report_refresh", "btn_report_verify", "btn_report_excel", "btn_report_pdf"}) {
            auto *button = find(find, window->contentItem(), name); QVERIFY(button); buttons.append(button);
        }
        const auto bounds = [](QQuickItem *item) { return QRectF(item->mapToScene(QPointF()), item->size()); };
        const auto capture = qEnvironmentVariable("PMG_REPORT_HEADER_CAPTURE_DIR");
        for (const auto &size : {QSize(1440, 900), QSize(820, 600)}) {
            window->resize(size); QTest::qWait(100);
            QVERIFY(bar->isVisible());
            if (size.width() == 1440) QCOMPARE(bar->height(), 64.0);
            for (auto *button : buttons) {
                QVERIFY(button->isVisible()); QCOMPARE(button->height(), 36.0);
                QVERIFY2(bounds(bar).contains(bounds(button)), qPrintable(button->objectName()));
                QVERIFY(!bounds(title).intersects(bounds(button)));
            }
            for (int i = 0; i < buttons.size(); ++i)
                for (int j = 0; j < i; ++j) QVERIFY(!bounds(buttons[i]).intersects(bounds(buttons[j])));
            if (!capture.isEmpty()) QVERIFY(window->grabWindow().save(QDir(capture).filePath(QString("report-%1.png").arg(size.width()))));
        }
        QVERIFY(warnings.isEmpty());
    }
    void qmlAndLifecycle(){
#ifdef Q_OS_LINUX
        QTemporaryDir configDirectory;QVERIFY(configDirectory.isValid());
        const bool hadConfig=qEnvironmentVariableIsSet("XDG_CONFIG_HOME");
        const auto oldConfig=qgetenv("XDG_CONFIG_HOME");
        qputenv("XDG_CONFIG_HOME",configDirectory.path().toUtf8());QStandardPaths::setTestModeEnabled(false);
        const auto restoreConfig=qScopeGuard([&]{QStandardPaths::setTestModeEnabled(true);
            if(hadConfig)qputenv("XDG_CONFIG_HOME",oldConfig);else qunsetenv("XDG_CONFIG_HOME");});
#endif
        ProjectFixture f;QVERIFY(configure(f));ImportPageState imports;WorkflowState workflow;imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        auto*report=qobject_cast<ReportPageState*>(imports.report());QTRY_VERIFY(imports.hasProject());report->refresh();QTRY_VERIFY(report->canExport());workflow.setNavigation(imports.workflowNavigation());workflow.setCurrentPage(4);
        QQmlApplicationEngine engine;QList<QQmlError>warnings;connect(&engine,&QQmlApplicationEngine::warnings,this,[&](const QList<QQmlError>&w){warnings+=w;});engine.setInitialProperties({{"imports",QVariant::fromValue(&imports)},{"workflow",QVariant::fromValue(&workflow)}});engine.load(QUrl("qrc:/qml/workflowshell.qml"));QVERIFY(!engine.rootObjects().isEmpty());auto*window=qobject_cast<QQuickWindow*>(engine.rootObjects().first());QVERIFY(window);window->resize(1920,1000);QTest::qWait(100);
        const auto findItem=[](auto &&self,QQuickItem *item,const QString &name)->QQuickItem*{if(item->objectName()==name)return item;for(auto*child:item->childItems())if(auto*found=self(self,child,name))return found;return nullptr;};
        auto *soeStatus=findItem(findItem,window->contentItem(),"lbl_report_soe_status");QVERIFY(soeStatus);QCOMPARE(soeStatus->property("text").toString(),QStringLiteral("未核对"));
        report->showSoeDetails();QVERIFY(report->detail().contains("SOE 专项结论：NOT_VERIFIED"));
        auto *failures=findItem(findItem,window->contentItem(),"btn_report_filter_failures");QVERIFY(failures);QVERIFY(QMetaObject::invokeMethod(failures,"clicked"));QCOMPARE(report->summary().value("visible").toInt(),1);
        const int fullCount = report->summary().value("count").toInt(); QCOMPARE(fullCount, 2);
        for (const auto &format : {QString("excel"), QString("pdf")}) {
            auto *exportButton = findItem(findItem, window->contentItem(), "btn_report_" + format); QVERIFY(exportButton);
            QCOMPARE(exportButton->property("text").toString(), format == "excel" ? QString("导出完整 Excel") : QString("导出完整 PDF"));
            const QString description = QString("导出完整报告，共 %1 条明细；筛选仅影响页面显示。").arg(fullCount);
            for (const auto &property : {QString("ToolTip.text"), QString("Accessible.description")}) {
                QQmlExpression expression(QQmlEngine::contextForObject(exportButton), exportButton, property);
                const auto value = expression.evaluate();
                QVERIFY2(!expression.hasError(), qPrintable(expression.error().toString()));
                QCOMPARE(value.toString(), description);
            }
            auto *dialog = window->findChild<QObject *>("dlg_report_" + format); QVERIFY(dialog);
            QVERIFY(dialog->property("title").toString().startsWith(format == "excel"
                ? QString("导出完整 Excel 验收报告") : QString("导出完整 PDF 验收报告")));
        }
        auto *clear=findItem(findItem,window->contentItem(),"btn_report_clear");QVERIFY(clear);QVERIFY(QMetaObject::invokeMethod(clear,"clicked"));QCOMPARE(report->summary().value("visible").toInt(),2);report->showDetails(0);QVERIFY(report->detail().contains("验收人"));workflow.setTheme(2);QTest::qWait(30);workflow.setTheme(0);QTest::qWait(30);
        const auto capture=qEnvironmentVariable("PMG_QML_REPORT_CAPTURE");
        if(!capture.isEmpty()) {
            QVERIFY(window->grabWindow().save(capture));
            window->resize(820, 600); QTest::qWait(100);
            QVERIFY(window->grabWindow().save(capture + ".narrow.png"));
            window->resize(1920, 1000);
        }
        for(const auto&w:warnings)qWarning()<<w;QCOMPARE(warnings.size(),0);
        QVERIFY(QMetaObject::invokeMethod(failures, "clicked")); QCOMPARE(report->summary().value("visible").toInt(), 1);
        const auto output=f.source.filePath("ui.xlsx");report->exportReport(QUrl::fromLocalFile(output));QVERIFY(report->exporting());imports.closeProject();QVERIFY(imports.hasProject());QTRY_VERIFY(!report->exporting());QVERIFY2(QFileInfo::exists(output),qPrintable(report->message()));
        QXlsx::Document workbook(output); QVERIFY(workbook.load()); QVERIFY(workbook.selectSheet("逐点验收明细"));
        QStringList statuses;
        for (int row = 2; row < fullCount + 2; ++row) statuses.append(workbook.read(row, 1).toString());
        QCOMPARE(statuses.count("PASS"), 1); QCOMPARE(statuses.count("TIMEOUT"), 1);
        QVERIFY(!workbook.read(fullCount + 2, 1).isValid());
        QCOMPARE(report->summary().value("visible").toInt(), 1);
        QVERIFY(PointMatchReportExport::verify(output, imports.accounts()->configPath()).isEmpty());
        report->refresh();imports.closeProject();QTRY_VERIFY(!report->busy());QVERIFY(!report->canExport());QCOMPARE(report->summary().value("count").toInt(),0);
    }
};
QTEST_MAIN(QmlReportTest)
#include "qmlreporttest.moc"
