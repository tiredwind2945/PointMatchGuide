#include "backendverificationexport.h"
#include <xlsxdocument.h>
#include <xlsxworksheet.h>
#include <xlsxformat.h>
#include <QSaveFile>
#include <QBuffer>
#include <QJsonDocument>
#include <QJsonArray>
#include <QFileInfo>

QString BackendVerificationExport::write(const QString &path,const QVector<BackendVerifyResult>&results)
{
    BackendVerificationSnapshot snapshot;snapshot.results=results;return write(path,snapshot);
}

QString BackendVerificationExport::write(const QString &path,const BackendVerificationSnapshot &snapshot)
{
    const auto &results=snapshot.results;
    if(results.isEmpty())return QStringLiteral("暂无已保存的比对结果。");
    if(QFileInfo::exists(path))return QStringLiteral("目标文件已存在，请另选文件名。");
    QXlsx::Document workbook;
    const QStringList headers={"结果","主站点表名称","104 IOA","模拟主站值","源端时标","主站接收时间","后台时间","厂站","间隔","装置","后台对象","后台动作","备注","通道","时差(ms，后台减源端)","时标质量","阶段","映射ID","实收索引","后台索引"};
    QXlsx::Format title;title.setFontBold(true);
    for(int c=0;c<headers.size();++c)workbook.currentWorksheet()->writeString(1,c+1,headers[c],title);
    auto time=[](const QDateTime &t){return t.toString("yyyy-MM-dd HH:mm:ss.zzz");};
    for(int i=0;i<results.size();++i){const auto&r=results[i];const QStringList cells={r.status,r.name,QString::number(r.ioa),r.sent,time(r.sourceTime),time(r.receivedTime),time(r.backendTime),r.backendStation,r.backendBay,r.backendDevice,r.backendObject,r.backendAction,r.note,QString::number(r.channel+1),r.hasDelta?QString::number(r.deltaMs):QString(),r.timeQuality,r.stage,QString::number(r.mappingId),QString::number(r.masterEventIndex),QString::number(r.backendEventIndex)};
        for(int c=0;c<cells.size();++c)if(!workbook.currentWorksheet()->writeString(i+2,c+1,cells[c]))return QStringLiteral("Excel 单元格写入失败。");
    }
    workbook.setColumnWidth(1,headers.size(),22);workbook.setColumnWidth(2,2,38);workbook.setColumnWidth(13,13,50);
    bool valid=true;
    const auto row=[&](int index,const QStringList &cells){for(int c=0;c<cells.size();++c)valid=workbook.currentWorksheet()->writeString(index,c+1,cells[c])&&valid;};
    workbook.addSheet(QStringLiteral("核对依据"));
    int n=1;
    for(const auto &pair:QVector<QStringList>{{"来源类型",snapshot.context.sourceKind},{"来源批次",snapshot.context.sourceRunId},{"核对轮次",QString::number(snapshot.runId)},
        {"轮次状态",snapshot.state},{"操作员",snapshot.context.operatorName},{"后台日志",snapshot.sourceFile},{"核对方式",snapshot.checkKind},
        {"后台文件SHA-256",snapshot.sourceSha256},{"日志修订ID",QString::number(snapshot.historyRevisionId)},{"核对修订ID",QString::number(snapshot.checkRevisionId)},
        {"源时标容差(ms)",QString::number(snapshot.toleranceMs)},{"名称阈值",QString::number(snapshot.nameThreshold,'g',17)},{"候选窗(s)",QString::number(snapshot.windowSeconds)},{"结束原因",snapshot.finishReason}})row(n++,pair);
    QStringList channels,ioas;for(int channel:snapshot.context.channels)channels.append(QString::number(channel+1));for(quint32 ioa:snapshot.context.expectedIoas)ioas.append(QString::number(ioa));
    row(n++,{"参与通道",channels.join(',')});row(n++,{"预期IOA",ioas.join(',')});
    for(const auto &line:QString::fromUtf8(QJsonDocument(snapshot.context.basis).toJson(QJsonDocument::Indented)).split('\n'))row(n++,{line});
    row(n++,{"冻结映射ID","主站点ID","RCD点ID","RCD点号","类型","主站名称","RCD名称","RCD引用","间隔ID","间隔名称","归属来源","主站间隔ID","主站间隔名称","主站点号","主站IOA","61850引用","RCD极性"});
    for(const auto &point:snapshot.context.mappings)row(n++,{QString::number(point.id),QString::number(point.masterPointId),QString::number(point.rcdPointId),
        QString::number(point.rcdPointNo),QString::number(point.rcdPointType),point.masterPointName,point.rcdPointName,point.rcdReference,
        QString::number(point.bayId),point.bayName,point.baySource,QString::number(point.masterBayId),point.masterBayName,
        QString::number(point.masterPointNo),QString::number(point.masterIoa),point.scdReference,QString::number(point.rcdNegative)});
    workbook.setColumnWidth(1,2,60);
    workbook.setColumnWidth(3,13,24);workbook.setColumnWidth(10,10,36);workbook.setColumnWidth(13,13,36);
    workbook.addSheet(QStringLiteral("104实收SOE"));
    row(1,{"事件索引","104 IOA","实收值","品质","源端时标","本机接收时间","通道","ASDU类型","传送原因","完整协议时标","阶段","本次采集开始时间"});
    n=2;for(int i=0;i<snapshot.master.size();++i){const auto &event=snapshot.master[i];row(n++,{QString::number(i),QString::number(event.ioa),event.value?QStringLiteral("合"):QStringLiteral("分"),QString::number(event.quality),time(event.sourceTime),time(event.receivedTime),QString::number(event.channel+1),QString::number(event.typeId),QString::number(event.cause),event.hasFullTimestamp?QStringLiteral("是"):QStringLiteral("否"),event.stage,time(event.captureStartedAt)});}
    workbook.setColumnWidth(1,12,24);
    workbook.addSheet(QStringLiteral("后台原始日志"));
    row(1,{"事件索引","序号","等级","后台时间","厂站","间隔","装置","对象","动作","源行号","原始证据"});
    n=2;for(int i=0;i<snapshot.history.size();++i){const auto &event=snapshot.history[i];row(n++,{QString::number(i),QString::number(event.seq),event.level,time(event.time),event.station,event.bay,event.device,event.object,event.action,QString::number(event.sourceLine),QString::fromUtf8(QJsonDocument(event.evidence).toJson(QJsonDocument::Compact))});}
    workbook.setColumnWidth(1,9,28);
    workbook.addSheet(QStringLiteral("日志修订台账"));row(1,{"日志修订ID","运行ID","修订号","操作员","时间","文件","文件SHA-256","事件数"});
    n=2;for(const auto &revision:snapshot.historyRevisions)row(n++,{QString::number(revision.id),QString::number(revision.runId),QString::number(revision.revision),revision.operatorName,time(revision.createdAt),revision.sourceFile,revision.sha256,QString::number(revision.events.size())});
    workbook.setColumnWidth(1,8,28);
    workbook.addSheet(QStringLiteral("核对修订台账"));row(1,{"核对修订ID","运行ID","修订号","日志修订ID","源事件数","操作员","时间","核对方式","名称阈值","候选窗(s)","容差(ms)","结果数"});
    n=2;for(const auto &revision:snapshot.checkRevisions)row(n++,{QString::number(revision.id),QString::number(revision.runId),QString::number(revision.revision),QString::number(revision.historyRevisionId),QString::number(revision.sourceEventCount),revision.operatorName,time(revision.createdAt),revision.checkKind,QString::number(revision.nameThreshold,'g',17),QString::number(revision.windowSeconds),QString::number(revision.toleranceMs),QString::number(revision.results.size())});
    workbook.setColumnWidth(1,12,26);
    workbook.addSheet(QStringLiteral("采集与继验审计"));row(1,{"事件ID","运行ID","操作","状态","操作员","时间","源事件数","原因"});
    n=2;for(const auto &event:snapshot.lifecycle)row(n++,{QString::number(event.id),QString::number(event.runId),event.action,event.state,event.operatorName,time(event.timestamp),QString::number(event.sourceEventCount),event.reason});
    workbook.setColumnWidth(1,8,28);
    workbook.addSheet(QStringLiteral("历史日志原始事件"));row(1,{"日志修订ID","日志修订号","事件索引","序号","等级","后台时间","厂站","间隔","装置","对象","动作","源行号","原始证据"});
    n=2;for(const auto &revision:snapshot.historyRevisions)for(int i=0;i<revision.events.size();++i){const auto &event=revision.events[i];row(n++,{QString::number(revision.id),QString::number(revision.revision),QString::number(i),QString::number(event.seq),event.level,time(event.time),event.station,event.bay,event.device,event.object,event.action,QString::number(event.sourceLine),QString::fromUtf8(QJsonDocument(event.evidence).toJson(QJsonDocument::Compact))});}
    workbook.setColumnWidth(1,11,28);
    workbook.addSheet(QStringLiteral("历史核对完整结果"));row(1,QStringList{"核对修订ID","核对修订号","日志修订ID","当时源事件数"}+headers);
    n=2;for(const auto &revision:snapshot.checkRevisions)for(const auto &result:revision.results)row(n++,{QString::number(revision.id),QString::number(revision.revision),QString::number(revision.historyRevisionId),QString::number(revision.sourceEventCount),
        result.status,result.name,QString::number(result.ioa),result.sent,time(result.sourceTime),time(result.receivedTime),time(result.backendTime),result.backendStation,result.backendBay,result.backendDevice,
        result.backendObject,result.backendAction,result.note,QString::number(result.channel+1),result.hasDelta?QString::number(result.deltaMs):QString(),result.timeQuality,result.stage,QString::number(result.mappingId),QString::number(result.masterEventIndex),QString::number(result.backendEventIndex)});
    workbook.setColumnWidth(1,headers.size()+4,26);
    workbook.addSheet(QStringLiteral("全过程源事件"));row(1,{"事件索引","104 IOA","实收值","品质","源端时标","本机接收时间","通道","ASDU类型","传送原因","完整协议时标","阶段","本次采集开始时间"});
    const auto &allMaster=snapshot.allMaster.isEmpty()?snapshot.master:snapshot.allMaster;
    n=2;for(int i=0;i<allMaster.size();++i){const auto &event=allMaster[i];row(n++,{QString::number(i),QString::number(event.ioa),event.value?QStringLiteral("合"):QStringLiteral("分"),QString::number(event.quality),time(event.sourceTime),time(event.receivedTime),QString::number(event.channel+1),QString::number(event.typeId),QString::number(event.cause),event.hasFullTimestamp?QStringLiteral("是"):QStringLiteral("否"),event.stage,time(event.captureStartedAt)});}
    workbook.setColumnWidth(1,12,24);
    if(!valid)return QStringLiteral("Excel 证据写入失败。");
    workbook.selectSheet(0); // 保留原明细导出打开后首先展示核对结果的行为。
    // QXlsx closes its output device; keep it separate from the atomic destination.
    QBuffer archive;
    if(!workbook.saveAs(&archive))return QStringLiteral("Excel 文件生成失败。");
    QSaveFile file(path);
    if(!file.open(QIODevice::WriteOnly))return file.errorString();
    if(file.write(archive.data())!=archive.data().size()){file.cancelWriting();return QStringLiteral("Excel 文件写入失败。");}
    return file.commit()?QString():file.errorString();
}
