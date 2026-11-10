#include "pointmatchreportexport.h"
#include "store/metadata/accountrepository.h"
#include "report/reportexcelwriter.h"
#include "report/reportpdfwriter.h"
#include "report/reportintegrity.h"
#include "store/metadata/reportauditstore.h"
#include "pointmatch/common/core/projectmode.h"
#include "pointmatch/masterstationsimulation/report/preacceptancereportbuilder.h"
#include "pointmatch/sequenceforwarding/report/sequenceforwardingreportexport.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUuid>

PointMatchReportExportResult PointMatchReportExport::write(ReportData data,const QString &destination,const QString &configPath, int scope)
{
    return writeForUser(std::move(data),destination,configPath,{},scope);
}
PointMatchReportExportResult PointMatchReportExport::writeForUser(ReportData data,const QString &destination,const QString &configPath,const UserInfo &user, int scope)
{
    PointMatchReportSnapshot snapshot;snapshot.data=std::move(data);
    return writeSnapshotForUser(std::move(snapshot),destination,configPath,user,scope);
}
PointMatchReportExportResult PointMatchReportExport::writeSnapshotForUser(PointMatchReportSnapshot snapshot,const QString &destination,const QString &configPath,const UserInfo &user, int scope)
{
    auto &data=snapshot.data;
    PointMatchReportExportResult out;
#if POINTMATCH_ENABLE_TEST_SECURITY
    AccountRequest request;request.kind=AccountRequest::Check;request.actor=user;
    const auto authorization=AccountRepository::run(configPath,request);
    if(!authorization.error.isEmpty()){out.error=authorization.error;return out;}
#endif
    if(!snapshot.error.isEmpty() || !ProjectMode::isValid(data.mode) || data.rows.isEmpty()){out.error=QStringLiteral("没有可导出的执行结果。");return out;}
    if (data.mode == QLatin1String(ProjectMode::kMasterStationSimulation)) {
        out.error = PreAcceptanceReportBuilder::selectReportType(data, scope);
        if (!out.error.isEmpty()) return out;
    } else if (scope != 0) { out.error = QStringLiteral("当前模式不支持该报告范围。"); return out; }
    const QFileInfo target(destination);const auto suffix=target.suffix().toLower();
    if(suffix!="xlsx"&&suffix!="pdf"){out.error=QStringLiteral("请选择 .xlsx 或 .pdf 文件。");return out;}
    const auto path=target.absoluteFilePath();const auto manifest=path+".sha256.json";
    if(QFileInfo::exists(path)||QFileInfo::exists(manifest)){out.error=QStringLiteral("目标报告或完整性清单已存在，请另选文件名以保留原报告。");return out;}
    QTemporaryDir staging(target.absolutePath()+"/.report-XXXXXX");
    if(!staging.isValid()){out.error=QStringLiteral("无法创建报告临时目录。");return out;}
    data.reportId=QUuid::createUuid().toString(QUuid::WithoutBraces);data.signedBy=user.id>0?user.username:QStringLiteral("本地操作员");data.signedAt=QDateTime::currentDateTime().toString(Qt::ISODateWithMs);
    // Only legacy point results can span several executions; automatic reports freeze one task.
    if(data.mode==QLatin1String(ProjectMode::kStationRemoteCheck)
        && data.backendLog.sourceKind!="STATION_AUTO_YX")data.title+=QStringLiteral("（最近结果汇总）");
    const auto temporary=staging.filePath(target.fileName());
    bool written=false;
    if(data.mode==QLatin1String(ProjectMode::kSequenceForwarding)) {
        if(!snapshot.sequenceRun.isValid()){out.error=QStringLiteral("缺少顺序转发批次快照。");return out;}
        written=suffix=="xlsx"
            ? SequenceForwardingReportExport::exportExcel(temporary,data.projectName,snapshot.sequenceRun,snapshot.sequenceResults,snapshot.sequenceAttempts,data.reportId,data.signedBy,data.signedAt)
            : SequenceForwardingReportExport::exportPdf(data.projectName,snapshot.sequenceRun,snapshot.sequenceResults,snapshot.sequenceAttempts,temporary,&out.error,data.reportId,data.signedBy,data.signedAt);
        if(!written && out.error.isEmpty())out.error=QStringLiteral("顺序转发报告导出失败。");
    } else written=suffix=="xlsx"?ReportExcelWriter::write(data,temporary,&out.error):ReportPdfWriter::write(data,temporary,&out.error);
    if(!written)return out;
    ReportSealResult seal;
    if(!ReportIntegrity::seal(temporary,data.reportId,data.signedBy,data.signedAt,&seal)){out.error=seal.error;return out;}
    const auto published=ReportIntegrity::publish(temporary,path,seal.manifestPath);
    if(published.status==ReportPublishResult::ReportCopyFailed){out.error=QStringLiteral("报告保存失败，未覆盖目标文件。");return out;}
    if(published.status==ReportPublishResult::ManifestCopyFailed){out.error=QStringLiteral("完整性清单保存失败，报告未发布。");return out;}
    out.error=ReportAuditStore::record(configPath,data.reportId,data.signedBy,path,seal.sha256,user.id);
    if(!out.error.isEmpty()){if(!ReportIntegrity::withdraw(path))out.error+=QStringLiteral(" 部分文件清理失败，请删除目标残留文件。");return out;}
    out.path=path;out.reportId=data.reportId;return out;
}
QString PointMatchReportExport::verify(const QString &path,const QString &configPath)
{
    QString error;if(!ReportIntegrity::verify(path,&error))return error;
    QFile manifest(path+".sha256.json");if(!manifest.open(QIODevice::ReadOnly))return manifest.errorString();
    const auto object=QJsonDocument::fromJson(manifest.readAll()).object();
    return ReportAuditStore::verify(configPath,object.value("report_id").toString(),path,object.value("sha256").toString());
}
