#include "pointmatch/stationremotecheck/store/backendverificationstore.h"

#include <QCoreApplication>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <cstdio>

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"),
                                                 QStringLiteral("backend_store_test"));
    db.setDatabaseName(QStringLiteral(":memory:"));
    if (!db.open()) return 1;
    QSqlQuery query(db);
    query.exec(QStringLiteral("PRAGMA foreign_keys=ON"));
    query.exec(QStringLiteral("CREATE TABLE project(id INTEGER PRIMARY KEY)"));
    query.exec(QStringLiteral("INSERT INTO project(id) VALUES(1)"));

    BackendVerificationStore store;
    store.setDatabase(db);
    QString schemaError;if(!store.createTables(&schemaError)){std::printf("schema: %s\n",qPrintable(schemaError));return 1;}
    const int runId = store.beginRun(1);
    if (runId <= 0) return 2;
    const auto running=store.loadMetadata(runId);
    if(!running.startedAt.isValid() || running.finishedAt.isValid())return 9;

    MasterStationYxEvent master;
    master.ioa = 101;
    master.value = true;
    master.quality = 0;
    master.sourceTime = QDateTime::fromString(
        QStringLiteral("2026-08-25T10:00:00.100"), Qt::ISODateWithMs);
    master.receivedTime = master.sourceTime.addMSecs(20);
    if (!store.appendMasterEvent(runId, master)) return 3;

    BackendHistoryEventRecord history;
    history.seq = 1;
    history.time = master.sourceTime.addMSecs(5);
    history.object = QStringLiteral("1号断路器");
    history.action = QStringLiteral("SOE 由分到合");
    history.sourceLine = 476;
    history.evidence = {{"objectId","backend-point"},{"timeSource","SOURCE"},{"rawText",QStringLiteral("原始\t日志")}};
    if (!store.replaceHistoryEvents(runId, {history}, QStringLiteral("history.csv"))) return 4;

    BackendVerifyResult first;
    first.mappingId = 10; first.masterEventIndex = 0; first.backendEventIndex = 0;
    first.name = QStringLiteral("1号断路器"); first.ioa = 101; first.sent = QStringLiteral("合");
    first.sourceTime = master.sourceTime; first.receivedTime = master.receivedTime;
    first.backendTime = history.time; first.status = QStringLiteral("PASS");
    BackendVerifyResult repeated = first;
    repeated.masterEventIndex = 1;
    repeated.status = QStringLiteral("NOT_FOUND");
    if (!store.replaceResults(runId, {first, repeated})) return 5;
    if (!store.finishRun(runId)) return 6;
    const auto captured=store.loadMetadata(runId);
    if(captured.startedAt!=running.startedAt || !captured.finishedAt.isValid()
        || captured.finishedAt<captured.startedAt)return 10;

    const auto masters = store.loadMasterEvents(runId);
    const auto histories = store.loadHistoryEvents(runId);
    if(histories.size()!=1 || histories.first().sourceLine!=476 || histories.first().evidence!=history.evidence) return 8;
    const auto results = store.loadResults(runId);
    bool ok = masters.size() == 1 && histories.size() == 1 && results.size() == 2
        && store.sourceFile(runId) == QStringLiteral("history.csv")
        && masters.first().sourceTime == master.sourceTime
        && results.at(0).status == QStringLiteral("PASS")
        && results.at(1).status == QStringLiteral("NOT_FOUND");
    BackendVerificationContext context;context.sourceKind="STATION_SEQUENCE";context.sourceRunId="batch-1";
    context.operatorName=QStringLiteral("验收人");context.channels={0,1};context.expectedIoas={101};
    PointMappingRecord point;point.id=10;point.masterPointId=11;point.rcdPointId=12;point.rcdPointNo=101;point.rcdPointType=1;
    point.masterPointName=QStringLiteral("冻结主站名");point.bayId=3;point.bayName="间隔3";point.baySource="RCD";point.masterBayId=4;point.masterBayName="主站间隔4";context.mappings={point};context.basis={{"version",QStringLiteral("frozen")}};
    const int soe=store.beginSoeRun(1,context);ok=ok && soe>0;
    master.channel=1;master.typeId=30;master.cause=3;master.hasFullTimestamp=true;master.stage="动作";master.captureStartedAt=master.sourceTime.addMSecs(-10);
    ok=ok && store.appendMasterEvent(soe,master) && store.finishCapture(soe,true,QStringLiteral("完整结束"));
    first.channel=1;first.deltaMs=-5;first.hasDelta=true;first.timeQuality="CP56";first.stage="动作";
    ok=ok && store.replaceHistoryEvents(soe,{history},"soe.csv") && store.replaceResults(soe,{first},"SOE",.8,30,5);
    QString error;const auto frozen=store.loadSnapshot(soe,&error);
    ok=ok && error.isEmpty() && frozen.checkKind=="SOE" && frozen.context.sourceRunId=="batch-1"
        && frozen.context.mappings.first().masterPointName==point.masterPointName
        && frozen.context.mappings.first().bayId==3 && frozen.context.mappings.first().masterBayName=="主站间隔4" && frozen.context.channels==context.channels
        && frozen.context.expectedIoas==context.expectedIoas && frozen.toleranceMs==5 && frozen.windowSeconds==30
        && frozen.master.first().channel==1 && frozen.master.first().hasFullTimestamp && frozen.master.first().typeId==30 && frozen.master.first().captureStartedAt==master.captureStartedAt
        && frozen.results.first().hasDelta && frozen.results.first().deltaMs==-5 && frozen.results.first().stage=="动作"
        && store.relatedRunId(1,"STATION_SEQUENCE","batch-1")==soe && store.latestSoeRunId(1)==soe && store.latestLogRunId(1)==runId;
    const int firstCheck=frozen.checkRevisionId,firstHistory=frozen.historyRevisionId;
    auto failing=first;failing.status="SUSPECT";failing.note="新规则核对";
    ok=ok && store.replaceResults(soe,{failing},"SOE",1.0,20,0,QStringLiteral("第二验收人"));
    const auto rechecked=store.loadSnapshot(soe,&error);
    ok=ok && error.isEmpty() && rechecked.checkRevisions.size()==2 && rechecked.checkRevisionId!=firstCheck
        && rechecked.startedAt==frozen.startedAt && rechecked.finishedAt==frozen.finishedAt
        && rechecked.checkRevisions.first().results.first().status=="PASS"
        && rechecked.checkRevisions.last().operatorName==QStringLiteral("第二验收人")
        && rechecked.checkRevisions.last().toleranceMs==0;
    auto newHistory=history;newHistory.action="SOE 分";
    ok=ok && store.replaceHistoryEvents(soe,{newHistory},"new-soe.csv",true,"hash-2",QStringLiteral("日志导入人"));
    const auto newLog=store.loadSnapshot(soe,&error);
    ok=ok && error.isEmpty() && newLog.historyRevisions.size()==2 && newLog.checkRevisions.size()==2
        && newLog.historyRevisionId!=firstHistory && newLog.checkRevisionId==0 && newLog.results.isEmpty()
        && newLog.historyRevisions.first().events.first().action==history.action
        && newLog.sourceSha256=="hash-2";
    const auto historical=store.loadRevision(soe,firstCheck,&error);
    ok=ok && error.isEmpty() && historical.historyRevisionId==firstHistory && historical.results.first().status=="PASS"
        && historical.history.first().action==history.action && historical.checkRevisionId==firstCheck
        && historical.checkRevisions.size()==2 && historical.historyRevisions.size()==2;
    const auto logRevision=store.loadHistoryRevision(soe,firstHistory,&error);
    ok=ok && error.isEmpty() && logRevision.history.first().action==history.action && logRevision.results.isEmpty();
    store.loadRevision(runId,firstCheck,&error);ok=ok && !error.isEmpty();
    for(const auto &table:{"backend_master_yx_event","backend_history_revision","backend_history_event",
        "backend_check_revision","backend_verify_result","backend_lifecycle_event"}) {
        ok=ok && !query.exec(QString("UPDATE %1 SET id=id").arg(table));
        ok=ok && !query.exec(QString("DELETE FROM %1").arg(table));
    }
    ok=ok && !query.exec("UPDATE backend_verify_run SET context_json='{}' WHERE id="+QString::number(soe))
        && !query.exec("DELETE FROM backend_verify_run WHERE id="+QString::number(soe));
    // 新修订、明细与当前指针必须在同事务内收口；注入末端失败不能留下半个修订。
    ok=ok && query.exec("CREATE TRIGGER injected_backend_lifecycle BEFORE INSERT ON backend_lifecycle_event BEGIN SELECT RAISE(ABORT,'injected'); END");
    ok=ok && !store.replaceHistoryEvents(soe,{history},"bad.csv",true,"bad-hash","故障操作人");
    const auto rollback=store.loadSnapshot(soe,&error);
    ok=ok && error.isEmpty() && rollback.historyRevisionId==newLog.historyRevisionId
        && rollback.historyRevisions.size()==2 && rollback.checkRevisionId==0;
    ok=ok && query.exec("DROP TRIGGER injected_backend_lifecycle");
    auto renamed=context;renamed.mappings[0].masterPointName="changed";ok=ok && !store.matchesContext(soe,renamed);
    ok=ok && db.transaction() && store.resumeSoeRun(soe) && db.commit();
    ok=ok && store.appendMasterEvent(soe,master);
    const auto resumed=store.loadSnapshot(soe,&error);ok=ok && error.isEmpty() && resumed.state=="RUNNING"
        && resumed.master.size()==2 && resumed.results.isEmpty() && resumed.checkRevisions.size()==2
        && resumed.lifecycle.last().action=="RESUME";
    const auto oldPrefix=store.loadRevision(soe,firstCheck,&error);
    ok=ok && error.isEmpty() && oldPrefix.master.size()==1 && oldPrefix.allMaster.size()==2;
    ok=ok && store.finishCapture(soe,false,"interrupted") && !store.finishCapture(soe,true,"")
        && store.runState(soe)=="INTERRUPTED";
    QString protection;
    ok=ok && query.exec("SELECT sql FROM sqlite_master WHERE type='trigger' AND name='backend_master_yx_event_no_update'") && query.next();
    protection=query.value(0).toString();
    ok=ok && query.exec("DROP TRIGGER backend_master_yx_event_no_update")
        && query.exec("CREATE TRIGGER backend_master_yx_event_no_update BEFORE UPDATE ON backend_master_yx_event BEGIN SELECT 1; END")
        && !BackendVerificationStore::validateSchema(db,&error) && error.contains("backend_master_yx_event_no_update")
        && !store.createTables(&error) && store.beginRun(1)<0;
    ok=ok && query.exec("DROP TRIGGER backend_master_yx_event_no_update") && query.exec(protection)
        && BackendVerificationStore::validateSchema(db,&error);

    // A batch must preserve its frozen point membership and append atomically.
    BackendVerificationContext automatic;automatic.sourceKind="STATION_AUTO_YX";
    PointMappingRecord a;a.masterPointId=21;PointMappingRecord b;b.masterPointId=22;
    automatic.mappings={a,b};const int autoRun=store.beginRun(1,automatic);
    const QString firstJson=QStringLiteral("{\"masterId\":21,\"status\":\"PASS\"}");
    const QString secondJson=QStringLiteral("{\"masterId\":22,\"status\":\"SKIP\"}");
    const QString foreignJson=QStringLiteral("{\"masterId\":23,\"status\":\"PASS\"}");
    ok=ok && autoRun>0 && store.appendMasterEvents(autoRun,{master,master},&error)
        && store.appendAutomaticResults(autoRun,{firstJson,secondJson},"operator",&error) && error.isEmpty();
    const auto countResults=[&](){
        QSqlQuery count(db);count.prepare("SELECT COUNT(*) FROM backend_lifecycle_event WHERE run_id=? AND action='AUTO_RESULT'");
        count.addBindValue(autoRun);return count.exec() && count.next()?count.value(0).toInt():-1;
    };
    ok=ok && countResults()==2;
    QSqlQuery evidence(db);evidence.prepare("SELECT source_event_count,reason FROM backend_lifecycle_event WHERE run_id=? AND action='AUTO_RESULT' ORDER BY id");
    evidence.addBindValue(autoRun);
    ok=ok && evidence.exec() && evidence.next() && evidence.value(0).toInt()==2 && evidence.value(1).toString()==firstJson
        && evidence.next() && evidence.value(0).toInt()==2 && evidence.value(1).toString()==secondJson && !evidence.next();
    for(const auto &bad:{foreignJson,QStringLiteral("{}"),QStringLiteral("not-json")}){
        ok=ok && !store.appendAutomaticResults(autoRun,{firstJson,bad},"operator",&error)
            && !error.isEmpty() && countResults()==2;
    }
    ok=ok && store.appendAutomaticResults(autoRun,{},"operator",&error) && error.isEmpty() && countResults()==2;
    ok=ok && query.exec("CREATE TRIGGER injected_auto_result BEFORE INSERT ON backend_lifecycle_event WHEN NEW.action='AUTO_RESULT' AND NEW.reason LIKE '%\"masterId\":22%' BEGIN SELECT RAISE(ABORT,'injected result failure'); END")
        && !store.appendAutomaticResults(autoRun,{firstJson,secondJson},"operator",&error)
        && error.contains("injected result failure") && countResults()==2
        && query.exec("DROP TRIGGER injected_auto_result");
    ok=ok && !store.appendMasterEvents(-1,{master},&error) && error.contains("FOREIGN KEY")
        && store.loadMasterEvents(autoRun).size()==2;
    ok=ok && query.exec("CREATE TRIGGER injected_capture_finish BEFORE INSERT ON backend_lifecycle_event WHEN NEW.action='INTERRUPT' BEGIN SELECT RAISE(ABORT,'injected finish failure'); END")
        && !store.finishCapture(autoRun,false,"stopped","operator",&error)
        && error.contains("injected finish failure") && store.runState(autoRun)=="RUNNING"
        && query.exec("DROP TRIGGER injected_capture_finish");
    ok=ok && store.appendAutomaticResult(autoRun,firstJson,"operator") && countResults()==3
        && store.finishCapture(autoRun,false,"stopped")
        && !store.appendAutomaticResults(autoRun,{secondJson},"operator",&error)
        && !error.isEmpty() && countResults()==3;
    std::printf("%s\n", ok ? "ALL PASS" : "FAIL");
    return ok ? 0 : 7;
}
