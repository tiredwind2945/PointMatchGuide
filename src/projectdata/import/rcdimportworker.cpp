#include "store/metadata/reacceptancestore.h"
#include "rcdimportworker.h"

#include "projectdata/import/importdatabaseconnection.h"
#include "store/pointdata/mappingstore.h"
#include "projectdata/mapping/mappingrebuild.h"
#include "store/pointdata/pointtablestore.h"
#include "store/pointdata/iedstore.h"
#include "store/configuration/pointtableimportconfigstore.h"
#include "store/configuration/configurationtypes.h"
#include "store/metadata/projectstore.h"
#include "projectdata/import/projectmanager.h"
#include "projectdata/import/rcdpointtablepreview.h"
#include "projectdata/pointtypes.h"
#include "integration/powercomm/dataparsers.h"
static_assert(RCD_PARSER_ABI_VERSION == 4, "RcdParser ABI mismatch");

#include <QSqlDatabase>
#include <QSqlError>
#include <QDebug>
#include <QStringList>
#include <QScopeGuard>
#include <limits>
#include <utility>

namespace {

bool applyPointOffset(int originalPointNo, int offset, int *adjustedPointNo)
{
    const qint64 adjusted = static_cast<qint64>(originalPointNo) + offset;
    if (adjusted < std::numeric_limits<int>::min()
        || adjusted > std::numeric_limits<int>::max()) {
        return false;
    }
    *adjustedPointNo = static_cast<int>(adjusted);
    return true;
}

} // namespace

RcdImportWorker::RcdImportWorker(const QString &projectDir, int projectId,
                                 const QString &filePath, int yxOffset, int ycOffset,
                                 int ykOffset, int ytOffset,
                                 const ProjectFileRegistration &fileRegistration)
    : RcdImportWorker(projectDir, projectId, filePath,
                      yxOffset, ycOffset, ykOffset, ytOffset, {}, fileRegistration)
{
}

RcdImportWorker::RcdImportWorker(
    const QString &projectDir, int projectId, const QString &filePath,
    int yxOffset, int ycOffset, int ykOffset, int ytOffset,
    std::shared_ptr<const RcdPointTableData> parsedPointTable,
    const ProjectFileRegistration &fileRegistration)
    : m_projectDir(projectDir)
    , m_projectId(projectId)
    , m_filePath(filePath)
    , m_yxOffset(yxOffset)
    , m_ycOffset(ycOffset)
    , m_ykOffset(ykOffset)
    , m_ytOffset(ytOffset)
    , m_parsedPointTable(std::move(parsedPointTable))
    , m_fileRegistration(fileRegistration)
{
    // 每个实例使用唯一连接名：重复导入时旧连接已移除，避免 addDatabase 命名冲突
    m_connName = QStringLiteral("rcd_worker_%1").arg(
        QString::number(reinterpret_cast<quintptr>(this), 16));
}

bool RcdImportWorker::openConnection(QSqlDatabase &db, QString *error) const
{
    return ImportDatabase::openProjectDatabase(
        db, m_connName, m_projectDir + QStringLiteral("/project.db"), error);
}

void RcdImportWorker::closeConnection()
{
    QSqlDatabase::removeDatabase(m_connName);
}

void RcdImportWorker::process()
{
    // 1. 优先复用导入前预览结果；独立调用 Worker 时仍可自行解析。
    std::shared_ptr<const RcdPointTableData> pointTable = m_parsedPointTable;
    if (!pointTable) {
        emit progressText(QStringLiteral("正在解析 RCD 文件..."));
        const RcdPointTablePreview preview = loadRcdPointTablePreview(m_filePath);
        if (!preview.isValid()) {
            emit finished(false, preview.error, 0);
            return;
        }
        pointTable = preview.pointTable;
    }

    const auto &yxList = pointTable->yxPoints;
    const auto &ycList = pointTable->ycPoints;
    const auto &ykList = pointTable->ykPoints;
    const auto &ytList = pointTable->ytPoints;
    const int totalPoints = yxList.size() + ycList.size() + ykList.size() + ytList.size();
    if (totalPoints <= 0) {
        emit finished(false, QStringLiteral("未从文件中解析到有效的遥信/遥测/遥控/遥调数据。"), 0);
        return;
    }

    bool ok = false;
    QString error;
    int saved = 0;
    {
        // 在所有数据库/Store 句柄析构后移除连接，包含打开/开启事务失败路径。
        const auto connectionCleanup = qScopeGuard([this]() { closeConnection(); });
        QSqlDatabase conn;
        if (!openConnection(conn, &error)) {
            emit finished(false, error, 0);
            return;
        }
        PointTableStore ptStore;
        ptStore.setDatabase(conn);
        MappingStore mapStore;
        mapStore.setDatabase(conn);
        IedStore iedStore;
        iedStore.setDatabase(conn);
        PointTableImportConfigStore importConfigStore;
        importConfigStore.setDatabase(conn);
        ProjectStore projectStore;
        projectStore.setDatabase(conn);

        // 导入依赖当前表结构；项目明确不迁移历史库，因此在清理旧数据前
        // 给出精确字段诊断，避免把结构错误误报成顺序重复。
        if (!ptStore.validateRcdSchema(&error)) {
            error.prepend(QStringLiteral("RCD 数据写库失败："));
            conn.close();
            emit finished(false, error, 0);
            return;
        }

        // 2. 写库：清空旧 RCD 数据 + 批量插入（显式事务，避免逐条提交导致卡顿）
        emit progressText(QStringLiteral("正在保存 RCD 点表（共 %1 点）...").arg(totalPoints));
        if (!conn.transaction()) {
            error = conn.lastError().text();
            conn.close();
            emit finished(false, error, 0);
            return;
        }
        int tick = 0;
        bool writeOk = true;
        QString writeError;
        const auto retest = m_fileRegistration.needsRegistration ? ReacceptanceStore::capture(conn, &writeError) : QVariantList{};
        writeOk = writeError.isEmpty();
        if (writeOk && (!mapStore.deletePointMappings(m_projectId, &writeError)
            || !ptStore.deleteRcdPoints(m_projectId, &writeError)
            || !ptStore.replaceRcdExpressions(m_projectId, pointTable->mergedExpressions, &writeError))) {
            writeOk = false;
        }
        const auto saveMergedMembers = [&](int rcdPointId,
                                           const QVector<PowerComm::Data::RcdMergedSignal> &members) {
            for (int index = 0; index < members.size() && writeOk; ++index) {
                const auto &member = members.at(index);
                // 第一个按公式顺序展开的子信号是顺序转发表的默认选择。
                // 叶子描述与引用一同落库，不能改用 SCD 或父合成量的描述。
                QString storeError;
                if (ptStore.saveRcdMergedMember(m_projectId, rcdPointId, index + 1,
                        member.reference, index == 0, member.description, member.alias,
                        &storeError) < 0) {
                    writeOk = false;
                    writeError = QStringLiteral("保存合并成员第 %1 条失败（Reference=%2）：%3")
                                     .arg(index + 1).arg(member.reference, storeError);
                }
            }
        };
        for (int index = 0; index < yxList.size() && writeOk; ++index) {
            const auto &yx = yxList.at(index);
            QString storeError;
            int pointNo = 0;
            if (!applyPointOffset(yx.yxNo, m_yxOffset, &pointNo)) {
                writeOk = false;
                writeError = QStringLiteral("遥信第 %1 条点号叠加偏移后超出整数范围（原点号=%2，偏移=%3）")
                                 .arg(index + 1).arg(yx.yxNo).arg(m_yxOffset);
                break;
            }
            if(rcdYxPolarity(yx.negative)<0){writeOk=false;writeError=QStringLiteral("遥信极性无效，导入回滚。");break;}
            const int rcdPointId = ptStore.saveRcdPoint(
                m_projectId, index + 1, pointNo, PointType::YX, yx.des, yx.des, yx.alias,
                yx.reference, rcdYxPolarity(yx.negative), yx.timeTag, yx.priv,
                pointTable->mergedErrorsByReference.value(yx.reference), &storeError);
            if (rcdPointId < 0) {
                writeOk = false;
                writeError = QStringLiteral("保存遥信第 %1 条失败（点号=%2）：%3")
                                 .arg(index + 1).arg(pointNo).arg(storeError);
            } else {
                saveMergedMembers(rcdPointId, yx.mergedSignals);
            }
            if ((++tick % 200) == 0 || tick == totalPoints)
                emit progress(tick, totalPoints);
        }
        for (int index = 0; index < ycList.size() && writeOk; ++index) {
            const auto &yc = ycList.at(index);
            QString storeError;
            int pointNo = 0;
            if (!applyPointOffset(yc.ycNo, m_ycOffset, &pointNo)) {
                writeOk = false;
                writeError = QStringLiteral("遥测第 %1 条点号叠加偏移后超出整数范围（原点号=%2，偏移=%3）")
                                 .arg(index + 1).arg(yc.ycNo).arg(m_ycOffset);
                break;
            }
            const int rcdPointId = ptStore.saveRcdPoint(
                m_projectId, index + 1, pointNo, PointType::YC, yc.des, yc.des, yc.alias,
                yc.reference, 0, yc.timeTag, yc.priv,
                pointTable->mergedErrorsByReference.value(yc.reference), &storeError);
            if (rcdPointId < 0) {
                writeOk = false;
                writeError = QStringLiteral("保存遥测第 %1 条失败（点号=%2）：%3")
                                 .arg(index + 1).arg(pointNo).arg(storeError);
            } else {
                saveMergedMembers(rcdPointId, yc.mergedSignals);
            }
            if ((++tick % 200) == 0 || tick == totalPoints)
                emit progress(tick, totalPoints);
        }
        for (int index = 0; index < ykList.size() && writeOk; ++index) {
            const auto &yk = ykList.at(index);
            QString storeError;
            int pointNo = 0;
            if (!applyPointOffset(yk.ykNo, m_ykOffset, &pointNo)) {
                writeOk = false;
                writeError = QStringLiteral("遥控第 %1 条点号叠加偏移后超出整数范围（原点号=%2，偏移=%3）")
                                 .arg(index + 1).arg(yk.ykNo).arg(m_ykOffset);
                break;
            }
            if (ptStore.saveRcdPoint(m_projectId, index + 1, pointNo, PointType::YK,
                                     yk.des, yk.des, QString(),
                                     yk.reference, 0, false, yk.priv, {}, &storeError) < 0) {
                writeOk = false;
                writeError = QStringLiteral("保存遥控第 %1 条失败（点号=%2）：%3")
                                 .arg(index + 1).arg(pointNo).arg(storeError);
            }
            if ((++tick % 200) == 0 || tick == totalPoints)
                emit progress(tick, totalPoints);
        }
        for (int index = 0; index < ytList.size() && writeOk; ++index) {
            const auto &yt = ytList.at(index);
            QString storeError;
            int pointNo = 0;
            if (!applyPointOffset(yt.ytNo, m_ytOffset, &pointNo)) {
                writeOk = false;
                writeError = QStringLiteral("遥调第 %1 条点号叠加偏移后超出整数范围（原点号=%2，偏移=%3）")
                                 .arg(index + 1).arg(yt.ytNo).arg(m_ytOffset);
                break;
            }
            if (ptStore.saveRcdPoint(m_projectId, index + 1, pointNo, PointType::YT,
                                     yt.des, yt.des, QString(),
                                     yt.reference, 0, false, yt.priv, {}, &storeError) < 0) {
                writeOk = false;
                writeError = QStringLiteral("保存遥调第 %1 条失败（点号=%2）：%3")
                                 .arg(index + 1).arg(pointNo).arg(storeError);
            }
            if ((++tick % 200) == 0 || tick == totalPoints)
                emit progress(tick, totalPoints);
        }
        // RCD 偏移与 RCD 点表使用同一事务；任一步失败都保留上次成功数据及参数。
        PointTableImportConfig importConfig;
        importConfig.fileType = ProjectManager::FT_RCD;
        importConfig.yxOffset = m_yxOffset;
        importConfig.ycOffset = m_ycOffset;
        importConfig.ykOffset = m_ykOffset;
        importConfig.ytOffset = m_ytOffset;
        if (writeOk && !importConfigStore.save(m_projectId, importConfig)) {
            writeOk = false;
            writeError = QStringLiteral("保存 RCD 点号偏移参数失败");
        }
        // 映射、文件版本登记与点表共用事务，任何一步失败都恢复上次成功状态。
        if (writeOk) {
            const auto progressCb = [this](int done, int total) {
                if (total > 0) emit progress(done, total);
            };
            writeOk = MappingRebuild::rebuild(
                conn, mapStore, iedStore, ptStore, m_projectId,
                MappingRebuild::RcdToScd | MappingRebuild::MasterToRcd,
                progressCb, [this](const QString &text) { emit progressText(text); }, &writeError);
        }
        if (writeOk && m_fileRegistration.needsRegistration) {
            writeOk = projectStore.saveProjectFileInTransaction(
                m_fileRegistration.fileType, m_fileRegistration.version,
                m_fileRegistration.fileName, m_fileRegistration.filePath,
                m_fileRegistration.fileSize, m_fileRegistration.md5) > 0;
            if (!writeOk)
                writeError = QStringLiteral("登记 RCD 文件版本失败");
        }
        if (writeOk && m_fileRegistration.needsRegistration) writeOk = ReacceptanceStore::create(conn, m_fileRegistration.fileType, retest, &writeError);
        const bool commitOk = writeOk && conn.commit();
        if (!commitOk) {
            if (writeOk)
                writeError = QStringLiteral("提交导入事务失败：%1").arg(conn.lastError().text());
            conn.rollback();
            if (writeError.isEmpty())
                writeError = QStringLiteral("未知数据库错误");
            error = QStringLiteral("RCD 数据写库失败：%1").arg(writeError);
        } else {
            saved = totalPoints;
        }

        // 收尾：先关闭连接，句柄随作用域销毁后统一移除，避免 removeDatabase 告警
        conn.close();
        ok = commitOk;
    }
    emit progressText(ok ? QStringLiteral("导入完成") : QStringLiteral("写库失败"));
    emit finished(ok, error, saved);
}
