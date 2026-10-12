#include "projectcreationtask.h"
#include "engineeringimporttask.h"
#include "integration/powercomm/dataparsers.h"
#include "pointmatch/common/core/projectmode.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <QTemporaryDir>

class PreparedProjectScd {
public:
    QTemporaryDir snapshot;
    QString path;
    QString manufacturers;
    QStringList iedNames;
};

ProjectScdPreview ProjectCreationTask::prepareScd(const QString &source)
{
    ProjectScdPreview result;
    const QFileInfo file(source);
    if (!file.isFile() || file.suffix().compare("scd", Qt::CaseInsensitive) != 0) {
        result.error = QStringLiteral("请选择可读取的 SCD 文件。");
        return result;
    }
    auto prepared = std::make_shared<PreparedProjectScd>();
    prepared->path = prepared->snapshot.filePath(file.fileName());
    if (!prepared->snapshot.isValid() || !QFile::copy(source, prepared->path)) {
        result.error = QStringLiteral("无法创建 SCD 稳定副本，请检查文件读取权限。");
        return result;
    }
    ScdParser parser;
    const auto parsedScd = parser.parse(prepared->path);
    if (!parsedScd) { result.error = parsedScd.error().message; return result; }
    const auto ieds = parser.getIED();
    if (ieds.isEmpty()) { result.error = QStringLiteral("SCD 中没有可导入的 IED。"); return result; }
    int errors = 0, warnings = 0;
    QStringList diagnostics;
    for (const auto &item : parser.validate()) {
        if (item.severity == ScdValidationItem::Error) {
            ++errors;
            if (diagnostics.size() < 10) diagnostics.append(item.message);
        } else if (item.severity == ScdValidationItem::Warning) ++warnings;
    }
    result.recognitionSummary = QStringLiteral("SCD 解析检查：%1 个错误，%2 个警告。导入不表示校验通过。")
        .arg(errors).arg(warnings);
    if (!diagnostics.isEmpty()) result.recognitionSummary += QLatin1Char('\n') + diagnostics.join(QLatin1Char('\n'));
    if (errors > diagnostics.size()) result.recognitionSummary += QStringLiteral("\n仅显示前 10 条错误。");
    for (const auto &ied : ieds) {
        prepared->iedNames.append(ied.name);
        ImportIedSummary row;
        row.name = ied.name;
        row.description = ied.desc;
        row.pointCount = ied.points.size();
        for (const auto &ap : ied.accessPoints) {
            if (!ap.ip.isEmpty()) row.addresses.append(ap.ip);
            if (!ap.ipB.isEmpty()) row.addresses.append(ap.ipB);
        }
        row.addresses.removeDuplicates();
        result.ieds.append(row);
    }
    const auto parsed = ScdParser::extractProjectInfo(prepared->path);
    if (!parsed) { result.error = parsed.error().message; return result; }
    const auto &info = parsed.value();
    prepared->manufacturers = info.manufacturers.join("; ");
    QString voltage;
    // Preserve the legacy filename-based voltage hint; the public metadata facade has no voltage field.
    for (const QString &level : {"1000kV", "750kV", "500kV", "330kV", "220kV", "110kV", "66kV", "35kV", "20kV", "10kV", "6kV", "3kV"}) {
        if (file.completeBaseName().contains(level, Qt::CaseInsensitive)) { voltage = level; break; }
    }
    result.information = {{"name", info.substation.name}, {"station", info.substation.name},
                          {"description", info.substation.desc}, {"voltage", voltage},
                          {"manufacturers", prepared->manufacturers}, {"source", source}};
    result.prepared = std::move(prepared);
    return result;
}

NewProjectResult ProjectCreationTask::create(const NewProjectRequest &request,
                                            const std::shared_ptr<const PreparedProjectScd> &scd,
                                            const QVector<int> &selectedIeds)
{
    const auto error = ProjectSessionRepository::validate(request);
    if (!error.isEmpty()) return {{}, error};
    if (!scd) {
        if (ProjectMode::uiPolicy(request.mode).creationRequiresScd)
            return {{}, QStringLiteral("请先选择 SCD 并读取工程信息。")};
        if (!selectedIeds.isEmpty())
            return {{}, QStringLiteral("未选择 SCD 时不能指定 IED。")};
        return ProjectSessionRepository::create(request);
    }
    if (selectedIeds.isEmpty()) return {{}, QStringLiteral("请至少选择一个 IED。")};
    QSet<int> uniqueIndexes;
    for (const int index : selectedIeds) {
        if (index < 0 || index >= scd->iedNames.size() || uniqueIndexes.contains(index))
            return {{}, QStringLiteral("IED 选择无效，请重新选择 SCD。")};
        uniqueIndexes.insert(index);
    }
    const auto target = QDir(request.parentDirectory).filePath(request.name);
    if (QFileInfo::exists(target) || QFileInfo(target).isSymLink())
        return {{}, QStringLiteral("同名文件或工程目录已存在，请更换名称。")};
    QTemporaryDir staging(QDir(request.parentDirectory).filePath(".newproject-scd-XXXXXX"));
    if (!staging.isValid()) return {{}, QStringLiteral("无法创建工程暂存目录。")};
    auto stagedRequest = request;
    stagedRequest.parentDirectory = staging.path();
    stagedRequest.manufacturers = scd->manufacturers;
    const auto created = ProjectSessionRepository::create(stagedRequest);
    if (!created.error.isEmpty()) return created;
    auto preview = EngineeringImportTask::prepare(created.directory, scd->path, 1);
    if (!preview.isValid()) return {{}, preview.error};
    if (preview.ieds.size() != scd->iedNames.size())
        return {{}, QStringLiteral("SCD 的 IED 列表已变化，请重新选择文件。")};
    for (int i = 0; i < preview.ieds.size(); ++i)
        if (preview.ieds.at(i).name != scd->iedNames.at(i))
            return {{}, QStringLiteral("SCD 的 IED 列表已变化，请重新选择文件。")};
    const auto imported = EngineeringImportTask::commit(preview.prepared, selectedIeds, {});
    if (!imported.committed) return {{}, imported.error};
    preview.prepared.reset();
    // The outer staging owner removes everything on failure; existing target directories are never touched.
    return ProjectSessionRepository::publishCreated(created.directory, request);
}
