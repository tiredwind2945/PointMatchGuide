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
    row(1,{d.title},true);int n=3;
    for(const auto &pair:QVector<QStringList>{{"工程",d.projectName},{"厂站",d.station},{"生成时间",d.generatedTime},{"统计范围","当前工程可测试点的最近已保存结果，非单轮任务"},{"报告编号",d.reportId},{"签署人",d.signedBy},{"签署时间",d.signedAt},{"可测试点",QString::number(d.total)},{"已执行",QString::number(d.executed)},{"通过",QString::number(d.pass)},{"异常",QString::number(d.fail)},{"未执行",QString::number(d.unexecuted)},{"通过率（已执行）",QString::number(d.rate,'f',1)+"%"}})row(n++,pair);
    row(++n,{"类型","可测试","已执行","通过","异常","未执行"},true);
    for(const auto&s:d.typeStats)row(++n,{s.type,QString::number(s.total),QString::number(s.executed),QString::number(s.pass),QString::number(s.fail),QString::number(s.unexecuted)});
    book.setColumnWidth(1,6,26);book.setColumnWidth(2,2,65);
    book.addSheet(QStringLiteral("逐点验收明细"));
    row(1,{"结果","点名","IOA","类型","引用","测试值","实收值","误差","原因","测试时间","动作时间","复归时间","验收时间","验收人","通道结果"},true);
    n=2;for(const auto&r:d.rows)row(n++,{r.status,r.name,QString::number(r.ioa),r.type,r.ref,r.sent,r.recv,QString::number(r.error),r.reason,r.testTime,r.actionTime,r.resetTime,r.acceptanceTime,r.acceptorName,r.channelResults});
    book.setColumnWidth(1,15,25);book.setColumnWidth(2,2,38);book.setColumnWidth(5,5,48);
    book.addSheet(QStringLiteral("后台事件核对"));
    row(1,{"名称","IOA","后台对象","后台动作","后台时间","结果","原因"},true);
    n=2;for(const auto&r:d.backendResults)row(n++,{r.name,QString::number(r.ioa),r.backendObject,r.backendAction,r.backendTime.toString("yyyy-MM-dd HH:mm:ss.zzz"),r.status,r.note});
    book.setColumnWidth(1,7,32);
    QBuffer bytes;
    if(!valid||!book.saveAs(&bytes)){if(error)*error=QStringLiteral("Excel 生成失败。");return false;}
    QSaveFile file(path);
    if(!file.open(QIODevice::WriteOnly)||file.write(bytes.data())!=bytes.data().size()||!file.commit()){if(error)*error=file.errorString();return false;}
    return true;
}
