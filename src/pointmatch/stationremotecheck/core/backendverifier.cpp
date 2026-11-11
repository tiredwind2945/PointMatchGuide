#include "projectdata/pointtypes.h"
#include "backendverifier.h"

#include "projectdata/matching/powerdictmanager.h"
#include "projectdata/matching/powerpointenginepro.h"
#include "stationremotecheckpolicy.h"

#include <QSet>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <limits>

namespace {

/// 将现场常见 SOE 文本归一化为变位后的最终状态，避免“由合到分”同时命中合和分。
QString finalYxState(QString action)
{
    action = action.trimmed();
    if (action.startsWith(QStringLiteral("SOE"))) action = action.mid(3).trimmed();
    static const QRegularExpression terminal(QStringLiteral("(?:^|\\s)(由分到合|分到合|由合到分|合到分|合闸|分闸|动作|复归|复位|合|分)$"));
    const auto match = terminal.match(action);
    if (!match.hasMatch()) return {};
    const auto state = match.captured(1);
    return state == QStringLiteral("合") || state == QStringLiteral("合闸") || state == QStringLiteral("动作")
        || state == QStringLiteral("由分到合") || state == QStringLiteral("分到合")
        ? QStringLiteral("合") : QStringLiteral("分");
}

QString preferredStream(const QVector<HistoryEvent> &events, bool strict)
{
    if (strict) return QStringLiteral("SOE");
    for (const auto &e : events) if (e.evidence.value("stream").toString() == "STATUS") return QStringLiteral("STATUS");
    return QStringLiteral("SOE");
}

bool eligible(const HistoryEvent &event, const QString &stream)
{
    if (event.evidence.value("format").toString() == "DONGFANG")
        return event.evidence.value("stream").toString() == stream;
    const auto action = event.action.trimmed();
    return event.level != QStringLiteral("遥控") && event.level != QStringLiteral("操作")
        && !action.startsWith(QStringLiteral("遥控：")) && !action.startsWith(QStringLiteral("遥控:"))
        && !action.startsWith(QStringLiteral("停闪")) && !action.startsWith(QStringLiteral("人工置入"))
        && !action.startsWith(QStringLiteral("撤消置入")) && !action.startsWith(QStringLiteral("撤销置入"));
}

QString backendState(const HistoryEvent &event)
{
    if (event.evidence.value("format").toString() == "DONGFANG") {
        const auto state = event.evidence.value("state");
        if (!state.isDouble() || (state.toInt(-1) != 0 && state.toInt(-1) != 1)) return {};
        return state.toInt() ? QStringLiteral("合") : QStringLiteral("分");
    }
    return finalYxState(event.action);
}

double nameScore(const QString &expected, const QString &actual)
{
    const auto left = expected.trimmed(), right = actual.trimmed();
    if (left.isEmpty() || right.isEmpty()) return -1;
    return left == right ? 1.0 : qMin(0.999999, PowerPointEnginePro::match(left, right));
}

bool duplicateName(const PointMappingRecord &point, const QVector<PointMappingRecord> &mappings,
                   const QVector<quint32> &scope = {}, bool masterBaseline = false)
{
    for (const auto &other : mappings) {
        const auto ioa = masterBaseline ? other.masterIoa : StationRemoteCheckPolicy::protocolIoa(other);
        if ((masterBaseline ? other.masterPointType : other.rcdPointType) == PointType::YX && other.masterPointId > 0
            && (masterBaseline ? other.masterPointId != point.masterPointId : ioa != StationRemoteCheckPolicy::protocolIoa(point)) && (scope.isEmpty() || scope.contains(quint32(ioa)))
            && other.masterPointName.trimmed() == point.masterPointName.trimmed()) return true;
    }
    return false;
}

struct BackendCandidate { int index = -1; bool ambiguous = false; };

BackendCandidate candidate(const PointMappingRecord &point, const QDateTime &time,
    const QVector<HistoryEvent> &events, const QSet<int> &used, const QString &stream,
    double threshold, int windowSeconds, const QString &expectedState = {}, int previousIndex = -1, bool ordered = false)
{
    BackendCandidate result;
    double best = -1;
    qint64 nearest = std::numeric_limits<qint64>::max();
    QSet<QString> identities;
    bool equalTime = false;
    if (!time.isValid()) return result;
    const auto before=[&](int left,int right){
        if(events[left].time!=events[right].time)return events[left].time<events[right].time;
        if(events[left].sourceLine>0 && events[right].sourceLine>0 && events[left].sourceLine!=events[right].sourceLine)
            return events[left].sourceLine<events[right].sourceLine;
        return left<right;
    };
    for (int i = 0; i < events.size(); ++i) {
        const auto &e = events[i];
        if (used.contains(i) || !eligible(e, stream) || !e.time.isValid()) continue;
        if(ordered && (backendState(e)!=expectedState || (previousIndex>=0 && !before(previousIndex,i))))continue;
        if (!point.masterBayName.trimmed().isEmpty() && !e.bay.trimmed().isEmpty()
            && point.masterBayName.trimmed() != e.bay.trimmed()) continue;
        const qint64 delta = qAbs(time.msecsTo(e.time));
        if (delta > qint64(qMax(1, windowSeconds)) * 1000) continue;
        const double score = nameScore(point.masterPointName, e.object);
        if (score < threshold || (score < best && !qFuzzyCompare(score, best))) continue;
        if (score > best && !qFuzzyCompare(score, best)) {
            best = score; nearest = std::numeric_limits<qint64>::max(); identities.clear(); equalTime = false;
            if(ordered)result.index=-1;
        }
        const auto id = e.evidence.value("objectId").toString();
        identities.insert(id.isEmpty() ? e.station.trimmed() + QChar(0) + e.bay.trimmed() + QChar(0)
            + e.device.trimmed() + QChar(0) + e.object.trimmed()
            : e.evidence.value("objectGroup").toString() + QChar(0) + id);
        if(ordered){
            if(result.index<0 || score>best || (result.index>=0 && before(i,result.index)))result.index=i;
        }else if (delta < nearest) { result.index = i; nearest = delta; equalTime = false; }
        else if (delta == nearest) equalTime = true;
    }
    result.ambiguous = identities.size() > 1 || equalTime;
    return result;
}

const PointMappingRecord *mappingForEvent(
    const MasterStationYxEvent &event,
    const QVector<PointMappingRecord> &mappings,
    QString *reason, bool masterBaseline = false)
{
    const PointMappingRecord *found = nullptr;
    for (const auto &mapping : mappings) {
        if ((masterBaseline ? mapping.masterPointType : mapping.rcdPointType) != PointType::YX
            || (masterBaseline ? mapping.masterIoa : StationRemoteCheckPolicy::protocolIoa(mapping)) != static_cast<int>(event.ioa))
            continue;
        // 同一 RCD 遥信地址若关联不唯一，不猜测主站点名称。
        if (found) {
            if (reason) *reason = QStringLiteral("同一RCD遥信地址关联了多个点，无法确定主站点名称");
            return nullptr;
        }
        found = &mapping;
    }
    if (!found) {
        if (reason) *reason = QStringLiteral("104遥信地址在RCD点位中不存在");
        return nullptr;
    }
    if (found->masterPointId <= 0 && reason)
        *reason = QStringLiteral("RCD点位尚未关联主站点表");
    else if (found->masterPointName.trimmed().isEmpty() && reason)
        *reason = QStringLiteral("关联的主站点表名称为空");
    return found;
}

} // namespace

QVector<BackendVerifyResult> BackendVerifier::verify(
    const QVector<MasterStationYxEvent> &masterEvents,
    const QVector<HistoryEvent> &backendEvents,
    const QVector<PointMappingRecord> &mappings,
    double nameThreshold, int timeWindowSec, bool masterBaseline, int soeToleranceMs)
{
    PowerDictManager::instance().loadFromResources();

    QVector<BackendVerifyResult> results;
    QSet<int> usedBackendRows;QHash<int,int> previousBackendRows;
    const auto stream = preferredStream(backendEvents, soeToleranceMs >= 0);
    QHash<int,QDateTime> lastSourceTime;
    for (int masterIndex = 0; masterIndex < masterEvents.size(); ++masterIndex) {
        const auto &master = masterEvents.at(masterIndex);
        BackendVerifyResult result;
        result.masterEventIndex = masterIndex;
        result.ioa = static_cast<int>(master.ioa);
        result.stage=master.stage;
        const bool ordered=masterBaseline && !master.stage.isEmpty();
        result.sent = master.value ? QStringLiteral("合") : QStringLiteral("分");
        result.sourceTime = master.sourceTime;
        result.receivedTime = master.receivedTime;
        QStringList timeIssues;
        const bool sourceValid=master.hasFullTimestamp && master.sourceTime.isValid()
            && (master.typeId==30 || master.typeId==31);
        if(soeToleranceMs>=0){
            if(!sourceValid)timeIssues << QStringLiteral("缺少有效的完整 CP56 源端时标，接收时刻不能替代 SOE 时标");
            else {
                if(lastSourceTime.contains(result.ioa) && master.sourceTime<lastSourceTime.value(result.ioa))
                    timeIssues << QStringLiteral("同点源端 SOE 时标逆序");
                lastSourceTime[result.ioa]=master.sourceTime;
            }
        }
        const QDateTime compareTime = result.sourceTime.isValid()
            ? result.sourceTime : result.receivedTime;

        QString mappingReason;
        const PointMappingRecord *mapping = mappingForEvent(master, mappings, &mappingReason, masterBaseline);
        if (!mapping || mapping->masterPointId <= 0
            || mapping->masterPointName.trimmed().isEmpty()) {
            result.status = QStringLiteral("UNMAPPED");
            result.note = mappingReason;
            results.append(result);
            continue;
        }
        result.mappingId = mapping->id;
        result.name = mapping->masterPointName.trimmed();

        if(ordered && master.stage=="LATE"){
            result.status="SUSPECT";result.note=QStringLiteral("收到前一阶段迟到事件，保留证据，不补足当前合分阶段。");
            results.append(result);continue;
        }
        if (!compareTime.isValid()) {
            result.status = QStringLiteral("SUSPECT"); result.note = QStringLiteral("源端及接收时间均无效，不能以核对时刻补造证据");
            results.append(result); continue;
        }
        const auto match = candidate(*mapping, compareTime, backendEvents, usedBackendRows, stream, nameThreshold, timeWindowSec, result.sent, previousBackendRows.value(result.ioa,-1),ordered);
        const int chosen = match.index;
        if (chosen < 0) {
            result.status = QStringLiteral("NOT_FOUND");
            timeIssues << QStringLiteral("时间窗内未找到名称匹配的后台遥信");
            result.note = timeIssues.join(QStringLiteral("；"));
            results.append(result);
            continue;
        }

        usedBackendRows.insert(chosen);
        if(ordered)previousBackendRows[result.ioa]=chosen;
        result.backendEventIndex = chosen;
        const HistoryEvent &backend = backendEvents.at(chosen);
        result.backendTime = backend.time;
        result.backendStation = backend.station;
        result.backendBay = backend.bay;
        result.backendDevice = backend.device;
        result.backendObject = backend.object;
        result.backendAction = backend.action;
        QStringList issues=timeIssues;
        if (match.ambiguous || duplicateName(*mapping, mappings, {}, masterBaseline)) issues << QStringLiteral("同名点或后台候选存在歧义，不能唯一确认点身份");
        if (backendState(backend) != result.sent) issues << QStringLiteral("后台最终状态与模拟主站接收状态不一致或无法识别");
        if (master.quality != 0) issues << QStringLiteral("模拟主站收到的遥信品质无效");
        if(ordered && master.value!=(master.stage=="ACTION"))issues<<QStringLiteral("回传值不符合本阶段输出预期");
        if (backend.evidence.value("test").toBool()) issues << QStringLiteral("后台记录带实验标志，不能作为正常验收证据");
        result.timeQuality = backend.evidence.value("timeSource").toString() == "RECORDED"
            ? QStringLiteral("BACKEND_RECORDED") : master.sourceTime.isValid() ? QStringLiteral("SOURCE") : QStringLiteral("RECEIVED");
        if(soeToleranceMs>=0){
            if(!sourceValid)result.timeQuality=QStringLiteral("NO_SOURCE_TIME");
            if(backend.evidence.value("timeSource").toString()=="RECORDED")
                issues << QStringLiteral("后台只有记录时间，缺少源端 SOE 时标");
            else if(sourceValid){
                result.timeQuality=QStringLiteral("CP56");result.hasDelta=true;
                result.deltaMs=master.sourceTime.msecsTo(backend.time);
                if(qAbs(result.deltaMs)>soeToleranceMs)
                    issues << QStringLiteral("SOE 时标超差：后台减源端 %1 ms，容差 %2 ms").arg(result.deltaMs).arg(soeToleranceMs);
            }
        }
        if (issues.isEmpty()) {
            result.status = QStringLiteral("PASS");
        } else {
            result.status = QStringLiteral("SUSPECT");
            result.note = issues.join(QStringLiteral("；"));
        }
        results.append(result);
    }
    return results;
}

QVector<BackendVerifyResult> BackendVerifier::verifyAutomatic(const BackendVerificationSnapshot &snapshot,
    const QVector<HistoryEvent> &events,double threshold,int window,int soeToleranceMs)
{
    QVector<BackendVerifyResult> results;
    const auto stream=preferredStream(events,soeToleranceMs>=0);
    const bool cycle=snapshot.context.basis.value("outputSequence").toString()=="0-1-0";
    QDateTime start,end;QSet<int> initializedIoas;QHash<int,bool> initializationChanges;
    if(cycle)for(const auto &value:snapshot.context.basis.value("points").toArray()){
        const auto point=value.toObject();
        if(point.contains("initialChanged"))initializationChanges[point.value("ioa").toInt()]=point.value("initialChanged").toBool();
    }
    QHash<int,int> ioaByMaster;
    for(const auto &point:snapshot.context.mappings)ioaByMaster[point.masterPointId]=point.masterIoa;
    for(const auto &event:snapshot.lifecycle){
        if(cycle && event.action=="AUTO_RESULT"){
            const auto result=QJsonDocument::fromJson(event.reason.toUtf8()).object();
            if(result.value("stage").toString()=="INIT" && result.value("status").toString()=="PASS")
                initializedIoas.insert(ioaByMaster.value(result.value("masterId").toInt()));
        }
        if(event.action=="START")start=event.timestamp;
        if(event.action=="CAPTURE_COMPLETE")end=event.timestamp;
    }
    if(!start.isValid())for(const auto &sample:snapshot.master){
        const auto time=sample.sourceTime.isValid()?sample.sourceTime:sample.receivedTime;
        if(time.isValid() && (!start.isValid() || time<start))start=time;
    }
    // A broad pairing window must not admit a previous task's log just because
    // the same point returns to the same state on a later run.
    auto currentEvents=events;
    for(auto &event:currentEvents)if(!start.isValid() || event.time<start
        || (end.isValid() && event.time>end.addSecs(window)))event.time={};
    for(int channel:snapshot.context.channels){
        QVector<MasterStationYxEvent> samples;QVector<int> indices;
        for(int i=0;i<snapshot.master.size();++i){
            const auto &sample=snapshot.master[i];
            if(sample.channel!=channel || (cycle && sample.cause!=3))continue;
            // An unchanged initial zero has no required transition log. Its actual
            // samples remain archived; the fresh GI confirms the baseline instead.
            if(cycle && sample.stage=="INIT" && !sample.value && sample.quality==0
                && initializationChanges.contains(int(sample.ioa)) && !initializationChanges.value(int(sample.ioa)))continue;
            samples.append(sample);indices.append(i);
        }
        auto matched=verify(samples,currentEvents,snapshot.context.mappings,threshold,window,true,soeToleranceMs);
        QSet<QString> observed;QSet<int> used,optionalInitials;QHash<int,int> actionRows;
        for(auto &result:matched){
            result.channel=channel;
            if(result.masterEventIndex>=0)result.masterEventIndex=indices.value(result.masterEventIndex,-1);
            if(result.backendEventIndex>=0)used.insert(result.backendEventIndex);
            if(result.stage=="ACTION" && result.backendEventIndex>=0)actionRows[result.ioa]=result.backendEventIndex;
            observed.insert(QString::number(result.ioa)+"/"+(cycle?result.stage:QString()));results.append(result);
        }
        const QStringList required=cycle?QStringList{"ACTION","RESET"}:QStringList{QString()};
        for(const auto &point:snapshot.context.mappings)for(const auto &stage:required){
            if(observed.contains(QString::number(point.masterIoa)+"/"+stage))continue;
            BackendVerifyResult result;result.mappingId=point.id;result.ioa=point.masterIoa;result.name=point.masterPointName;
            result.channel=channel;result.stage=stage;result.status="NOT_FOUND";
            result.note=QStringLiteral("本轮此主站点缺少 %1 阶段网关机回传变位。").arg(stage);results.append(result);
        }
        // Relevant unmatched backend events are visible as extra reports, rather than
        // disappearing when the 104 side has no corresponding event.
        for(int i=0;i<events.size();++i){
            if(used.contains(i) || !currentEvents[i].time.isValid() || !eligible(events[i],stream))continue;
            const PointMappingRecord *point=nullptr;
            for(const auto &candidatePoint:snapshot.context.mappings)
                if(nameScore(candidatePoint.masterPointName,events[i].object)>=threshold){point=&candidatePoint;break;}
            if(!point)continue;
            // A receiver may log an unchanged initial zero even when 104 emits no
            // spontaneous event. Consume at most one such pre-action observation;
            // it cannot satisfy the required RESET after ACTION.
            if(cycle && initializedIoas.contains(point->masterIoa) && actionRows.contains(point->masterIoa)
                && !observed.contains(QString::number(point->masterIoa)+"/INIT")
                && !optionalInitials.contains(point->masterIoa) && backendState(events[i])==QStringLiteral("分")){
                const int action=actionRows.value(point->masterIoa);
                const bool before=events[i].time<events[action].time || (events[i].time==events[action].time
                    && (events[i].sourceLine>0 && events[action].sourceLine>0
                        ?events[i].sourceLine<events[action].sourceLine:i<action));
                if(before){optionalInitials.insert(point->masterIoa);continue;}
            }
            bool inWindow=false;
            for(const auto &sample:snapshot.master){const auto time=sample.sourceTime.isValid()?sample.sourceTime:sample.receivedTime;
                if(time.isValid() && events[i].time.isValid() && qAbs(time.msecsTo(events[i].time))<=qint64(window)*1000){inWindow=true;break;}}
            if(!inWindow)continue;
            BackendVerifyResult result;result.mappingId=point->id;result.ioa=point->masterIoa;result.name=point->masterPointName;
            result.channel=channel;result.backendEventIndex=i;result.backendObject=events[i].object;
            result.backendAction=events[i].action;result.backendTime=events[i].time;result.status="EXTRA";
            result.note=QStringLiteral("后台有本轮相关日志，但本通道没有一对一的实收事件。");results.append(result);
        }
    }
    return results;
}

QVector<BackendVerifyResult> BackendVerifier::verifySoe(
    const QVector<MasterStationYxEvent> &masterEvents,
    const QVector<HistoryEvent> &backendEvents,
    const BackendVerificationContext &context,
    double nameThreshold, int timeWindowSec, int toleranceMs)
{
    PowerDictManager::instance().loadFromResources();
    QVector<BackendVerifyResult> results;
    QHash<int, QSet<int>> used;
    QHash<QString, QDateTime> lastBackend;
    QHash<QString, int> lastBackendRow;
    QHash<QString, QDateTime> lastSource;
    QHash<int, QSet<quint32>> observed;
    const auto stream = preferredStream(backendEvents, true);
    const bool masterBaseline=context.sourceKind=="MASTER_PREACCEPTANCE";
    QDateTime auditStart, auditEnd;
    for (const auto &m : masterEvents) {
        if (!context.channels.contains(m.channel) || !context.expectedIoas.contains(m.ioa)) continue;
        const auto time = m.hasFullTimestamp && m.sourceTime.isValid() ? m.sourceTime : m.receivedTime;
        if (!time.isValid()) continue;
        if (!auditStart.isValid() || time < auditStart) auditStart = time;
        if (!auditEnd.isValid() || time > auditEnd) auditEnd = time;
    }
    auto copyBackend = [](BackendVerifyResult &r, const HistoryEvent &b, int index) {
        r.backendEventIndex=index; r.backendTime=b.time; r.backendStation=b.station;
        r.backendBay=b.bay; r.backendDevice=b.device; r.backendObject=b.object; r.backendAction=b.action;
    };
    auto mapping = [&](quint32 ioa, QString *reason) {
        MasterStationYxEvent event; event.ioa=ioa;
        return mappingForEvent(event, context.mappings, reason, masterBaseline);
    };
    for (int i=0; i<masterEvents.size(); ++i) {
        const auto &m=masterEvents[i]; BackendVerifyResult r;
        r.masterEventIndex=i; r.ioa=int(m.ioa); r.channel=m.channel; r.stage=m.stage;
        r.sent=m.value?QStringLiteral("合"):QStringLiteral("分");
        r.sourceTime=m.sourceTime; r.receivedTime=m.receivedTime;
        QStringList issues;
        const bool sourceValid=m.hasFullTimestamp && m.sourceTime.isValid() && (m.typeId==30 || m.typeId==31);
        r.timeQuality=sourceValid?QStringLiteral("CP56"):QStringLiteral("NO_SOURCE_TIME");
        if (!sourceValid) issues << QStringLiteral("缺少有效的完整 CP56 源端时标，接收时刻不能替代 SOE 时标");
        if(sourceValid && m.captureStartedAt.isValid()) {
            const qint64 allowance=qMax(qint64(0),context.basis.value("sourceTimeAllowanceMs").toInteger());
            if(m.sourceTime<m.captureStartedAt.addMSecs(-allowance)
                || !m.receivedTime.isValid() || m.sourceTime>m.receivedTime.addMSecs(allowance))
                issues << QStringLiteral("源端 SOE 时标超出本次采集/继验会话窗口，迟到旧事件不能作为新轮证据");
        }
        if (m.cause!=3) issues << QStringLiteral("非自发变位，不能作为 SOE 验收证据");
        if (m.quality!=0) issues << QStringLiteral("104 遥信品质无效");
        if (!context.channels.contains(m.channel) || !context.expectedIoas.contains(m.ioa)) {
            r.status=QStringLiteral("UNMAPPED"); r.note=QStringLiteral("事件不在冻结点集或参与通道内");
            results.append(r); continue;
        }
        observed[m.channel].insert(m.ioa);
        QString reason; const auto *point=mapping(m.ioa,&reason);
        if (!point || point->masterPointId<=0 || point->masterPointName.trimmed().isEmpty()) {
            r.status=QStringLiteral("UNMAPPED"); r.note=reason; results.append(r); continue;
        }
        r.mappingId=point->id; r.name=point->masterPointName.trimmed();
        if (duplicateName(*point, context.mappings, context.expectedIoas, masterBaseline))
            issues << QStringLiteral("冻结任务有多个同名点，后台对象无法唯一识别点身份");
        const QString key=QString::number(m.channel)+QLatin1Char('/')+QString::number(m.ioa);
        if (sourceValid && lastSource.contains(key) && m.sourceTime<lastSource.value(key))
            issues << QStringLiteral("同点源端 SOE 时标逆序");
        if (sourceValid) lastSource[key]=m.sourceTime;
        // 接收时刻仅用于查找可疑日志；完整源时标缺失时始终禁止 PASS。
        const auto compare=sourceValid?m.sourceTime:m.receivedTime;
        const auto match = candidate(*point, compare, backendEvents, used[m.channel], stream, nameThreshold, timeWindowSec);
        const int chosen = match.index;
        if (chosen<0) {
            r.status=issues.isEmpty()?QStringLiteral("NOT_FOUND"):QStringLiteral("SUSPECT");
            issues << QStringLiteral("匹配时间窗内未找到本条 SOE 对应后台记录");
        } else {
            if(match.ambiguous)issues << QStringLiteral("后台对象编码或同名候选存在歧义，无法唯一对应本条 SOE");
            used[m.channel].insert(chosen); copyBackend(r,backendEvents[chosen],chosen);
            const auto &evidence = backendEvents[chosen].evidence;
            const bool dump = evidence.value("format").toString() == "DONGFANG";
            if ((dump && lastBackend.contains(key) && r.backendTime < lastBackend.value(key))
                || (!dump && lastBackendRow.contains(key) && chosen <= lastBackendRow.value(key)))
                issues << QStringLiteral("同点后台记录顺序与 104 SOE 顺序不一致");
            lastBackend[key]=r.backendTime;
            lastBackendRow[key]=chosen;
            if (evidence.value("timeSource").toString() == "RECORDED") {
                r.timeQuality = QStringLiteral("BACKEND_RECORDED");
                issues << QStringLiteral("后台只有记录时间，缺少源端 SOE 时标");
            }
            if (evidence.value("test").toBool()) issues << QStringLiteral("后台记录带实验标志");
            if (sourceValid && evidence.value("timeSource").toString() != "RECORDED") {
                r.hasDelta=true; r.deltaMs=m.sourceTime.msecsTo(r.backendTime);
                if (qAbs(r.deltaMs)>toleranceMs) issues << QStringLiteral("SOE 时标超差：后台减源端 %1 ms，容差 %2 ms").arg(r.deltaMs).arg(toleranceMs);
            }
            if (backendState(backendEvents[chosen])!=r.sent) issues << QStringLiteral("后台最终状态与 104 SOE 状态不一致或无法识别");
            r.status=issues.isEmpty()?QStringLiteral("PASS"):QStringLiteral("SUSPECT");
        }
        r.note=issues.join(QStringLiteral("；")); results.append(r);
    }
    for (int channel:context.channels) {
        for (quint32 ioa:context.expectedIoas) {
            if (observed[channel].contains(ioa)) continue;
            BackendVerifyResult r; r.channel=channel; r.ioa=int(ioa); r.status=QStringLiteral("NOT_FOUND");
            r.timeQuality=QStringLiteral("NO_EVENT"); QString reason; const auto *point=mapping(ioa,&reason);
            if (point) {r.mappingId=point->id;r.name=point->masterPointName;}
            r.note=QStringLiteral("冻结任务点在本参与通道未收到 SOE 事件");
            if (!reason.isEmpty()) r.note+=QStringLiteral("；")+reason;
            results.append(r);
        }
        for(const auto &v:context.basis.value("points").toArray()) {
            const auto point=v.toObject();const quint32 ioa=quint32(point.value("ioa").toInteger());
            if(!context.expectedIoas.contains(ioa) || !point.value("composite").toObject().isEmpty())continue;
            const bool action=!point.value("inverted").toBool();bool sawAction=false,sawReset=false;
            for(const auto &event:masterEvents) {
                if(event.channel!=channel || event.ioa!=ioa || event.cause!=3)continue;
                if(!sawAction && event.value==action)sawAction=true;
                else if(sawAction && event.value!=action){sawReset=true;break;}
            }
            if(sawAction && sawReset)continue;
            BackendVerifyResult r;r.channel=channel;r.ioa=int(ioa);r.status=QStringLiteral("NOT_FOUND");
            r.timeQuality=QStringLiteral("INCOMPLETE_TRANSITIONS");QString reason;const auto *p=mapping(ioa,&reason);
            if(p){r.mappingId=p->id;r.name=p->masterPointName;}
            r.note=sawAction?QStringLiteral("缺少动作之后的复归 SOE，不能确认动作/复归完整性")
                            :QStringLiteral("缺少任务动作 SOE，不能确认动作/复归完整性");
            results.append(r);
        }
        // 只审计能对应冻结任务点名的未消费后台行；背景告警不计多报。
        for (int j=0; j<backendEvents.size(); ++j) {
            if (used[channel].contains(j)) continue;
            const auto &b=backendEvents[j]; const PointMappingRecord *chosen=nullptr; double best=-1;
            if (!eligible(b, stream) || !b.time.isValid() || !auditStart.isValid() || !auditEnd.isValid()
                || b.time < auditStart.addSecs(-timeWindowSec) || b.time > auditEnd.addSecs(timeWindowSec)) continue;
            for (quint32 ioa:context.expectedIoas) {
                QString reason; const auto *point=mapping(ioa,&reason);
                if (!point || point->masterPointId<=0 || point->masterPointName.trimmed().isEmpty()) continue;
                const double score=nameScore(point->masterPointName,b.object);
                if (score>=nameThreshold && score>best) {chosen=point;best=score;}
            }
            if (!chosen) continue;
            BackendVerifyResult r; r.mappingId=chosen->id; r.ioa=masterBaseline?chosen->masterIoa:StationRemoteCheckPolicy::protocolIoa(*chosen);
            r.name=chosen->masterPointName; r.channel=channel; r.status=QStringLiteral("EXTRA");
            r.timeQuality=QStringLiteral("BACKEND_ONLY"); copyBackend(r,b,j);
            r.note=QStringLiteral("本轮后台存在未与该通道任何 104 SOE 一对一对应的任务记录"); results.append(r);
        }
    }
    return results;
}
