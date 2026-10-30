#include "projectdata/pointtypes.h"
#include "pointmatch/masterstationpointmatch/store/masterstationpointmatchstore.h"

#include <QCoreApplication>
#include <QDebug>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTimeZone>
#include <QTemporaryDir>
#include <QFile>
#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include "pointmatch/masterstationpointmatch/store/masterstationrepository.h"
#include "store/metadata/projectstore.h"
#include "store/pointdata/iedstore.h"
#include "store/pointdata/pointtablestore.h"
#include "store/pointdata/mappingstore.h"
#include "store/configuration/channelconfigstore.h"

namespace {
bool require(bool condition, const char *message)
{
    if (!condition)
        qCritical() << message;
    return condition;
}
bool lifecycleContract(QSqlDatabase db, MasterStationPointMatchStore &store)
{
    bool ok=true;
    const QJsonObject basis{{"files",QJsonArray{QJsonObject{{"version","1"},{"hash","frozen"}}}}};
    const QVector<MasterStationTaskPoint> points{{11,1001,1,"原点名","IED1","IED1/point",7,0,{}},
        {12,1002,2,"未收到点",{},{},0,0,"未建立可执行路由"}};
    const auto runId=store.beginRun(1,basis,points,"首验员");
    const auto run=store.loadRun(runId);
    ok &= require(run.isValid() && !run.taskId.isEmpty() && run.operatorName=="首验员"
        && run.points.size()==2 && run.basis==basis && run.lastSequence==0,"任务应冻结全部点、身份与依据");
    MasterStationPointMatchResult r;
    r.sequence=1;r.masterPointId=11;r.ioa=1001;r.pointType=1;r.pointName="原点名";r.status="UPDATE_FAILED";
    ok &= require(store.saveResult(runId,1,r),"任务应保存失败样本作为重试依据");
    ok &= require(!store.saveResult(runId,1,r),"重复序号不能覆盖既有结果");
    auto wrongIdentity = r; wrongIdentity.sequence = 2; wrongIdentity.pointType = 2;
    ok &= require(!store.saveResult(runId,1,wrongIdentity),"冻结身份查询必须同时匹配点类型");
    wrongIdentity.pointType = 1; wrongIdentity.ioa = 1002;
    ok &= require(!store.saveResult(runId,1,wrongIdentity),"冻结身份查询必须同时匹配 IOA");
    wrongIdentity.ioa = 1001;
    ok &= require(!store.saveResult(runId,2,wrongIdentity),"运行状态查询必须保持工程身份限制");
    auto unidentified=r;unidentified.sequence=2;unidentified.masterPointId=0;unidentified.status="UPDATED";
    ok &= require(!store.saveResult(runId,1,unidentified),"缺少点身份的成功结果不得落入冻结任务或报告兜底");
    unidentified.status="SEND_FAILED";
    ok &= require(!store.saveResult(runId,1,unidentified),"缺少点身份的可重发失败样本不得伪装成正式结果");
    unidentified.status="UNMAPPED";unidentified.retryOfSequence=1;
    ok &= require(!store.saveResult(runId,1,unidentified),"缺少点身份的审计事件不能带重试引用");
    auto outside=r;outside.sequence=2;outside.masterPointId=99;
    ok &= require(!store.saveResult(runId,1,outside),"冻结范围外的已知点不得写入任务");
    ok &= require(store.finishRun(runId,"INTERRUPTED","首验员"),"任务应中断并写生命周期");
    auto endedResult = r; endedResult.sequence = 2;
    ok &= require(!store.saveResult(runId,1,endedResult),"结束任务不能通过轻量结果写入口追加样本");
    auto changed=basis;changed["version"]=2;QString error;
    ok &= require(!store.resumeRun(runId,changed,"继验员",&error) && !error.isEmpty(),"依据变化必须拒绝继验");
    ok &= require(store.resumeRun(runId,basis,"继验员",&error),"未变化任务应沿用原运行继验");
    r.sequence=2;r.retryOfSequence=9;
    ok &= require(!store.saveResult(runId,1,r),"重试不得引用未来或不存在的样本");
    r.retryOfSequence=1;r.masterPointId=12;
    ok &= require(!store.saveResult(runId,1,r),"重试不得借用其他点的样本证据");
    r.masterPointId=11;r.status="UPDATED";
    ok &= require(store.saveResult(runId,1,r),"显式重试应追加新序号并关联原样本");
    ok &= require(store.finishRun(runId,"COMPLETED","继验员"),"任务完成应保存继验人审计");
    const auto completed=store.loadRun(runId);const auto events=store.loadEvents(runId);const auto results=store.loadResults(runId);
    ok &= require(completed.id==runId && completed.operatorName=="首验员" && completed.points[0].pointName=="原点名"
        && completed.lastSequence==2 && results.size()==2 && results[1].retryOfSequence==1,"继验保留原任务、原点集、原身份和完整新旧结果");
    ok &= require(events.size()==4 && events[0].action=="START" && events[1].action=="INTERRUPTED"
        && events[2].action=="RESUME" && events[2].operatorName=="继验员" && events[2].sequence==1
        && events[3].action=="COMPLETED" && events[3].operatorName=="继验员" && events[3].sequence==2,
        "生命周期应按原运行追加并记录实际操作员与最近结果序号");
    ok &= require(!store.resumeRun(runId,basis,"继验员",&error),"已完成任务不能再次继验");
    QSqlQuery q(db);
    for(const auto &table:{"master_station_task_point","master_station_task_event","master_station_point_match_result"}) {
        ok &= require(!q.exec(QString("DELETE FROM %1 WHERE run_id=%2").arg(table).arg(runId)),"任务证据禁止删除");
        ok &= require(!q.exec(QString("UPDATE %1 SET run_id=%2 WHERE run_id=%2").arg(table).arg(runId)),"任务证据禁止修改");
    }
    ok &= require(!q.exec(QString("UPDATE master_station_point_match_run SET basis_json='{}' WHERE id=%1").arg(runId)),"任务冻结依据不可修改");
    ok &= require(!q.exec(QString("DELETE FROM master_station_point_match_run WHERE id=%1").arg(runId)),"任务运行不可删除");
    const auto runCount=store.loadRunSummaries(1).size();
    auto duplicate=points;duplicate.append(points[0]);
    ok &= require(store.beginRun(1,basis,duplicate,"操作员")==0 && store.loadRunSummaries(1).size()==runCount,
        "冻结点重复时应原子回滚运行与已写点集");
    const int abandoned=store.beginRun(1,basis,points,"上次操作员");
    auto outsideAudit=r;outsideAudit.sequence=1;outsideAudit.retryOfSequence=0;outsideAudit.masterPointId=99;outsideAudit.status="OUT_OF_SCOPE";
    ok &= require(store.saveResult(abandoned,1,outsideAudit),"范围外104样本应保留为非派发审计");
    outsideAudit.sequence=2;outsideAudit.retryOfSequence=1;
    ok &= require(!store.saveResult(abandoned,1,outsideAudit),"范围外审计样本不得显式重试");
    ok &= require(!store.appendEvent(abandoned,{"PAUSE","操作员",2,QDateTime::currentDateTimeUtc(),"未来序号"}),
        "生命周期不得关联尚未保存的未来样本");
    ok &= require(store.appendEvent(abandoned,{"PAUSE","操作员",1,QDateTime::currentDateTimeUtc(),"已保存样本"}),
        "生命周期可关联该任务已经保存的样本");
    const auto before=store.loadEvents(abandoned);
    store.loadRunSummaries(1);store.loadRun(abandoned);
    ok &= require(store.loadEvents(abandoned).size()==before.size() && store.loadRun(abandoned).state=="RUNNING","读取历史不得恢复或改写运行");
    ok &= require(store.recoverInterruptedRuns(1,"检测员"),"显式启动写入应检测遗留任务");
    const auto recovered=store.loadRun(abandoned);const auto audit=store.loadEvents(abandoned);
    ok &= require(recovered.state=="INTERRUPTED" && !recovered.finishedAt.isValid() && audit.size()==before.size()+1
        && audit.last().action=="RECOVERED" && audit.last().operatorName=="检测员" && audit.last().timestamp.isValid()
        && audit.last().reason.contains("实际中断时间未知"),"遗留检测时间只能记审计，不得冒充真实中断时间");
    return ok;
}
bool lightweightSummaryContract(QSqlDatabase db, MasterStationPointMatchStore &store)
{
    bool ok = true;
    const QJsonObject basis{{"largeEvidence", QString(100000, QLatin1Char('x'))}};
    const QVector<MasterStationTaskPoint> points{
        {21, 2001, PointType::YX, "普通点", "IED1", "IED1/point", 0, 0, {}},
        {22, 2002, PointType::YX, "恢复点", "IED1", "Gate.LD0.IED1.netAErr", 0, 0, {}},
        {23, 2003, PointType::YX, "错误 Gate", "IED1", "Gate.LD0.IED1.notAnAction", 0, 0, {}}};
    const int id = store.beginRun(1, basis, points, "摘要操作员");
    ok &= require(id > 0, "应创建包含大依据和 Gate 范围的任务");
    const auto full = store.loadRun(id);
    const auto status = store.loadRunStatus(id);
    ok &= require(status.id == id && status.taskId == full.taskId && status.startedAt == full.startedAt
        && status.operatorName == full.operatorName && status.state == "RUNNING" && status.lastSequence == 0,
        "轻量回执必须保留完整任务的运行身份和状态");
    const auto summaries = store.loadRunSummaries(1);
    ok &= require(!summaries.isEmpty() && summaries.first().id == id
        && summaries.first().pointCount == 3 && summaries.first().hasFrozenBasis
        && summaries.first().communicationPointIds == QSet<int>{22},
        "历史摘要保留总点数及有效 Gate 身份，不保存全部普通点身份");
    const auto summarized = summarizeMasterStationRun(full);
    ok &= require(summarized.communicationPointIds == summaries.first().communicationPointIds
        && summarized.pointCount == summaries.first().pointCount,
        "从选中任务转换的摘要与 Store 读取摘要必须一致");
    MasterStationPointMatchResult unknown;
    unknown.sequence = 1; unknown.ioa = 9999; unknown.pointType = PointType::YX; unknown.status = "UNMAPPED";
    ok &= require(store.saveResult(id, 1, unknown), "无唯一身份的非派发审计仍应保存");
    auto frozen = unknown; frozen.sequence = 2; frozen.masterPointId = 21; frozen.ioa = 2001; frozen.status = "UPDATED";
    ok &= require(store.saveResult(id, 1, frozen) && store.loadRunStatus(id).lastSequence == 2,
        "轻量回执序号必须来自实际追加样本");
    ok &= require(store.finishRun(id, "INTERRUPTED", "摘要操作员")
        && store.loadRunStatus(id).state == "INTERRUPTED", "轻量结束保留真实终态");
    QString error;
    ok &= require(store.resumeRun(id, basis, "继验员", &error), "摘要读取不得损失完整冻结依据或影响继验");
    const auto restored = store.loadRun(id);
    ok &= require(restored.basis == basis && restored.points.size() == points.size()
        && restored.operatorName == "摘要操作员" && restored.lastSequence == 2,
        "选中任务仍恢复完整依据、点集和原操作员");
    QSqlQuery query(db);
    ok &= require(query.exec("DROP TRIGGER master_station_task_point_no_update"), "应构造保护失效");
    error.clear();
    ok &= require(!store.loadRunStatus(id, &error).isValid() && !error.isEmpty()
        && !store.saveResult(id, 1, frozen), "轻量路径不能绕过冻结证据保护校验");
    error.clear();
    ok &= require(store.createTables(&error), "应恢复任务证据保护");
    return ok;
}
bool missingSchemaContract()
{
    auto db=QSqlDatabase::addDatabase("QSQLITE","station-task-old-schema-test");
    db.setDatabaseName(":memory:");
    bool ok=require(db.open(),"旧结构诊断数据库应打开");
    QSqlQuery q(db);ok &= require(q.exec("CREATE TABLE master_station_point_match_run(id INTEGER PRIMARY KEY)"),"应构造缺字段结构");
    MasterStationPointMatchStore store;store.setDatabase(db);QString error;
    ok &= require(!store.createTables(&error) && error.contains("task_id") && !db.tables().contains("master_station_task_point"),
        "缺当前字段的库应明确拒绝且不补列或创建半套任务结构");
    error.clear();store.loadLatestRun(1,&error);
    ok &= require(error.contains("task_id") && db.tables().size()==1,"只读加载应诊断缺字段，不执行建表");
    return ok;
}
bool protectionSchemaContract()
{
    auto db=QSqlDatabase::addDatabase("QSQLITE","station-task-trigger-test");
    db.setDatabaseName(":memory:");
    bool ok=require(db.open(),"保护触发器测试库应打开");
    QSqlQuery q(db);ok &= require(q.exec("CREATE TABLE project(id INTEGER PRIMARY KEY)") && q.exec("INSERT INTO project(id) VALUES(1)"),"保护触发器测试工程表应创建");
    MasterStationPointMatchStore store;store.setDatabase(db);QString error;
    ok &= require(store.createTables(&error),"新库应允许先创建字段再验证全部保护触发器");
    const auto runId=store.beginRun(1);
    ok &= require(runId>0,"完整保护下应允许创建运行");
    const QStringList triggers{"master_station_run_basis_immutable","master_station_run_no_delete",
        "master_station_task_point_no_update","master_station_task_point_no_delete",
        "master_station_task_event_no_update","master_station_task_event_no_delete",
        "master_station_point_match_result_no_update","master_station_point_match_result_no_delete"};
    for(const auto &trigger:triggers) {
        ok &= require(q.exec("DROP TRIGGER "+trigger),"应逐项构造保护缺失");
        ok &= require(!MasterStationPointMatchStore::validateSchema(db,&error) && error.contains(trigger),"每个保护触发器缺失均应明确拒绝准入");
        ok &= require(!store.appendEvent(runId,{"PROBE","操作员",0,QDateTime::currentDateTimeUtc(),{}}),"保护缺失时不能通过直接审计写入口绕过校验");
        error.clear();store.loadLatestRun(1,&error);
        ok &= require(error.contains(trigger),"只读加载不得默默恢复缺失的保护");
        ok &= require(store.createTables(&error),"显式当前结构初始化应能建立缺失保护");
    }
    ok &= require(q.exec("DROP TRIGGER master_station_task_event_no_update")
        && q.exec("CREATE TRIGGER master_station_task_event_no_update BEFORE UPDATE ON master_station_task_event WHEN 0 BEGIN SELECT 1; END"),"应构造同名无效保护触发器");
    ok &= require(!MasterStationPointMatchStore::validateSchema(db,&error)
        && !store.createTables(&error) && error.contains("master_station_task_event_no_update"),"同名触发器必须具有当前保护定义，不能仅凭名称通过");
    return ok;
}
bool repositoryContract()
{
    QTemporaryDir directory;
    auto db=QSqlDatabase::addDatabase("QSQLITE","station-task-repository-test");
    db.setDatabaseName(directory.filePath("project.db"));
    bool ok=require(db.open(),"任务集成数据库应打开");
    ProjectStore project;project.setDatabase(db);project.createTables();
    IedStore ieds;ieds.setDatabase(db);
    PointTableStore points;points.setDatabase(db);
    MappingStore mappings;mappings.setDatabase(db);
    ChannelConfigStore channels;channels.setDatabase(db);
    MasterStationPointMatchStore store;store.setDatabase(db);
    ok &= require(ieds.createTables() && points.createTables() && mappings.createTables() && channels.createTables() && store.createTables(),"任务集成当前表结构应创建");
    QSqlQuery q(db);
    ok &= require(q.exec("INSERT INTO project(id,name,point_match_mode) VALUES(1,'任务工程','master_station_point_match')"),"任务集成工程应创建");
    const auto iedId=ieds.saveIED("IED1","","","AP1","192.0.2.10");
    const auto scdId=ieds.saveScdPoint(1,iedId,"Ind","普通输入",1,"ST","LD0","GGIO","1","Ind","stVal","IED1LD0/GGIO1$ST$Ind$stVal","IED1");
    const auto rcdId=points.saveRcdPoint(1,1,7,1,"普通输出","","","IED1LD0/GGIO1$ST$Ind$stVal",0,true,"");
    const auto masterId=points.saveMasterPoint(1,7,"冻结主站点","",1,500,1);
    ok &= require(mappings.savePointMapping(1,scdId,rcdId,masterId,0,1,"AUTO")>0,"普通任务路由应创建");
    const auto gateId=points.saveRcdPoint(1,2,8,1,"A网通信","","","Gate.LD0.IED1.netErr",0,true,"");
    const auto gateMaster=points.saveMasterPoint(1,8,"A网通信主站点","",1,501,1);
    ok &= require(mappings.savePointMapping(1,0,gateId,gateMaster,0,0,"UNMAPPED")>0,
                  "导入网关点应保留没有SCD叶子的主站/RCD关联");
    points.saveRcdPoint(1,3,9,1,"不支持引用","","","RTU/Alarm",0,true,"");
    points.saveMasterPoint(1,9,"其他未映射点","",1,502,1);
    points.saveRcdPoint(1,4,10,1,"负极性通信","","","Gate.LD0.IED1.netBErr",1,true,"");
    points.saveMasterPoint(1,10,"负极性通信点","",1,503,1);
    points.saveRcdPoint(1,5,11,1,"缺IED通信","","","Gate.LD0.MISSING.netAErr",0,true,"");
    points.saveMasterPoint(1,11,"缺IED通信点","",1,504,1);
    const auto alternateScd=ieds.saveScdPoint(1,iedId,"Other","另一输入",1,"ST","LD0","GGIO","1","Other","stVal","IED1LD0/GGIO1$ST$Other$stVal","IED1");
    const auto compositeRcd=points.saveRcdPoint(1,6,12,1,"合成输出","","","NULL",0,true,"");
    const auto memberA=points.saveRcdMergedMember(1,compositeRcd,1,"IED1LD0/GGIO1$ST$Ind$stVal",false,"子A","A");
    const auto memberB=points.saveRcdMergedMember(1,compositeRcd,2,"IED1LD0/GGIO1$ST$Other$stVal",false,"子B","B");
    const auto compositeMaster=points.saveMasterPoint(1,12,"合成主站点","",1,505,1);
    ok &= require(alternateScd>0 && memberA>0 && memberB>0
        && mappings.savePointMapping(1,scdId,compositeRcd,compositeMaster,0,1,"AUTO")>0,"应建立可切换的合成子信号路由");
    Iec104Config config;config.remoteIp="192.0.2.20";config.channels={{"192.0.2.20",true}};
    ok &= require(channels.saveIec104Config(1,config),"任务104配置应保存");
    Protocol61850Config mms;mms.selectedIeds={"IED1"};mms.dualNetworkEnabled=true;mms.netcard="netA";mms.netcardB="netB";
    ok &= require(channels.saveProtocol61850Config(1,mms),"任务双网配置应保存");
    const auto path=directory.filePath("basis.scd");
    {QFile file(path);ok &= require(file.open(QIODevice::WriteOnly) && file.write("original")==8,"任务输入快照应保存");}
    ok &= require(project.saveProjectFile(1,"1","basis.scd",path,8,QString::fromLatin1(QCryptographicHash::hash(QByteArray("original"),QCryptographicHash::Md5).toHex()))>0,"任务文件版本应登记");
    const auto snapshot=MasterStationRepository::read(directory.path());
    ok &= require(snapshot.error.isEmpty() && snapshot.taskPoints.size()==6 && !snapshot.basis.isEmpty(),"任务读取应生成完整稳定冻结基准");
    ok &= require(snapshot.receiveIoaOffset == 0
        && !snapshot.basis.value("104").toObject().contains("receiveIoaOffset"),
        "默认零偏移应兼容既有冻结依据");
    ok &= require(!snapshot.basis.value("104").toObject().contains("commonAddressSize"),
        "默认两字节公共地址应兼容既有冻结依据");
    auto directMms = mms;
    directMms.dualNetworkEnabled = false;
    directMms.localIp = "198.51.100.2"; directMms.localMask = "255.255.255.0";
    directMms.localGateway = "198.51.100.1";
    QJsonObject direct{{"mode", "direct"}, {"directCarrier", QJsonObject{
        {"leg", "A"}, {"interface", "direct0"}, {"ip", "192.0.2.2"}, {"mask", "255.255.255.0"}}}};
    const auto saveDirect = [&] {
        directMms.receiverNetworkJson = QString::fromUtf8(QJsonDocument(direct).toJson(QJsonDocument::Compact));
        return channels.saveProtocol61850Config(1, directMms);
    };
    ok &= require(saveDirect(), "直连承载网卡依据应保存");
    const auto directSnapshot = MasterStationRepository::read(directory.path());
    const auto directBasis = directSnapshot.basis.value("61850").toObject();
    ok &= require(directSnapshot.error.isEmpty() && directBasis.value("interfaceA").toString() == "direct0"
        && directBasis.value("ipA").toString() == "192.0.2.2"
        && directBasis.value("maskA").toString() == "255.255.255.0"
        && directBasis.value("gatewayA").toString().isEmpty(), "任务依据应记录实际直连 A 网地址而非交换机设置");
    auto carrier = direct.value("directCarrier").toObject();
    carrier["ip"] = "192.0.2.3"; direct["directCarrier"] = carrier;
    ok &= require(saveDirect() && MasterStationRepository::read(directory.path()).basis != directSnapshot.basis,
        "直连承载地址变化应改变任务依据");
    directMms.netType = "B"; carrier["leg"] = "B"; direct["directCarrier"] = carrier;
    ok &= require(saveDirect(), "B 网直连承载依据应保存");
    const auto directB = MasterStationRepository::read(directory.path()).basis.value("61850").toObject();
    ok &= require(directB.value("interfaceB").toString() == "direct0" && directB.value("ipB").toString() == "192.0.2.3"
        && directB.value("maskB").toString() == "255.255.255.0", "B 网任务依据应记录实际直连地址");
    direct.remove("directCarrier");
    ok &= require(saveDirect() && MasterStationRepository::read(directory.path()).error.contains("承载网卡依据"),
        "缺失直连承载依据时应拒绝生成误导性任务依据");
    ok &= require(channels.saveProtocol61850Config(1, mms) && MasterStationRepository::read(directory.path()).basis == snapshot.basis,
        "切回交换机后任务依据应保持原配置");
    bool gate=false,invalidGate=false;
    for(const auto &route:snapshot.routes) {
        gate |= route.communicationControl && route.mapping.masterPointId==gateMaster && route.mapping.rcdPointId==gateId
            && route.mapping.scdPointId==0 && route.mapping.scdReference=="Gate.LD0.IED1.netErr"
            && isMasterStationRouteExecutable(route,1);
        invalidGate |= route.communicationControl && route.mapping.masterPointId!=gateMaster;
    }
    ok &= require(gate && !invalidGate,"导入的未映射网关点在目标有效时可执行，其他网关点仍拒绝");
    MasterStationWrite begin;begin.begin=true;begin.basis=snapshot.basis;begin.taskPoints={snapshot.taskPoints[0]};begin.operatorName="任务操作员";
    const auto started=MasterStationRepository::write(directory.path(),begin);
    ok &= require(started.error.isEmpty() && started.run.points.size()==1,"任务开始应只冻结选择范围");
    MasterStationWrite write;write.runId=started.runId;write.operatorName="任务操作员";
    MasterStationPointMatchResult r;r.sequence=1;r.masterPointId=masterId;r.ioa=500;r.pointType=1;r.pointName="冻结主站点";r.status="UPDATED";
    write.results={r};write.finishState="INTERRUPTED";
    const auto written = MasterStationRepository::write(directory.path(),write);
    ok &= require(written.error.isEmpty() && !written.run.isValid()
        && written.status.id == started.runId && written.status.state == "INTERRUPTED"
        && written.status.lastSequence == 1 && written.events.isEmpty(),
        "任务结果与中断应原子写入，普通保存只返回轻量状态而非完整依据及生命周期");
    MasterStationWrite resume;resume.resume=true;resume.runId=started.runId;resume.operatorName="继验操作员";resume.basis=snapshot.basis;
    const auto moved=path+".held";
    ok &= require(QFile::rename(path,moved),"应构造已登记输入文件不可读");
    const auto missing=MasterStationRepository::read(directory.path(),started.runId);
    ok &= require(missing.error.isEmpty() && missing.latestRun.isValid() && missing.results.size()==1,
        "当前输入文件不可读不应阻止历史任务与结果读取");
    auto unreadableBegin=begin;unreadableBegin.basis=missing.basis;
    ok &= require(MasterStationRepository::write(directory.path(),unreadableBegin).rejected,
        "双方均不可读且基准相等时也必须拒绝新任务");
    resume.basis=missing.basis;
    ok &= require(MasterStationRepository::write(directory.path(),resume).rejected,
        "已登记输入文件不可读时必须拒绝继验且保留原任务");
    ok &= require(QFile::rename(moved,path),"应恢复输入文件后继续正常版本验证");
    config.asdu=2;channels.saveIec104Config(1,config);
    resume.basis=MasterStationRepository::read(directory.path()).basis;
    ok &= require(!MasterStationRepository::write(directory.path(),resume).error.isEmpty(),"通道依据变化不得沿用原任务");
    config.asdu=1;channels.saveIec104Config(1,config);
    config.receiveIoaOffset=1;
    ok &= require(channels.saveIec104Config(1,config),"应保存接收 IOA 偏移");
    const auto offsetSnapshot=MasterStationRepository::read(directory.path());
    ok &= require(offsetSnapshot.error.isEmpty() && offsetSnapshot.receiveIoaOffset == 1
        && offsetSnapshot.basis.value("104").toObject().value("receiveIoaOffset").toInt() == 1,
        "读取快照和冻结依据应包含已保存的接收偏移");
    resume.basis=offsetSnapshot.basis;
    ok &= require(MasterStationRepository::write(directory.path(),resume).rejected,
        "接收偏移变化必须拒绝使用旧任务继验");
    config.receiveIoaOffset=0;
    ok &= require(channels.saveIec104Config(1,config),"应恢复接收 IOA 偏移");
    ok &= require(MasterStationRepository::read(directory.path()).basis == snapshot.basis,
        "恢复零偏移后应还原冻结依据");
    config.commonAddressSize=1;
    ok &= require(channels.saveIec104Config(1,config),"应保存单字节公共地址配置");
    const auto singleCaSnapshot=MasterStationRepository::read(directory.path());
    ok &= require(singleCaSnapshot.error.isEmpty()
        && singleCaSnapshot.basis.value("104").toObject().value("commonAddressSize").toInt() == 1,
        "单字节公共地址应写入冻结依据");
    resume.basis=singleCaSnapshot.basis;
    ok &= require(MasterStationRepository::write(directory.path(),resume).rejected,
        "公共地址长度变化必须拒绝使用旧任务继验");
    config.commonAddressSize=2;
    ok &= require(channels.saveIec104Config(1,config)
        && MasterStationRepository::read(directory.path()).basis == snapshot.basis,
        "恢复默认公共地址长度后应还原冻结依据");
    ok &= require(q.exec("UPDATE project_file SET version='2'"),"应构造文件版本变化");
    resume.basis=MasterStationRepository::read(directory.path()).basis;
    auto rejected=MasterStationRepository::write(directory.path(),resume);
    ok &= require(rejected.rejected && !rejected.error.isEmpty(),"文件版本变化应以业务拒绝阻止继验");
    ok &= require(q.exec("UPDATE project_file SET version='1'"),"应恢复文件版本");
    ok &= require(q.exec("UPDATE point_mapping SET mapping_status='MANUAL'"),"应构造映射确认状态变化");
    resume.basis=MasterStationRepository::read(directory.path()).basis;
    ok &= require(MasterStationRepository::write(directory.path(),resume).rejected,"映射变化应拒绝继验");
    ok &= require(q.exec("UPDATE point_mapping SET mapping_status='AUTO'"),"应恢复映射状态");
    q.prepare("UPDATE point_mapping SET mapping_status='UNMAPPED' WHERE rcd_point_id=?");
    q.addBindValue(gateId);
    ok &= require(q.exec(), "恢复导入网关点没有SCD关联的状态");
    ok &= require(store.selectChild(1,compositeMaster,memberB),"应切换合成目标子信号");
    resume.basis=MasterStationRepository::read(directory.path()).basis;
    ok &= require(MasterStationRepository::write(directory.path(),resume).rejected,"所选子信号变化应拒绝继验");
    ok &= require(store.selectChild(1,compositeMaster,0),"应恢复默认子信号");
    mms.selectedIeds.clear();channels.saveProtocol61850Config(1,mms);
    resume.basis=MasterStationRepository::read(directory.path()).basis;
    ok &= require(MasterStationRepository::write(directory.path(),resume).rejected,"IED模拟范围变化应拒绝继验");
    mms.selectedIeds={"IED1"};channels.saveProtocol61850Config(1,mms);
    {QFile file(path);ok &= require(file.open(QIODevice::WriteOnly) && file.write("modified")==8,"应构造离线文件内容变化");}
    const auto modified=MasterStationRepository::read(directory.path());
    resume.basis=modified.basis;
    ok &= require(!MasterStationRepository::write(directory.path(),resume).error.isEmpty(),"同版本文件被离线改写时应拒绝继验");
    auto modifiedBegin=begin;modifiedBegin.basis=modified.basis;modifiedBegin.taskPoints={modified.taskPoints[0]};
    const auto mismatch=MasterStationRepository::write(directory.path(),modifiedBegin);
    ok &= require(mismatch.rejected && mismatch.error.contains("登记摘要不一致"),
        "离线改写已登记副本后新任务也必须拒绝，不能冻结新文件摘要配旧SQL数据");
    {QFile file(path);ok &= require(file.open(QIODevice::WriteOnly) && file.write("original")==8,"应恢复原文件内容");}
    resume.basis=MasterStationRepository::read(directory.path()).basis;
    const auto resumed=MasterStationRepository::write(directory.path(),resume);
    ok &= require(resumed.error.isEmpty() && resumed.runId==started.runId && resumed.run.lastSequence==1
        && resumed.run.operatorName=="任务操作员","依据恢复后继验原任务并保留原序号和操作员");
    write.results[0].sequence=2;write.results[0].retryOfSequence=1;write.finishState="STOPPED";
    ok &= require(MasterStationRepository::write(directory.path(),write).error.isEmpty(),"继验结果序号应继续且保存重试引用");
    ok &= require(q.exec("UPDATE master_point SET name='当前改名'"),"工程点表可在任务结束后变化");
    const auto history=MasterStationRepository::read(directory.path(),started.runId);
    ok &= require(history.error.isEmpty() && history.latestRun.points[0].pointName=="冻结主站点"
        && history.results.size()==2 && history.events.size()==4,"历史任务选读应保留原点集与完整生命周期和结果");
    auto stale=begin;
    ok &= require(!MasterStationRepository::write(directory.path(),stale).error.isEmpty(),"旧候选快照不得创建新任务");
    const auto current=MasterStationRepository::read(directory.path());begin.basis=current.basis;begin.taskPoints=current.taskPoints;
    const auto newer=MasterStationRepository::write(directory.path(),begin);
    ok &= require(newer.error.isEmpty() && newer.runId>started.runId && newer.run.taskId!=started.run.taskId,"新任务应使用独立标识");
    const auto older=MasterStationRepository::read(directory.path(),started.runId);
    ok &= require(older.runs.size()==2 && older.latestRun.id==started.runId && older.latestRun.points[0].pointName=="冻结主站点","选中旧任务不得被最近任务替换");
    ok &= require(older.runs.first().pointCount == 6 && older.runs.first().hasFrozenBasis
        && older.runs.first().communicationPointIds == QSet<int>{gateMaster},
        "工程历史列表只保留摘要和 Gate 恢复范围，完整点集只来自选中任务");
    return ok;
}
}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"),
                                                 QStringLiteral("masterstation-store-test"));
    db.setDatabaseName(QStringLiteral(":memory:"));
    bool ok = require(db.open(), "临时数据库应可打开");
    QSqlQuery schema(db);
    ok &= require(schema.exec("CREATE TABLE project(id INTEGER PRIMARY KEY)"),
                  "工程表应可创建");
    ok &= require(schema.exec("INSERT INTO project(id) VALUES(1)"),
                  "测试工程应可创建");

    MasterStationPointMatchStore store;
    store.setDatabase(db);
    store.createTables();
    const int runId = store.beginRun(1);
    ok &= require(runId > 0, "应创建运行记录");
    ok &= require(!schema.exec(QString("UPDATE master_station_point_match_run SET id=id+1000 WHERE id=%1").arg(runId)),
                  "尚无点事件的任务也不得改变原运行身份");
    ok &= require(store.loadResults(runId).isEmpty()&&store.loadRun(runId).id==runId,
                  "拒绝身份修改后空任务仍按原ID读取");
    const auto activeRun = store.loadLatestRun(1);
    ok &= require(activeRun.startedAt.isValid() && activeRun.startedAt.timeSpec() == Qt::UTC
                      && !activeRun.finishedAt.isValid(),
                  "活动运行开始时间解释为 UTC，尚未结束时不虚构结束时间");

    MasterStationPointMatchResult input;
    input.sequence = 1;
    input.mappingId = 7;
    input.masterPointId = 11;
    input.childMemberId = 12;
    input.ioa = 1001;
    input.pointType = PointType::YX;
    input.pointName = QStringLiteral("测试遥信");
    input.iedName = QStringLiteral("IED1");
    input.reference = QStringLiteral("IED1LD0/LLN0.Alm.stVal");
    input.receivedValue = QStringLiteral("1");
    input.convertedValue = QStringLiteral("1");
    input.quality = 0x80;
    input.timestamp = QDateTime::currentDateTime().addSecs(-1);
    input.status = QStringLiteral("UPDATED");
    ok &= require(store.saveResult(runId, 1, input), "点级结果应可保存");
    auto forgedOutside=input;forgedOutside.sequence=2;forgedOutside.retryOfSequence=1;forgedOutside.status="OUT_OF_SCOPE";
    ok &= require(!store.saveResult(runId,1,forgedOutside),"即使兼容无冻结点集运行，范围外审计也不能带重试引用");
    ok &= require(store.finishRun(runId, QStringLiteral("STOPPED")), "运行应可结束");

    const auto run = store.loadLatestRun(1);
    ok &= require(run.id == runId && run.state == QStringLiteral("STOPPED")
                      && run.startedAt.isValid() && run.finishedAt.isValid(),
                  "最近运行摘要应保留开始、结束时间和结束状态");
    ok &= require(run.startedAt.timeSpec() == Qt::UTC && run.finishedAt.timeSpec() == Qt::UTC,
                  "数据库运行起止时间均按 UTC 解释");

    const auto results = store.loadLatestResults(1);
    ok &= require(results.size() == 1, "应恢复最近一轮结果");
    if (!results.isEmpty()) {
        ok &= require(results.first().mappingId == 7 && results.first().masterPointId == 11
                      && results.first().childMemberId == 12 && results.first().quality == 0x80,
                      "恢复结果应保留映射、子信号身份和原始品质");
        ok &= require(results.first().reference == input.reference,
                      "恢复结果应保留 Reference");
        ok &= require(results.first().timestamp == input.timestamp,
                      "运行时间时区修复不改变点数据时标");
    }

    ok &= lifecycleContract(db,store);
    ok &= lightweightSummaryContract(db,store);
    ok &= repositoryContract();
    ok &= missingSchemaContract();
    ok &= protectionSchemaContract();
    QSqlQuery times(db);
    ok &= require(times.exec("INSERT INTO master_station_point_match_run(project_id,task_id,operator_name,basis_json,started_at,finished_at) VALUES(1,'utc-midnight','test','{}','2026-10-08 23:59:58','2026-10-09 00:00:10')"),
                  "写入跨日 UTC 时间样本");
    const auto midnightRun = store.loadLatestRun(1);
    ok &= require(midnightRun.startedAt == QDateTime(QDate(2026, 10, 8), QTime(23, 59, 58), QTimeZone::UTC)
                      && midnightRun.finishedAt == QDateTime(QDate(2026, 10, 9), QTime(0, 0, 10), QTimeZone::UTC)
                      && midnightRun.startedAt.secsTo(midnightRun.finishedAt) == 12,
                  "跨日无偏移数据库时间保留准确的 UTC 瞬间和时长");
    ok &= require(times.exec("INSERT INTO master_station_point_match_run(project_id,task_id,operator_name,basis_json,started_at) VALUES(1,'utc-daylight','test','{}','2026-03-08 02:30:00')"),
                  "写入可能落在本地夏令时缺失时段的 UTC 样本");
    const auto daylightSavingRun = store.loadLatestRun(1);
    ok &= require(daylightSavingRun.startedAt == QDateTime(QDate(2026, 3, 8), QTime(2, 30), QTimeZone::UTC)
                      && !daylightSavingRun.finishedAt.isValid(),
                  "UTC 解析不经过本地夏令时时间归一化");
    ok &= require(times.exec("INSERT INTO master_station_point_match_run(project_id,task_id,operator_name,basis_json,started_at,finished_at) VALUES(1,'utc-invalid','test','{}','invalid','invalid')"),
                  "写入损坏时间测试输入");
    const auto invalidRun = store.loadLatestRun(1);
    ok &= require(!invalidRun.startedAt.isValid() && !invalidRun.finishedAt.isValid(),
                  "损坏时间不转成虚假的有效时间");
    db.close();
    return ok ? 0 : 1;
}
