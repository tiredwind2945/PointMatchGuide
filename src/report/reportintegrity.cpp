#include "report/reportintegrity.h"

#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

namespace {

bool removePublishedFile(const QString &path)
{
    QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner);
    return QFile::remove(path);
}

QString fileSha256(const QString &path, QString *error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error) *error = QStringLiteral("无法读取待封存报告：%1").arg(file.errorString());
        return {};
    }
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!hash.addData(&file)) {
        if (error) *error = QStringLiteral("计算报告摘要失败");
        return {};
    }
    return QString::fromLatin1(hash.result().toHex());
}

} // namespace

ReportPublishResult ReportIntegrity::publish(const QString &reportPath, const QString &destination,
                                            const QString &manifestPath)
{
    // copy 拒绝已有目标，也保护校验目标后并发发布的文件。
    if (!QFile::copy(reportPath, destination))
        return {ReportPublishResult::ReportCopyFailed, true};
    if (!QFile::copy(manifestPath, destination + QStringLiteral(".sha256.json")))
        return {ReportPublishResult::ManifestCopyFailed, removePublishedFile(destination)};
    return {};
}

bool ReportIntegrity::withdraw(const QString &reportPath)
{
    const bool reportRemoved = removePublishedFile(reportPath);
    const bool manifestRemoved = removePublishedFile(reportPath + QStringLiteral(".sha256.json"));
    return reportRemoved && manifestRemoved;
}

bool ReportIntegrity::seal(const QString &reportPath, const QString &reportId,
                           const QString &signer, const QString &signedAt,
                           ReportSealResult *result)
{
    ReportSealResult local;
    local.sha256 = fileSha256(reportPath, &local.error);
    if (local.sha256.isEmpty()) {
        if (result) *result = local;
        return false;
    }

    local.manifestPath = reportPath + QStringLiteral(".sha256.json");
    QSaveFile manifest(local.manifestPath);
    if (!manifest.open(QIODevice::WriteOnly)) {
        local.error = QStringLiteral("无法创建完整性清单：%1").arg(manifest.errorString());
        if (result) *result = local;
        return false;
    }
    const QJsonObject object{
        {QStringLiteral("schema"), QStringLiteral("pointmatchguide-report-seal-v1")},
        {QStringLiteral("report_id"), reportId},
        {QStringLiteral("file_name"), QFileInfo(reportPath).fileName()},
        {QStringLiteral("algorithm"), QStringLiteral("SHA-256")},
        {QStringLiteral("sha256"), local.sha256},
        {QStringLiteral("signed_by"), signer},
        {QStringLiteral("signed_at"), signedAt}
    };
    manifest.write(QJsonDocument(object).toJson(QJsonDocument::Indented));
    if (!manifest.commit()) {
        local.error = QStringLiteral("保存完整性清单失败：%1").arg(manifest.errorString());
        if (result) *result = local;
        return false;
    }

    const QFileDevice::Permissions readOnly = QFileDevice::ReadOwner
        | QFileDevice::ReadUser | QFileDevice::ReadGroup | QFileDevice::ReadOther;
    if (!QFile::setPermissions(reportPath, readOnly)
        || !QFile::setPermissions(local.manifestPath, readOnly)) {
        local.error = QStringLiteral("报告已生成摘要，但设置只读属性失败");
        if (result) *result = local;
        return false;
    }
    if (result) *result = local;
    return true;
}

bool ReportIntegrity::verify(const QString &reportPath, QString *error)
{
    QFile manifest(reportPath + QStringLiteral(".sha256.json"));
    if (!manifest.open(QIODevice::ReadOnly)) {
        if (error) *error = QStringLiteral("找不到报告完整性清单");
        return false;
    }
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(manifest.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        if (error) *error = QStringLiteral("报告完整性清单格式无效");
        return false;
    }
    const QString expected = document.object().value(QStringLiteral("sha256")).toString();
    QString hashError;
    const QString actual = fileSha256(reportPath, &hashError);
    if (actual.isEmpty()) {
        if (error) *error = hashError;
        return false;
    }
    if (actual.compare(expected, Qt::CaseInsensitive) != 0) {
        if (error) *error = QStringLiteral("报告内容已发生变化，SHA-256校验失败");
        return false;
    }
    return true;
}
