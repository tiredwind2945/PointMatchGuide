#include "backendverificationexport.h"
#include <xlsxdocument.h>
#include <xlsxworksheet.h>
#include <xlsxformat.h>
#include <QSaveFile>
#include <QBuffer>

QString BackendVerificationExport::write(const QString &path,const QVector<BackendVerifyResult>&results)
{
    if(results.isEmpty())return QStringLiteral("暂无已保存的比对结果。");
    QXlsx::Document workbook;
    const QStringList headers={"结果","主站点表名称","104 IOA","模拟主站值","源端时标","主站接收时间","后台时间","厂站","间隔","装置","后台对象","后台动作","备注"};
    QXlsx::Format title;title.setFontBold(true);
    for(int c=0;c<headers.size();++c)workbook.currentWorksheet()->writeString(1,c+1,headers[c],title);
    auto time=[](const QDateTime &t){return t.toString("yyyy-MM-dd HH:mm:ss.zzz");};
    for(int i=0;i<results.size();++i){const auto&r=results[i];const QStringList cells={r.status,r.name,QString::number(r.ioa),r.sent,time(r.sourceTime),time(r.receivedTime),time(r.backendTime),r.backendStation,r.backendBay,r.backendDevice,r.backendObject,r.backendAction,r.note};
        for(int c=0;c<cells.size();++c)if(!workbook.currentWorksheet()->writeString(i+2,c+1,cells[c]))return QStringLiteral("Excel 单元格写入失败。");
    }
    workbook.setColumnWidth(1,13,22);workbook.setColumnWidth(2,2,38);workbook.setColumnWidth(13,13,50);
    // QXlsx closes its output device; keep it separate from the atomic destination.
    QBuffer archive;
    if(!workbook.saveAs(&archive))return QStringLiteral("Excel 文件生成失败。");
    QSaveFile file(path);
    if(!file.open(QIODevice::WriteOnly))return file.errorString();
    if(file.write(archive.data())!=archive.data().size()){file.cancelWriting();return QStringLiteral("Excel 文件写入失败。");}
    return file.commit()?QString():file.errorString();
}
