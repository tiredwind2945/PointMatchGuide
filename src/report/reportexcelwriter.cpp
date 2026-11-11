#include "reportexcelwriter.h"
#include <xlsxdocument.h>
#include <xlsxworksheet.h>
#include <xlsxformat.h>
#include <QBuffer>
#include <QSaveFile>
bool ReportExcelWriter::write(const ReportData &d,const QString &path,QString *error)
{
    QXlsx::Document book;QXlsx::Format heading;heading.setFontBold(true);bool valid=true;
    auto row=[&](int index,const QStringList &cells,bool title=false){for(int i=0;i<cells.size();++i)valid=book.currentWorksheet()->writeString(index,i+1,cells[i],title?heading:QXlsx::Format())&&valid;};
    book.renameSheet(book.currentWorksheet()->sheetName(),QStringLiteral("报告总览"));
    const bool pre=d.mode==QStringLiteral("master_station_simulation");
    const bool master=d.mode==QStringLiteral("master_station_point_match");
    const bool automatic=d.backendLog.sourceKind=="STATION_AUTO_YX";
    row(1,{d.title},true);int n=3;
    for(const auto &pair:QVector<QStringList>{{"工程",d.projectName},{"厂站",d.station},{"生成时间",d.generatedTime},{"统计范围",automatic?QStringLiteral("本轮冻结主站遥信、104 实收及后台日志核对，同一任务"):pre?QStringLiteral("本次厂站侧人工预验收，非外部调度主站正式验收"):master?QStringLiteral("所选厂站任务冻结点集，每点按最后记录计一次；主站验收结论未提供"):QStringLiteral("当前工程可测试点的最近已保存结果，非单轮任务")},{"报告编号",d.reportId},{"签署人",d.signedBy},{"签署时间",d.signedAt},{automatic?"本轮主站遥信（点）":master?"任务点数":"可测试点",QString::number(d.total)},{automatic?"已判定（点）":"已执行",QString::number(d.executed)},{pre?"人工确认通过":master?"本地更新成功":automatic?"通过（点）":"通过",QString::number(d.pass)},{automatic?"异常（点）":"异常",QString::number(d.fail)},{automatic?"未执行（点）":"未执行",QString::number(d.unexecuted)},{automatic?"通过率（本批全部遥信）":pre?"人工通过率（已确认）":master?"本地成功率（已处理）":"通过率（已执行）",QString::number(d.rate,'f',1)+"%"}})row(n++,pair);
    if(automatic) {
        row(++n,{"后台一致（条）",QString::number(d.backendPass)});
        row(++n,{"后台可疑（条）",QString::number(d.backendSuspect)});
        row(++n,{"后台缺报/多报等异常（条）",QString::number(d.backendNotFound)});
        row(++n,{"后台统计口径","按事件计数；同一点的各通道、各变位阶段分别核对，一个点可能对应多条事件。"});
    }
    for(const auto &note:d.contextNotes)row(++n,{note});
    row(++n,{"类型",master?"任务点数":"可测试","已执行",master?"本地更新成功":"通过","异常","未执行"},true);
    for(const auto&s:d.typeStats)row(++n,{s.type,QString::number(s.total),QString::number(s.executed),QString::number(s.pass),QString::number(s.fail),QString::number(s.unexecuted)});
    book.setColumnWidth(1,6,26);book.setColumnWidth(2,2,65);
    if(master) {
        row(++n,{"任务执行覆盖率",QString::number(d.total?100.0*d.executed/d.total:0.0,'f',1)+"%"});
        row(++n,{"任务编号",d.taskId});row(++n,{"运行ID",QString::number(d.runId)});row(++n,{"任务创建人",d.operatorName});
        row(++n,{"运行状态",d.runState});row(++n,{"开始时间",d.runStartTime});row(++n,{"结束时间",d.runFinishTime});
        book.addSheet(QStringLiteral("主厂站执行明细"));
        row(1,{"状态","主站点名","IOA","类型","接收值","转换值","104品质","IED","Reference","原因","时间"},true);
        n=2;for(const auto &r:d.rows)row(n++,{r.status,r.name,QString::number(r.ioa),r.type,r.recv,r.converted,r.quality,r.ied,r.ref,r.reason,r.testTime});
        book.setColumnWidth(1,11,26);book.setColumnWidth(9,9,48);
    } else if(pre) {
        row(++n,{"运行状态",d.runState});row(++n,{"开始时间",d.runStartTime});row(++n,{"结束时间",d.runFinishTime});
        book.addSheet(QStringLiteral("人工预验收明细"));row(1,{"人工结论","主站点名","IOA","类型","104接收/命令值","变比转换值","品质","协议时标","现场说明","确认人","确认时间","104通道","各通道动作时间","各通道复归时间","主站点号"},true);
        QXlsx::Format evidenceFormat; evidenceFormat.setTextWrap(true);
        n=2;for(const auto &r:d.rows) {
            row(n,{r.status,r.name,QString::number(r.ioa),r.type,r.recv,r.converted,r.quality,r.testTime,r.reason,r.acceptorName,r.acceptanceTime,r.channelResults,r.actionTime,r.resetTime,r.pointNumber});
            for(int i=0;i<3;++i)valid=book.currentWorksheet()->writeString(n,12+i,QStringList{r.channelResults,r.actionTime,r.resetTime}[i],evidenceFormat)&&valid;
            book.setRowHeight(n, qMax(60, r.channelResults.count('\n') * 45 + 70)); ++n;
        }
        book.setColumnWidth(1,14,28); book.setColumnWidth(12,12,75); book.setColumnWidth(13,14,45);
        for (const auto &type : {QStringLiteral("遥信"), QStringLiteral("遥测")}) {
            bool hasType = false;
            for (const auto &r : d.rows) hasType |= r.type == type;
            if (!hasType) continue;
            book.addSheet(type + QStringLiteral("验收报告"));
            const bool yx = type == QStringLiteral("遥信");
            row(1, yx ? QStringList{"点号", "遥信名称", "动作时间", "复归时间", "验收时间", "验收人", "验收状态", "IOA"}
                      : QStringList{"点号", "遥测名称", "各通道遥测值", "验收时间", "验收人", "验收状态", "IOA"}, true);
            n = 2;
            for (const auto &r : d.rows) if (r.type == type) {
                const QStringList cells = yx
                    ? QStringList{r.pointNumber,r.name,r.actionTime,r.resetTime,r.acceptanceTime,r.acceptorName,r.status,QString::number(r.ioa)}
                    : QStringList{r.pointNumber,r.name,r.channelValues,r.acceptanceTime,r.acceptorName,r.status,QString::number(r.ioa)};
                for (int i=0; i<cells.size(); ++i)
                    valid = book.currentWorksheet()->writeString(n,i+1,cells[i],evidenceFormat) && valid;
                book.setRowHeight(n, qMax(45, (r.channelResults.count('\n') + 1) * 24));
                ++n;
            }
            book.setColumnWidth(1,8,24); book.setColumnWidth(2,2,40);
            book.setColumnWidth(3,yx ? 4 : 3,60);
        }
    } else {
    book.addSheet(QStringLiteral("逐点验收明细"));
    row(1,{"结果","点名","IOA","类型","引用","测试值","实收值","误差","原因","测试时间","动作时间","复归时间","验收时间","验收人","通道结果"},true);
    n=2;for(const auto&r:d.rows)row(n++,{r.status,r.name,QString::number(r.ioa),r.type,r.ref,r.sent,r.recv,QString::number(r.error),r.reason,r.testTime,r.actionTime,r.resetTime,r.acceptanceTime,r.acceptorName,r.channelResults});
    book.setColumnWidth(1,15,25);book.setColumnWidth(2,2,38);book.setColumnWidth(5,5,48);
    book.addSheet(QStringLiteral("后台事件核对"));
    row(1,{"名称","IOA","后台对象","后台动作","后台时间","结果","原因"},true);
    n=2;for(const auto&r:d.backendResults)row(n++,{r.name,QString::number(r.ioa),r.backendObject,r.backendAction,r.backendTime.toString("yyyy-MM-dd HH:mm:ss.zzz"),r.status,r.note});
    book.setColumnWidth(1,7,32);
    }
    if(d.backendLog.runId>0) {
        const auto &log=d.backendLog;const bool strict=log.checkKind=="SOE";book.addSheet(strict?QStringLiteral("SOE核对来源"):QStringLiteral("普通日志核对来源"));n=1;
        for(const auto &pair:QVector<QStringList>{{"轮次",QString::number(log.runId)},{"状态",log.runState},{"后台日志",log.sourceFile},
            {"日志SHA-256",log.sourceSha256},{"日志修订ID",QString::number(log.historyRevisionId)},{"核对修订ID",QString::number(log.checkRevisionId)},
            {"核对人",log.checkedBy},{"核对时间",log.checkedAt},{"当时源事件数",QString::number(log.sourceEventCount)},
            {"核对方式",log.checkKind},{"名称阈值",QString::number(log.nameThreshold,'g',17)},{"候选窗(s)",QString::number(log.windowSeconds)},
            {"范围说明",log.reason}})row(n++,pair);
        if(strict)row(n++,{"源时标容差(ms)",QString::number(log.toleranceMs)});
        book.setColumnWidth(1,2,60);
        const auto evidenceSheet=[&](const QString &name,const QStringList &headers,const QVector<QStringList> &rows){
            book.addSheet(name);row(1,headers,true);int index=2;for(const auto &values:rows)row(index++,values);book.setColumnWidth(1,qMax(1,int(headers.size())),26);
        };
        evidenceSheet(strict?QStringLiteral("SOE完整结果"):QStringLiteral("普通日志完整结果"),log.resultHeaders,log.resultRows);
        evidenceSheet(strict?QStringLiteral("SOE实收事件"):QStringLiteral("普通日志实收事件"),log.masterHeaders,log.masterRows);
        evidenceSheet(strict?QStringLiteral("SOE后台原始日志"):QStringLiteral("普通后台原始日志"),log.historyHeaders,log.historyRows);
        evidenceSheet(strict?QStringLiteral("SOE日志修订台账"):QStringLiteral("普通日志修订台账"),log.historyRevisionHeaders,log.historyRevisionRows);
        evidenceSheet(strict?QStringLiteral("SOE核对修订台账"):QStringLiteral("普通核对修订台账"),log.checkRevisionHeaders,log.checkRevisionRows);
        evidenceSheet(strict?QStringLiteral("SOE全过程审计"):QStringLiteral("普通日志全过程审计"),log.lifecycleHeaders,log.lifecycleRows);
        evidenceSheet(strict?QStringLiteral("SOE历史日志原文"):QStringLiteral("普通历史日志原文"),log.historicalLogHeaders,log.historicalLogRows);
        evidenceSheet(strict?QStringLiteral("SOE历史核对结果"):QStringLiteral("普通历史核对结果"),log.historicalResultHeaders,log.historicalResultRows);
        evidenceSheet(strict?QStringLiteral("SOE全程源事件"):QStringLiteral("普通全程源事件"),log.masterHeaders,log.allMasterRows);
    }
    if(!d.auditHeaders.isEmpty()){book.addSheet(master?QStringLiteral("104接收与重试记录"):QStringLiteral("接收与命令记录"));row(1,d.auditHeaders,true);n=2;for(const auto &r:d.auditRows)row(n++,r);book.setColumnWidth(1,d.auditHeaders.size(),28);}
    if(!d.lifecycleHeaders.isEmpty()){book.addSheet(QStringLiteral("任务生命周期"));row(1,d.lifecycleHeaders,true);n=2;for(const auto &r:d.lifecycleRows)row(n++,r);book.setColumnWidth(1,d.lifecycleHeaders.size(),32);}
    if((d.mode=="station_remote_check" || master || (pre && d.soe.runId>0)) && !automatic) {
        const auto &soe=d.soe;
        book.addSheet(QStringLiteral("SOE专项核对"));n=1;
        for(const auto &pair:QVector<QStringList>{{"专项结论",soe.status},{"来源类型",soe.sourceKind},{"来源批次",soe.sourceRunId},
            {"核对轮次",QString::number(soe.runId)},{"轮次状态",soe.runState},{"操作员",soe.operatorName},{"后台日志",soe.sourceFile},
            {"核对方式",soe.checkKind},{"源时标容差(ms)",QString::number(soe.toleranceMs)},
            {"名称阈值",QString::number(soe.nameThreshold,'g',17)},{"候选窗(s)",QString::number(soe.windowSeconds)},{"原因",soe.reason},
            {"日志SHA-256",soe.sourceSha256},{"日志修订ID",QString::number(soe.historyRevisionId)},{"核对修订ID",QString::number(soe.checkRevisionId)},
            {"核对人",soe.checkedBy},{"核对时间",soe.checkedAt},{"当时源事件数",QString::number(soe.sourceEventCount)},
            {"范围说明",QStringLiteral("本来源批次实收变位与后台核对；本地执行、全动作/复归覆盖及外部主站正式验收分别判断。")}})row(n++,pair);
        book.setColumnWidth(1,2,60);
        const auto evidenceSheet=[&](const QString &name,const QStringList &headers,const QVector<QStringList> &rows){
            book.addSheet(name);row(1,headers,true);int index=2;for(const auto &values:rows)row(index++,values);book.setColumnWidth(1,qMax(1,int(headers.size())),26);
        };
        evidenceSheet(QStringLiteral("SOE事件级结果"),soe.resultHeaders,soe.resultRows);
        evidenceSheet(QStringLiteral("SOE实收原始事件"),soe.masterHeaders,soe.masterRows);
        evidenceSheet(QStringLiteral("SOE后台原始日志"),soe.historyHeaders,soe.historyRows);
        evidenceSheet(QStringLiteral("SOE日志修订台账"),soe.historyRevisionHeaders,soe.historyRevisionRows);
        evidenceSheet(QStringLiteral("SOE核对修订台账"),soe.checkRevisionHeaders,soe.checkRevisionRows);
        evidenceSheet(QStringLiteral("SOE全过程审计"),soe.lifecycleHeaders,soe.lifecycleRows);
        evidenceSheet(QStringLiteral("SOE历史日志原文"),soe.historicalLogHeaders,soe.historicalLogRows);
        evidenceSheet(QStringLiteral("SOE历史核对结果"),soe.historicalResultHeaders,soe.historicalResultRows);
        evidenceSheet(QStringLiteral("SOE全程源事件"),soe.masterHeaders,soe.allMasterRows);
        book.addSheet(QStringLiteral("SOE冻结依据"));n=1;for(const auto &line:soe.basis.split('\n'))row(n++,{line});book.setColumnWidth(1,1,120);
    }
    if(!d.taskBasis.isEmpty()) {
        book.addSheet(QStringLiteral("任务依据快照"));row(1,{"任务编号",d.taskId},true);row(2,{"创建人",d.operatorName});
        n=4;for(const auto &line:d.taskBasis.split('\n'))row(n++,{line});book.setColumnWidth(1,1,120);
    }
    bool hasStrategy=false;for(const auto& r:d.rows)hasStrategy |= (r.sent==QStringLiteral("0→1→0") || r.sent==QStringLiteral("延时自动复归") || r.sent==QStringLiteral("合成逻辑") || r.sent==QStringLiteral("通讯中断") || r.sent==QStringLiteral("遥测自动") || r.sent==QStringLiteral("全点遥信"));
    if(hasStrategy) {
        book.addSheet(QStringLiteral("自动策略过程"));row(1,{"点名","IOA","过程证据"},true);n=2;
        for(const auto& r:d.rows) if((r.sent==QStringLiteral("0→1→0") || r.sent==QStringLiteral("延时自动复归") || r.sent==QStringLiteral("合成逻辑") || r.sent==QStringLiteral("通讯中断") || r.sent==QStringLiteral("遥测自动") || r.sent==QStringLiteral("全点遥信")))
            for(const auto& line:r.channelResults.split('\n')) row(n++,{r.name,QString::number(r.ioa),line});
        book.setColumnWidth(1,1,30);book.setColumnWidth(2,2,14);book.setColumnWidth(3,3,145);
    }
    QBuffer bytes;
    if(!valid||!book.saveAs(&bytes)){if(error)*error=QStringLiteral("Excel 生成失败。");return false;}
    QSaveFile file(path);
    if(!file.open(QIODevice::WriteOnly)||file.write(bytes.data())!=bytes.data().size()||!file.commit()){if(error)*error=file.errorString();return false;}
    return true;
}
