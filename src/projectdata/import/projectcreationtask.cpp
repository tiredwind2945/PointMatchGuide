#include "projectcreationtask.h"
#include "engineeringimporttask.h"
#include "integration/powercomm/dataparsers.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>

class PreparedProjectScd {
public:
    QTemporaryDir snapshot;
    QString path;
    QString manufacturers;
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
                                            const std::shared_ptr<const PreparedProjectScd> &scd)
{
    if (!scd) return {{}, QStringLiteral("请先选择 SCD 并读取工程信息。")};
    const auto error = ProjectSessionRepository::validate(request);
    if (!error.isEmpty()) return {{}, error};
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
    QVector<int> indexes;
    for (int i = 0; i < preview.ieds.size(); ++i) indexes.append(i);
    const auto imported = EngineeringImportTask::commit(preview.prepared, indexes, {});
    if (!imported.committed) return {{}, imported.error};
    preview.prepared.reset();
    // The outer staging owner removes everything on failure; existing target directories are never touched.
    return ProjectSessionRepository::publishCreated(created.directory, request);
}
