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
    row(1,{d.title},true);int n=3;
    for(const auto &pair:QVector<QStringList>{{"工程",d.projectName},{"厂站",d.station},{"生成时间",d.generatedTime},{"统计范围",pre?QStringLiteral("本次厂站侧人工预验收，非外部调度主站正式验收"):master?QStringLiteral("最近一次主厂站运行的本地 P6 处理记录，非外部验收结论"):QStringLiteral("当前工程可测试点的最近已保存结果，非单轮任务")},{"报告编号",d.reportId},{"签署人",d.signedBy},{"签署时间",d.signedAt},{"可测试点",QString::number(d.total)},{"已执行",QString::number(d.executed)},{pre?"人工确认通过":master?"本地更新成功":"通过",QString::number(d.pass)},{"异常",QString::number(d.fail)},{"未执行",QString::number(d.unexecuted)},{pre?"人工通过率（已确认）":master?"本地成功率（已处理）":"通过率（已执行）",QString::number(d.rate,'f',1)+"%"}})row(n++,pair);
    for(const auto &note:d.contextNotes)row(++n,{note});
    row(++n,{"类型","可测试","已执行","通过","异常","未执行"},true);
    for(const auto&s:d.typeStats)row(++n,{s.type,QString::number(s.total),QString::number(s.executed),QString::number(s.pass),QString::number(s.fail),QString::number(s.unexecuted)});
    book.setColumnWidth(1,6,26);book.setColumnWidth(2,2,65);
    if(master) {
        row(++n,{"运行状态",d.runState});row(++n,{"开始时间",d.runStartTime});row(++n,{"结束时间",d.runFinishTime});
        book.addSheet(QStringLiteral("主厂站执行明细"));
        row(1,{"状态","RCD点名","IOA","类型","接收值","转换值","104品质","IED","Reference","原因","时间"},true);
        n=2;for(const auto &r:d.rows)row(n++,{r.status,r.name,QString::number(r.ioa),r.type,r.recv,r.converted,r.quality,r.ied,r.ref,r.reason,r.testTime});
        book.setColumnWidth(1,11,26);book.setColumnWidth(9,9,48);
    } else if(pre) {
        row(++n,{"运行状态",d.runState});row(++n,{"开始时间",d.runStartTime});row(++n,{"结束时间",d.runFinishTime});
        book.addSheet(QStringLiteral("人工预验收明细"));row(1,{"人工结论","主站点名","IOA","类型","104接收/命令值","变比转换值","品质","协议时标","现场说明","确认人","确认时间","104通道","各通道动作时间","各通道复归时间"},true);
        QXlsx::Format evidenceFormat; evidenceFormat.setTextWrap(true);
        n=2;for(const auto &r:d.rows) {
            row(n,{r.status,r.name,QString::number(r.ioa),r.type,r.recv,r.converted,r.quality,r.testTime,r.reason,r.acceptorName,r.acceptanceTime,r.channelResults,r.actionTime,r.resetTime});
            for(int i=0;i<3;++i)valid=book.currentWorksheet()->writeString(n,12+i,QStringList{r.channelResults,r.actionTime,r.resetTime}[i],evidenceFormat)&&valid;
            book.setRowHeight(n, qMax(60, r.channelResults.count('\n') * 45 + 70)); ++n;
        }
        book.setColumnWidth(1,14,28); book.setColumnWidth(12,12,75); book.setColumnWidth(13,14,45);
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
    if(!d.auditHeaders.isEmpty()){book.addSheet(QStringLiteral("接收与命令记录"));row(1,d.auditHeaders,true);n=2;for(const auto &r:d.auditRows)row(n++,r);book.setColumnWidth(1,d.auditHeaders.size(),28);}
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
