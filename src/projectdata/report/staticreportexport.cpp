#include "staticreportexport.h"
#include "report/reportintegrity.h"
#include "store/metadata/accountrepository.h"
#include "store/metadata/reportauditstore.h"
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QUuid>

QString StaticReportExport::write(TableReport report, const QString &path,
                                 const QString &configPath, const UserInfo &user)
{
#if POINTMATCH_ENABLE_TEST_SECURITY
    AccountRequest request;
    request.kind = AccountRequest::Check;
    request.actor = user;
    const auto authorization = AccountRepository::run(configPath, request);
    if (!authorization.error.isEmpty()) return authorization.error;
#endif
    const QFileInfo target(path);
    const auto destination = target.absoluteFilePath();
    const auto manifest = destination + ".sha256.json";
    if (target.suffix().toLower() != "xlsx" || !target.dir().exists() || configPath.isEmpty())
        return QStringLiteral("请选择有效的 XLSX 路径并提供审计库。");
    if (target.exists() || target.isSymLink() || QFileInfo::exists(manifest) || QFileInfo(manifest).isSymLink())
        return QStringLiteral("报告或完整性清单已存在，请另选文件名。");
    QTemporaryDir staging(target.dir().filePath(".static-report-XXXXXX"));
    if (!staging.isValid()) return QStringLiteral("无法创建封存暂存目录。");
    const auto id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const auto signer = user.id > 0 ? user.username : QStringLiteral("本地操作员");
    const auto time = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    report.metadata.append({QStringLiteral("报告编号：") + id,
                            QStringLiteral("签署人：") + signer,
                            QStringLiteral("签署时间：") + time});
    const auto temporary = staging.filePath(target.fileName());
    auto error = TableReportWriter::write(report, temporary);
    if (!error.isEmpty()) return error;
    ReportSealResult seal;
    if (!ReportIntegrity::seal(temporary, id, signer, time, &seal)) return seal.error;
    const auto remove = [](const QString &file) {
        QFile::setPermissions(file, QFile::ReadOwner | QFile::WriteOwner);
        return QFile::remove(file);
    };
    if (!QFile::copy(temporary, destination)) return QStringLiteral("报告发布失败，未覆盖目标文件。");
    if (!QFile::copy(seal.manifestPath, manifest)) {
        const bool removed = remove(destination);
        return removed ? QStringLiteral("清单发布失败，报告已撤回。")
                       : QStringLiteral("清单发布失败，报告撤回失败，请清理残留文件。");
    }
    error = ReportAuditStore::record(configPath, id, signer, destination, seal.sha256, user.id);
    if (!error.isEmpty()) {
        const bool reportRemoved = remove(destination), manifestRemoved = remove(manifest);
        if (!reportRemoved || !manifestRemoved) error += QStringLiteral(" 部分文件清理失败，请清理残留文件。");
    }
    return error;
}
