#include "stationautosummary.h"
#include "stationautoyx.h"
#include "projectdata/pointtypes.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>
#include <algorithm>

namespace {
QString stageLabel(const QString &stage)
{
    if(stage=="INIT")return QStringLiteral("初始化");
    if(stage=="BASELINE")return QStringLiteral("基线总召");
    if(stage=="ACTION")return QStringLiteral("合位");
    if(stage=="RESET")return QStringLiteral("分位");
    if(stage=="FINAL")return QStringLiteral("终态总召");
    return stage;
}
QString failureText(const QString &stage, const QString &status)
{
    const auto label=stage=="INIT" || stage=="BASELINE"?QStringLiteral("初始分位")
        :stage=="FINAL"?QStringLiteral("终态分位"):stageLabel(stage);
    const auto text=status=="FAIL"?QStringLiteral("失败")
        :status=="TIMEOUT"?QStringLiteral("超时"):status=="SKIP"?QStringLiteral("未完成"):QStringLiteral("结果未知");
    return label+text;
}
}

QVector<StationAutoRow> StationAutoSummary::rows(const BackendVerificationSnapshot &snapshot)
{
    return rows(snapshot,mappingErrors(snapshot.context));
}
QHash<int,QString> StationAutoSummary::mappingErrors(const BackendVerificationContext &context)
{
    QHash<int,int> children;
    for(const auto &value:context.basis.value("points").toArray()){
        const auto plan=value.toObject();children[plan.value("masterId").toInt()]=plan.value("childId").toInt();
    }
    QHash<int,QString> errors;
    for(const auto &point:StationAutoYx::prepare(context.mappings,nullptr,children))
        errors[point.mapping.masterPointId]=point.error;
    return errors;
}
QVector<StationAutoRow> StationAutoSummary::rows(const BackendVerificationSnapshot &snapshot,
    const QHash<int,QString> &mappingErrors)
{
    QVector<StationAutoRow> rows;
    const bool cycle=snapshot.context.basis.value("outputSequence").toString()=="0-1-0";
    QHash<int,QJsonObject> outcomes, plans;
    QHash<int,QHash<QString,QJsonObject>> phases;
    QHash<int,QString> times;
    QHash<int,QVector<const BackendVerifyResult*>> resultsByIoa;
    QHash<int,QVector<const MasterStationYxEvent*>> eventsByIoa;
    for(const auto &result:snapshot.results)resultsByIoa[result.ioa].append(&result);
    for(const auto &event:snapshot.master)eventsByIoa[int(event.ioa)].append(&event);
    for(const auto &event:snapshot.lifecycle)if(event.action=="AUTO_RESULT"){
        const auto json=QJsonDocument::fromJson(event.reason.toUtf8()).object();
        const int id=json.value("masterId").toInt();phases[id][json.value("stage").toString()]=json;outcomes[id]=json;
        const auto finishedAt=QDateTime::fromString(json.value("finishedAt").toString(),Qt::ISODateWithMs);
        // Older results may only have the lifecycle record timestamp.
        times[id]=(finishedAt.isValid()?finishedAt:event.timestamp).toLocalTime().toString("yyyy-MM-dd HH:mm:ss");
    }
    for(const auto &v:snapshot.context.basis.value("points").toArray()){
        const auto plan=v.toObject();plans[plan.value("masterId").toInt()]=plan;
    }
    for(const auto &mapping:snapshot.context.mappings){
        if(mapping.masterPointType!=PointType::YX)continue;
        StationAutoRow row;row.mapping=mapping;
        const auto outcome=outcomes.value(mapping.masterPointId), plan=plans.value(mapping.masterPointId);
        row.childMemberId=plan.value("childId").toInt();row.childName=plan.value("childName").toString();
        row.choices=plan.value("children").toArray().toVariantList();
        for(int i=0;i<row.choices.size();++i)if(row.choices[i].toMap().value("id").toInt()==row.childMemberId)row.choice=i;
        row.choiceEnabled=mapping.rcdComposite && !row.choices.isEmpty();
        row.mappingReason=mappingErrors.value(mapping.masterPointId);
        row.mappingStatus=row.mappingReason.isEmpty()?(row.childMemberId?QStringLiteral("子信号已关联"):QStringLiteral("已关联"))
            :mapping.rcdPointId<=0?(mapping.testReason.contains(QStringLiteral("多个"))?QStringLiteral("关联歧义"):QStringLiteral("未关联"))
            :mapping.rcdComposite && !row.childMemberId?QStringLiteral("缺少子信号"):QStringLiteral("不可执行");
        row.localStatus=outcome.value("status").toString("UNTESTED");
        row.sent=outcome.value("sent").toString();row.received=outcome.value("received").toString();
        row.reason=outcome.value("reason").toString();row.time=times.value(mapping.masterPointId);
        if(row.reason.isEmpty() && outcome.isEmpty())row.reason=mapping.testReason;
        if(row.reason.isEmpty() && !plan.value("error").toString().isEmpty())row.reason=plan.value("error").toString();
        QStringList phaseDetails;
        if(cycle){
            const auto saved=phases.value(mapping.masterPointId);
            row.sent=QStringLiteral("分→合→分");row.received.clear();row.reason.clear();
            bool complete=true;int severity=0,passedStages=0;QString failure;
            const QStringList required=snapshot.context.basis.value("sequenceVersion").toInt()>=3
                ?QStringList{"INIT","ACTION","RESET"}:QStringList{"INIT","BASELINE","ACTION","RESET","FINAL"};
            for(const auto &stage:required){
                const auto result=saved.value(stage);const auto status=result.value("status").toString();
                if(status.isEmpty()){complete=false;continue;}
                passedStages+=status=="PASS";
                const int rank=status=="UNKNOWN"?5:status=="FAIL"?4:status=="TIMEOUT"?3:status=="SKIP"?2:0;
                if(rank>severity){severity=rank;failure=status;row.automaticSummary=failureText(stage,status);}
                if(status=="FAIL" || (status=="TIMEOUT" && row.displayFailureSummary.isEmpty()))
                    row.displayFailureSummary=failureText(stage,status);
                phaseDetails.append(QStringLiteral("%1 · %2 · %3 · %4 · %5 → %6")
                    .arg(stageLabel(stage)+QStringLiteral(" / ")+stage,status,result.value("received").toString(),result.value("reason").toString(),
                         result.value("startedAt").toString(),result.value("finishedAt").toString()));
                if(status!="PASS" && !result.value("reason").toString().isEmpty()){
                    if(!row.reason.isEmpty())row.reason+=QStringLiteral("；");
                    row.reason+=stageLabel(stage)+QStringLiteral(": ")+result.value("reason").toString();
                }
            }
            if(!failure.isEmpty())row.localStatus=failure;
            else if(complete)row.localStatus="PASS";
            else if(saved.contains("CYCLE")){
                row.localStatus="SKIP";row.reason=saved.value("CYCLE").value("reason").toString();
            }else row.localStatus=saved.isEmpty()?"UNTESTED":snapshot.state=="RUNNING"?"SENDING":"SKIP";
            // A frozen preparation error proves this point was never dispatched;
            // preserve it across connection changes and project reloads.
            bool attempted=false;
            for(auto it=saved.cbegin();it!=saved.cend();++it){
                const auto status=it.value().value("status").toString();
                if(!status.isEmpty() && status!="SKIP")attempted=true;
            }
            if(!attempted)row.frozenBlockReason=plan.value("error").toString();
            if(!attempted && !saved.isEmpty() && row.frozenBlockReason.isEmpty())row.frozenBlockReason=row.mappingReason;
            row.interruptedBeforeDispatch=snapshot.state=="INTERRUPTED" && saved.isEmpty() && !plan.isEmpty();
            if(row.reason.isEmpty())row.reason=plan.value("error").toString();
            if(row.reason.isEmpty() && !complete && snapshot.state!="RUNNING")row.reason=QStringLiteral("本点所需校核阶段未完整完成。");
            row.received=QStringLiteral("%1/%2 阶段").arg(passedStages).arg(required.size());
        }
        int count=0;bool pass=true;QStringList details;QSet<QString> covered;
        for(const auto *entry:resultsByIoa.value(mapping.masterIoa)){const auto &result=*entry;
            ++count;pass&=result.status=="PASS";
            if(result.status=="PASS")covered.insert(QString::number(result.channel)+"/"+result.stage);
            details.append(QStringLiteral("通道 %1 · %2 · %3 · %4 · %5 · %6").arg(result.channel+1).arg(result.stage,result.status,result.backendObject,result.backendAction,result.note));
        }
        if(cycle)for(int channel:snapshot.context.channels)
            pass&=covered.contains(QString::number(channel)+"/ACTION") && covered.contains(QString::number(channel)+"/RESET");
        row.backendStatus=snapshot.state=="VERIFIED" ? (count>0 && pass?QStringLiteral("一致"):QStringLiteral("异常"))
            :snapshot.sourceFile.isEmpty()?QStringLiteral("待导入日志"):QStringLiteral("待核对");
        row.backendSummary=row.backendStatus;
        if(snapshot.state.isEmpty())row.backendSummary=QStringLiteral("—");
        if(cycle && snapshot.state=="VERIFIED"){
            QStringList edges;
            for(const auto &stage:QStringList{"ACTION","RESET"}){
                bool edgePass=!snapshot.context.channels.isEmpty();
                for(int channel:snapshot.context.channels)edgePass&=covered.contains(QString::number(channel)+"/"+stage);
                for(const auto *result:resultsByIoa.value(mapping.masterIoa))
                    if(result->stage==stage && result->status!="PASS")edgePass=false;
                edges.append((stage=="ACTION"?QStringLiteral("合"):QStringLiteral("分"))+(edgePass?QStringLiteral("一致"):QStringLiteral("异常")));
            }
            row.backendSummary=edges.join(QStringLiteral(" / "));
            if(!pass && !edges.contains(QStringLiteral("合异常")) && !edges.contains(QStringLiteral("分异常")))
                row.backendSummary+=QStringLiteral(" · 其他异常");
        }
        row.status=row.localStatus=="PASS" ? (snapshot.state=="VERIFIED" ? (count>0 && pass?"PASS":"FAIL") : "PENDING")
            :row.localStatus;
        if(snapshot.state=="VERIFIED" && (count==0 || !pass)){
            if(!row.reason.isEmpty())row.reason+=QStringLiteral("；");
            row.reason+=count?details.join(QStringLiteral("；")):QStringLiteral("没有对应的本轮后台核对结果。");
        }
        if(!row.mappingReason.isEmpty() && !row.reason.contains(row.mappingReason))
            row.reason=row.mappingReason+(row.reason.isEmpty()?QString():QStringLiteral("；")+row.reason);
        row.detail=QStringLiteral("主站点号：%1\n主站点名：%2\n104 IOA：%3\nRCD 点号：%4\n61850 Reference：%5\n来源任务：%6\n后台日志：%7\n")
            .arg(mapping.masterPointNo).arg(mapping.masterPointName).arg(mapping.masterIoa).arg(mapping.rcdPointNo)
            .arg(mapping.scdReference,snapshot.context.sourceRunId,snapshot.sourceFile);
        row.detail+=QStringLiteral("\n自动执行阶段：\n")+phaseDetails.join('\n')
            +QStringLiteral("\n\n逐通道后台核对：\n")+details.join('\n');
        if(row.childMemberId>0)row.detail+=QStringLiteral("\n合成点子信号：%1\n子信号 ID：%2\n子信号原始引用：%3\n直接写入所选子信号，不叠加父点极性；通过仍以主站输出为准。")
            .arg(row.childName).arg(row.childMemberId).arg(plan.value("childReference").toString());
        row.detail+=QStringLiteral("\n预期状态：%1\n104 检查：%2 · %3\n后台核对：%4\n本轮结论：%5\n问题说明：%6")
            .arg(row.sent,row.localStatus,row.received,row.backendStatus,row.status,row.reason);
        for(const auto *result:resultsByIoa.value(mapping.masterIoa)){
            if(result->backendEventIndex<0 || result->backendEventIndex>=snapshot.history.size())continue;
            const auto &history=snapshot.history[result->backendEventIndex];
            row.detail+=QStringLiteral("\n后台原始记录 · 行 %1 · %2 · %3 / %4 / %5 / %6 · %7\n%8")
                .arg(history.sourceLine).arg(history.time.toLocalTime().toString(Qt::ISODateWithMs),history.station,history.bay,history.device,history.object,history.action,
                    QString::fromUtf8(QJsonDocument(history.evidence).toJson(QJsonDocument::Indented)));
        }
        row.detail+=QStringLiteral("\n\n104 实收事件：");
        for(const auto *entry:eventsByIoa.value(mapping.masterIoa)){const auto &event=*entry;
            row.detail+=QStringLiteral("\n104 通道 %1：%2 · 品质 %3 · 源时标 %4 · 接收 %5 · 阶段 %6")
                .arg(event.channel+1).arg(event.value?QStringLiteral("合"):QStringLiteral("分")).arg(event.quality)
                .arg(event.sourceTime.toLocalTime().toString(Qt::ISODateWithMs),event.receivedTime.toLocalTime().toString(Qt::ISODateWithMs),event.stage);
        }
        rows.append(row);
    }
    std::sort(rows.begin(),rows.end(),[](const auto &a,const auto &b){return a.mapping.masterPointNo<b.mapping.masterPointNo;});
    return rows;
}
bool StationAutoSummary::completed(const BackendVerificationSnapshot &snapshot)
{
    return snapshot.context.sourceKind=="STATION_AUTO_YX" && snapshot.state=="VERIFIED"
        && snapshot.checkRevisionId>0 && !snapshot.sourceFile.isEmpty();
}
