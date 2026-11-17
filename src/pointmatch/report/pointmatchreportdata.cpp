#include "pointmatchreportbuilder.h"
#include "projectdata/pointtypes.h"
#include "pointmatch/stationremotecheck/core/stationremotecheckpolicy.h"
#include "pointmatch/common/core/projectmode.h"
#include <QMap>
#include <QSet>
#include <QJsonDocument>
#include <QJsonArray>
#include "projectdata/matching/gatewaynetworkpolicy.h"
#include "pointmatch/stationremotecheck/core/stationautosummary.h"

namespace {

/// 将点匹配模块的后台验证结果精简为报告层通用值对象。
ReportBackendResult toReportBackendResult(const BackendVerifyResult &src)
{
    ReportBackendResult out;
    out.mappingId = src.mappingId;
    out.masterEventIndex = src.masterEventIndex;
    out.backendEventIndex = src.backendEventIndex;
    out.channel = src.channel;
    out.name = src.name;
    out.ioa = src.ioa;
    out.sent = src.sent;
    out.sourceTime = src.sourceTime;
    out.receivedTime = src.receivedTime;
    out.backendStation = src.backendStation;
    out.backendBay = src.backendBay;
    out.backendDevice = src.backendDevice;
    out.backendObject = src.backendObject;
    out.backendAction = src.backendAction;
    out.backendTime = src.backendTime;
    out.status = src.status;
    out.note = src.note;
    out.deltaMs = src.deltaMs;
    out.hasDelta = src.hasDelta;
    out.timeQuality = src.timeQuality;
    out.stage = src.stage;
    return out;
}

} // namespace

ReportData PointMatchReportBuilder::buildSnapshot(ReportData d, const QVector<PointMappingRecord> &mappings,
                                                        const QVector<BackendVerifyResult> &backendResults)
{
    const bool stationMode = d.mode == QLatin1String(ProjectMode::kStationRemoteCheck);
    // 后台验证必须复用页面基于“模拟主站实收事件”的结果，报告不得再从点表测试值推演。
    const auto backend = stationMode ? backendResults : QVector<BackendVerifyResult>();
    for (const auto &b : backend)
        d.backendResults.append(toReportBackendResult(b));
    for (const auto &b : d.backendResults) {
        if (b.status == QLatin1String("PASS")) d.backendPass++;
        else if (b.status == QLatin1String("SUSPECT")) d.backendSuspect++;
        else d.backendNotFound++;
    }

    QMap<int, ReportTypeStat> typeMap;
    for (int t = PointType::YX; t <= PointType::YT; ++t)
        typeMap[t].type = pointTypeName(t);

    QDateTime firstTime, lastTime;
    for (const auto &m : mappings) {
        const int type = stationMode ? StationRemoteCheckPolicy::pointType(m)
            : (m.rcdPointType != 0 ? m.rcdPointType
                                   : (m.masterPointType != 0 ? m.masterPointType
                                                            : m.scdPointType));
        // Special points remain in the acceptance denominator before their first execution.
        const bool special = m.id>0 && m.rcdPointId>0 && type==PointType::YX
            && StationRemoteCheckPolicy::protocolIoa(m)>0
            && (m.rcdComposite || gatewayNetworkTarget(m.rcdReference).isValid());
        const bool testable = stationMode
            ? (StationRemoteCheckPolicy::hasRcdScdMapping(m) || special)
            : (m.id > 0 && m.mappingStatus != QLatin1String("UNMAPPED")
               && type >= PointType::YX && type <= PointType::YT
               && m.masterPointType == type && m.scdPointType == type
               && m.masterIoa > 0 && !m.scdReference.isEmpty());
        if (!testable)
            continue;

        const bool executed = m.checkStatus != QLatin1String("UNTESTED")
            && !m.lastTestTime.isEmpty();
        // 其他模式保持原有“只报告已执行记录”的语义，避免站内口径影响其它流程。
        if (!stationMode && !executed)
            continue;

        ReportTypeStat &ts = typeMap[type];
        ts.total++;
        d.total++;
        if (!executed) {
            ts.unexecuted++;
            d.unexecuted++;
            continue;
        }
        ts.executed++;
        d.executed++;

        ReportRow row;
        row.mappingId = m.id;
        row.status = m.checkStatus;
        row.name   = stationMode ? m.rcdPointName
                                 : (!m.masterPointName.isEmpty() ? m.masterPointName
                                                                : m.rcdPointName);
        row.ioa    = stationMode ? StationRemoteCheckPolicy::protocolIoa(m) : m.masterIoa;
        row.ref    = (m.testValueSent==QStringLiteral("合成逻辑") || m.testValueSent==QStringLiteral("通讯中断")) ? m.rcdReference : m.scdReference;
        row.type   = pointTypeName(type);
        row.sent   = m.testValueSent;
        row.recv   = m.testValueRecv;
        row.error  = m.testError;
        row.testTime = m.lastTestTime;
        row.actionTime = m.actionTime;
        row.resetTime = m.resetTime;
        row.acceptanceTime = m.acceptanceTime;
        row.acceptorName = m.acceptorName;
        row.channelResults = m.channelResults;

        if (m.checkStatus == QLatin1String("PASS")) {
            d.pass++; ts.pass++;
        } else {
            d.fail++; ts.fail++;
            // 优先展示执行引擎持久化的真实原因，兼容异常空值时再回退。
            row.reason = m.testReason;
            if (row.reason.isEmpty()) {
                row.reason = m.checkStatus == QLatin1String("TIMEOUT")
                    ? QStringLiteral("等待接收超时")
                    : QStringLiteral("值/品质/时标不通过");
            }
        }

        // 此报告汇总最近结果，未关联轮次的普通日志不能附到任意点的当前结果。
        d.rows.append(row);

        const QDateTime t = QDateTime::fromString(m.lastTestTime, "yyyy-MM-dd HH:mm:ss");
        if (t.isValid()) {
            if (!firstTime.isValid() || t < firstTime) firstTime = t;
            if (!lastTime.isValid() || t > lastTime) lastTime = t;
        }
    }

    // 耗时 = 首个已测点到最后已测点的跨度
    if (firstTime.isValid() && lastTime.isValid())
        d.elapsed = QString::number(firstTime.secsTo(lastTime)) + "s";

    d.rate = d.executed > 0 ? 100.0 * d.pass / d.executed : 0.0;
    for (auto &ts : typeMap) {
        ts.rate = ts.executed > 0 ? 100.0 * ts.pass / ts.executed : 0.0;
        d.typeStats.append(ts);
    }
    return d;
}

ReportData PointMatchReportBuilder::buildAutomatic(ReportData data,const BackendVerificationSnapshot &snapshot)
{
    data.title=QStringLiteral("站内自动遥信与后台日志校核报告");
    ReportTypeStat stat;stat.type=pointTypeName(PointType::YX);
    for(const auto &point:StationAutoSummary::rows(snapshot)){
        ReportRow row;row.mappingId=point.mapping.id;row.name=point.mapping.masterPointName;
        row.ioa=point.mapping.masterIoa;row.type=stat.type;row.ref=point.mapping.scdReference;
        row.sent=point.sent;row.recv=point.received;row.status=point.status;row.reason=point.reason;
        row.backendStatus=point.backendStatus;row.testTime=point.time;
        row.acceptorName=snapshot.context.operatorName;row.channelResults=point.detail;
        row.channelResults+=snapshot.context.basis.value("sequenceVersion").toInt()>=3
            ?QStringLiteral("\n初始化和逐点合分须通过；后台合分日志核对为必需步骤，不使用总召数据。")
            :snapshot.context.basis.value("outputSequence").toString()=="0-1-0"
            ?QStringLiteral("\n输出 0→1→0：全点初始化及基线、逐点合分、全点终态均需通过；后台合分日志核对为必需步骤。")
            :QStringLiteral("\n每点一次变位；后台日志核对为必需步骤。");
        ++data.total;++stat.total;
        if(point.status=="UNTESTED" || point.status=="PENDING" || point.status=="SENDING"){
            ++data.unexecuted;++stat.unexecuted;
        }else{
            ++data.executed;++stat.executed;
            if(point.status=="PASS"){++data.pass;++stat.pass;}else{++data.fail;++stat.fail;}
        }
        data.rows.append(row);
    }
    data.rate=data.total?100.0*data.pass/data.total:0;stat.rate=data.rate;data.typeStats.append(stat);
    data.contextNotes.append(QStringLiteral("本报告使用冻结主站遥信点表及同一任务的 104 实收、后台日志核对结果；通过率以本批全部主站遥信为分母。"));
    for(const auto &result:snapshot.results){data.backendResults.append(toReportBackendResult(result));
        if(result.status=="PASS")++data.backendPass;else if(result.status=="SUSPECT")++data.backendSuspect;else ++data.backendNotFound;}
    appendBackendLogEvidence(data,snapshot);return data;
}

void PointMatchReportBuilder::appendSoeEvidence(ReportData &data,
                                                const BackendVerificationSnapshot &snapshot,
                                                bool attachPointRows)
{
    auto &evidence = data.soe;
    evidence = {};
    evidence.runId = qMax(0, snapshot.runId);
    evidence.sourceKind = snapshot.context.sourceKind;
    evidence.sourceRunId = snapshot.context.sourceRunId;
    evidence.operatorName = snapshot.context.operatorName;
    evidence.sourceSha256=snapshot.sourceSha256;
    evidence.historyRevisionId=snapshot.historyRevisionId;
    evidence.checkRevisionId=snapshot.checkRevisionId;
    evidence.sourceEventCount=snapshot.master.size();
    for(const auto &revision:snapshot.checkRevisions)if(revision.id==snapshot.checkRevisionId){
        evidence.checkedBy=revision.operatorName;evidence.checkedAt=revision.createdAt.toString(Qt::ISODateWithMs);
        evidence.sourceEventCount=revision.sourceEventCount;
    }
    evidence.sourceFile = snapshot.sourceFile;
    evidence.runState = snapshot.state;
    evidence.checkKind = snapshot.checkKind;
    evidence.toleranceMs = snapshot.toleranceMs;
    evidence.nameThreshold = snapshot.nameThreshold;
    evidence.windowSeconds = snapshot.windowSeconds;
    QJsonArray mappings, channels, ioas;
    for(const auto &point:snapshot.context.mappings)mappings.append(QJsonObject{{"id",point.id},{"masterId",point.masterPointId},
        {"rcdId",point.rcdPointId},{"rcdNo",point.rcdPointNo},{"rcdType",point.rcdPointType},
        {"masterName",point.masterPointName},{"masterNo",point.masterPointNo},{"masterType",point.masterPointType},{"masterIoa",point.masterIoa},
        {"scdReference",point.scdReference},{"negative",point.rcdNegative},{"rcdName",point.rcdPointName},{"rcdReference",point.rcdReference},
        {"bayId",point.bayId},{"bayName",point.bayName},{"baySource",point.baySource},
        {"masterBayId",point.masterBayId},{"masterBayName",point.masterBayName}});
    for(int channel:snapshot.context.channels)channels.append(channel);
    for(quint32 ioa:snapshot.context.expectedIoas)ioas.append(qint64(ioa));
    evidence.basis = QString::fromUtf8(QJsonDocument(QJsonObject{{"basis",snapshot.context.basis},{"mappings",mappings},
        {"channels",channels},{"expectedIoas",ioas}}).toJson(QJsonDocument::Indented));
    evidence.reason = snapshot.finishReason;
    evidence.masterHeaders = {"事件索引", "通道", "104 IOA", "实收值", "品质", "源端时标", "本机接收时间", "ASDU类型", "传送原因", "完整协议时标", "阶段", "本次采集开始时间"};
    evidence.historyHeaders = {"事件索引", "序号", "等级", "后台时间", "厂站", "间隔", "装置", "对象", "动作", "源行号", "原始证据"};
    evidence.resultHeaders = {"结果", "映射ID", "实收事件索引", "后台事件索引", "通道", "名称", "104 IOA", "实收值", "源端时标", "本机接收时间", "后台时间", "厂站", "间隔", "装置", "后台对象", "后台动作", "时差(ms，后台减源端)", "时标质量", "阶段", "原因"};
    evidence.historyRevisionHeaders={"日志修订ID","运行ID","修订号","操作员","时间","文件","文件SHA-256","事件数"};
    evidence.checkRevisionHeaders={"核对修订ID","运行ID","修订号","日志修订ID","源事件数","操作员","时间","核对方式","名称阈值","候选窗(s)","容差(ms)","结果数"};
    evidence.lifecycleHeaders={"事件ID","运行ID","操作","状态","操作员","时间","源事件数","原因"};
    evidence.historicalLogHeaders=QStringList{"日志修订ID","日志修订号"}+evidence.historyHeaders;
    evidence.historicalResultHeaders=QStringList{"核对修订ID","核对修订号","日志修订ID","当时源事件数"}+evidence.resultHeaders;
    const auto time = [](const QDateTime &value) { return value.isValid() ? value.toString(Qt::ISODateWithMs) : QString(); };
    const auto masterCells=[&time](int i,const MasterStationYxEvent &event)->QStringList{return {QString::number(i),QString::number(event.channel+1),QString::number(event.ioa),
        event.value?QStringLiteral("合"):QStringLiteral("分"),QString::number(event.quality),time(event.sourceTime),time(event.receivedTime),
        QString::number(event.typeId),QString::number(event.cause),event.hasFullTimestamp?QStringLiteral("是"):QStringLiteral("否"),event.stage,time(event.captureStartedAt)};};
    for (int i = 0; i < snapshot.master.size(); ++i) {
        const auto &event = snapshot.master[i];
        evidence.masterRows.append(masterCells(i,event));
    }
    const auto &allMaster=snapshot.allMaster.isEmpty()?snapshot.master:snapshot.allMaster;
    for(int i=0;i<allMaster.size();++i)evidence.allMasterRows.append(masterCells(i,allMaster[i]));
    for (int i = 0; i < snapshot.history.size(); ++i) {
        const auto &event = snapshot.history[i];
        evidence.historyRows.append({QString::number(i), QString::number(event.seq), event.level, time(event.time),
            event.station, event.bay, event.device, event.object, event.action, QString::number(event.sourceLine),
            QString::fromUtf8(QJsonDocument(event.evidence).toJson(QJsonDocument::Compact))});
    }
    const auto resultCells=[&time](const BackendVerifyResult &result)->QStringList{return {result.status, QString::number(result.mappingId), QString::number(result.masterEventIndex),
        QString::number(result.backendEventIndex), QString::number(result.channel + 1), result.name, QString::number(result.ioa),
        result.sent, time(result.sourceTime), time(result.receivedTime), time(result.backendTime), result.backendStation,
        result.backendBay, result.backendDevice, result.backendObject, result.backendAction,
        result.hasDelta ? QString::number(result.deltaMs) : QString(), result.timeQuality, result.stage, result.note};};
    for(const auto &revision:snapshot.historyRevisions){
        evidence.historyRevisionRows.append({QString::number(revision.id),QString::number(revision.runId),QString::number(revision.revision),revision.operatorName,
            time(revision.createdAt),revision.sourceFile,revision.sha256,QString::number(revision.events.size())});
        for(int i=0;i<revision.events.size();++i){const auto &event=revision.events[i];evidence.historicalLogRows.append(QStringList{QString::number(revision.id),QString::number(revision.revision),QString::number(i),QString::number(event.seq),event.level,time(event.time),event.station,event.bay,event.device,event.object,event.action,QString::number(event.sourceLine),QString::fromUtf8(QJsonDocument(event.evidence).toJson(QJsonDocument::Compact))});}
    }
    for(const auto &revision:snapshot.checkRevisions){
        evidence.checkRevisionRows.append({QString::number(revision.id),QString::number(revision.runId),QString::number(revision.revision),QString::number(revision.historyRevisionId),QString::number(revision.sourceEventCount),
            revision.operatorName,time(revision.createdAt),revision.checkKind,QString::number(revision.nameThreshold,'g',17),QString::number(revision.windowSeconds),QString::number(revision.toleranceMs),QString::number(revision.results.size())});
        for(const auto &result:revision.results)evidence.historicalResultRows.append(QStringList{QString::number(revision.id),QString::number(revision.revision),QString::number(revision.historyRevisionId),QString::number(revision.sourceEventCount)}+resultCells(result));
    }
    for(const auto &event:snapshot.lifecycle)evidence.lifecycleRows.append({QString::number(event.id),QString::number(event.runId),event.action,event.state,event.operatorName,time(event.timestamp),QString::number(event.sourceEventCount),event.reason});
    QSet<int> matchedMaster;
    bool complete = (snapshot.context.sourceKind=="STATION_SEQUENCE" || snapshot.context.sourceKind=="YX_BATCH" || snapshot.context.sourceKind=="MASTER_PREACCEPTANCE")
        && !snapshot.context.sourceRunId.isEmpty() && !snapshot.master.isEmpty() && !snapshot.results.isEmpty()
        && !snapshot.context.channels.isEmpty() && !snapshot.context.expectedIoas.isEmpty();
    for (const auto &result : snapshot.results) {
        if (result.status == "PASS") ++evidence.pass;
        else if (result.status == "NOT_FOUND" || result.status == "UNMAPPED") ++evidence.missing;
        else ++evidence.suspect;
        if (result.masterEventIndex >= 0 && result.masterEventIndex < snapshot.master.size()) matchedMaster.insert(result.masterEventIndex);
        complete &= result.status == "PASS";
        evidence.resultRows.append(resultCells(result));
    }
    complete &= matchedMaster.size() == snapshot.master.size();
    QSet<quint64> receivedPoints;
    for(const auto &event:snapshot.master){
        receivedPoints.insert((quint64(quint32(event.channel))<<32)|event.ioa);
        complete &= event.cause==3 && (event.typeId==30 || event.typeId==31)
            && event.hasFullTimestamp && event.sourceTime.isValid() && event.quality==0;
    }
    for (int channel : snapshot.context.channels) for (quint32 ioa : snapshot.context.expectedIoas) {
        complete &= receivedPoints.contains((quint64(quint32(channel))<<32)|ioa);
    }
    if (snapshot.runId > 0 && snapshot.state == "VERIFIED" && snapshot.checkKind == "SOE" && snapshot.error.isEmpty()) {
        evidence.status = complete ? QStringLiteral("PASS") : QStringLiteral("FAILED");
        if (!complete && evidence.reason.isEmpty()) evidence.reason = QStringLiteral("实收事件、参与通道/点覆盖或事件级核对未全部通过。");
    } else {
        evidence.status = QStringLiteral("NOT_VERIFIED");
        if (evidence.reason.isEmpty()) evidence.reason = snapshot.error.isEmpty()
            ? QStringLiteral("尚无本来源批次的完整 SOE 专项核对结果。") : snapshot.error;
    }
    data.contextNotes.append(QStringLiteral("SOE 专项核对实收变位与后台日志，来源 %1 / %2；专项结论 %3，与本地执行结论分别保存。总召不作为 SOE，不代表全动作/复归覆盖或外部主站正式验收。")
        .arg(evidence.sourceKind, evidence.sourceRunId, evidence.status));
    if (!attachPointRows) return;
    for (auto &row : data.rows) {
        row.backendStatus = QStringLiteral("NOT_VERIFIED");
        if(evidence.status=="NOT_VERIFIED")continue;
        for (const auto &result : snapshot.results) {
            if (result.mappingId <= 0 || result.mappingId != row.mappingId) continue;
            if (row.backendStatus == "NOT_VERIFIED" || (row.backendStatus == "PASS" && result.status != "PASS")) {
                row.backendStatus = result.status;
                row.backendPointName = result.name;
                row.backendObject = result.backendObject;
                row.backendAction = result.backendAction;
                row.backendTime = time(result.backendTime);
            }
        }
    }
}

void PointMatchReportBuilder::appendBackendLogEvidence(ReportData &data,const BackendVerificationSnapshot &snapshot)
{
    ReportData projection;appendSoeEvidence(projection,snapshot);
    data.backendLog=projection.soe;
    data.backendLog.status=snapshot.runId>0 && snapshot.state=="VERIFIED"?QStringLiteral("VERIFIED"):QStringLiteral("NOT_VERIFIED");
    if(snapshot.context.sourceKind=="STATION_AUTO_YX"){
        if(snapshot.checkKind=="SOE"){
            data.backendLog.reason=QStringLiteral("严格 SOE：逐通道核对源时标、毫秒时差、品质、事件顺序及合分阶段覆盖；总召不代替变位证据。");
            data.contextNotes.append(QStringLiteral("自动遥信任务 %1，严格 SOE 容差 ±%2 ms，核对状态 %3").arg(snapshot.context.sourceRunId).arg(snapshot.toleranceMs).arg(snapshot.state));return;
        }
        data.backendLog.reason=snapshot.context.basis.value("sequenceVersion").toInt()>=3
            ?QStringLiteral("初始化及逐点合分更新，按通道核对实际变位与后台日志；不采集总召数据。")
            :snapshot.context.basis.value("outputSequence").toString()=="0-1-0"
            ?QStringLiteral("输出 0→1→0，初始化变位与合分日志按通道、状态、顺序一对一核对；基线/终态总召不代替动作复归证据。")
            :QStringLiteral("按冻结主站点名及同一自动任务的逐通道实收遥信与后台日志核对；每点一次变位。");
        data.contextNotes.append(QStringLiteral("自动遥信任务 %1，后台核对状态 %2，日志：%3").arg(snapshot.context.sourceRunId,snapshot.state,snapshot.sourceFile));return;
    }
    data.backendLog.reason=QStringLiteral("普通名称、状态和候选时间窗核对；未关联验收批次，不属于严格 SOE 专项结论。");
    if(snapshot.runId>0)data.contextNotes.append(QStringLiteral("普通日志核对轮次 %1，状态 %2；未关联验收批次，仅保留独立统计和事件明细，不归入各点最近验收结果。后台日志：%3")
        .arg(snapshot.runId).arg(snapshot.state,snapshot.sourceFile));
}
