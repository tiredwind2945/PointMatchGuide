#include "store/metadata/reacceptancestore.h"
#include "excelimportworker.h"

#include "projectdata/import/importdatabaseconnection.h"
#include "projectdata/mapping/mappingrebuild.h"
#include "store/configuration/pointtableimportconfigstore.h"
#include "store/pointdata/iedstore.h"
#include "store/pointdata/mappingstore.h"
#include "store/pointdata/pointtablestore.h"
#include "store/pointdata/baystore.h"
#include "projectdata/import/projectmanager.h"
#include "projectdata/pointtypes.h"
#include "store/configuration/configurationtypes.h"
#include "store/metadata/projectstore.h"

#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QDebug>
#include <limits>
#include <utility>

namespace {

bool checkedInt(qint64 value, int *result)
{
    if (value < std::numeric_limits<int>::min()
        || value > std::numeric_limits<int>::max())
        return false;
    *result = static_cast<int>(value);
    return true;
}

} // namespace

ExcelImportWorker::ExcelImportWorker(const QString &projectDir, int projectId,
                                     const QString &filePath,
                                     int yxOffset, int ycOffset, int ykOffset)
    : ExcelImportWorker(projectDir, projectId, filePath,
                        yxOffset, ycOffset, ykOffset, {}, {})
{
}

ExcelImportWorker::ExcelImportWorker(
    const QString &projectDir, int projectId, const QString &filePath,
    int yxOffset, int ycOffset, int ykOffset,
    std::shared_ptr<const XlsxPointTable> parsedPointTable,
    const ProjectFileRegistration &fileRegistration)
    : m_projectDir(projectDir)
    , m_projectId(projectId)
    , m_filePath(filePath)
    , m_yxOffset(yxOffset)
    , m_ycOffset(ycOffset)
    , m_ykOffset(ykOffset)
    , m_parsedPointTable(std::move(parsedPointTable))
    , m_fileRegistration(fileRegistration)
{
    // 每个实例使用唯一连接名：重复导入时旧连接已移除，避免 addDatabase 命名冲突
    m_connName = QStringLiteral("excel_worker_%1").arg(
        QString::number(reinterpret_cast<quintptr>(this), 16));
}

ExcelImportWorker::ExcelImportWorker(
    const QString &projectDir, int projectId, const QString &filePath,
    int yxOffset, int ycOffset, int ykOffset,
    const ProjectFileRegistration &fileRegistration)
    : ExcelImportWorker(projectDir, projectId, filePath, yxOffset, ycOffset, ykOffset,
                        {}, fileRegistration)
{
}

bool ExcelImportWorker::openConnection(QSqlDatabase &db, QString *error) const
{
    return ImportDatabase::openProjectDatabase(
        db, m_connName, m_projectDir + QStringLiteral("/project.db"), error);
}

void ExcelImportWorker::closeConnection()
{
    QSqlDatabase::removeDatabase(m_connName);
}

void ExcelImportWorker::process()
{
    // 1. 优先复用导入前预览已解析的点表；独立调用 Worker 时仍保留后台解析能力。
    XlsxPointTable parsedPointTable;
    if (!m_parsedPointTable) {
        emit progressText(QStringLiteral("正在解析遥信/遥测/遥控表..."));
        const auto parseResult = XlsxParser::parse(m_filePath);
        if (!parseResult) {
            emit finished(false, parseResult.error().message, 0);
            return;
        }
        parsedPointTable = parseResult.value();
    }
    const XlsxPointTable &pointTable = m_parsedPointTable
        ? *m_parsedPointTable
        : parsedPointTable;
    const auto &yxList = pointTable.yxPoints;
    const auto &ycList = pointTable.ycPoints;
    const auto &ykList = pointTable.ykPoints;
    if (yxList.isEmpty() && ycList.isEmpty() && ykList.isEmpty()) {
        emit finished(false,
            QStringLiteral("未从文件中解析到有效的遥信/遥测/遥控数据。\n请检查 Sheet 名称与表头格式。"),
            0);
        return;
    }

    int saved = 0;
    bool ok = false;
    QString error;
    {
        // 2. 写库：工作线程内使用独立连接，主线程 project_conn 不受影响
        QSqlDatabase conn;
        if (openConnection(conn, &error)) {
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

            // 2.1 先清空旧主站点数据（保留 RCD→SCD 映射），批量插入用事务
            const int totalPoints = yxList.size() + ycList.size() + ykList.size();
            emit progressText(QStringLiteral("正在保存主站点表（共 %1 点）...").arg(totalPoints));

            ok = [&]() {
                if (!conn.transaction()) {
                    error = conn.lastError().text();
                    return false;
                }
                const auto retest = m_fileRegistration.needsRegistration ? ReacceptanceStore::capture(conn, &error) : QVariantList{};
                bool writeOk = error.isEmpty();
                BayStore bays; bays.setDatabase(conn);
                if (writeOk) writeOk = bays.validateSchema(&error);
                const auto saveBay = [&](int pointId, const QString &sourceName) {
                    if (pointId <= 0) return false;
                    const auto name = sourceName.trimmed();
                    if (name.isEmpty()) return true;
                    const int bayId = bays.saveBay(m_projectId, name, &error);
                    return bayId > 0 && bays.assign(m_projectId, BayPointSource::Master, {pointId}, bayId, &error);
                };
                QSqlQuery clearMaster(conn);
                clearMaster.prepare(QStringLiteral("DELETE FROM master_point WHERE project_id=?"));
                clearMaster.addBindValue(m_projectId);
                if (writeOk && !clearMaster.exec()) {
                    error = QStringLiteral("清理旧主站点表失败：%1").arg(clearMaster.lastError().text());
                    writeOk = false;
                }
                // 保持原点号/IOA 换算规则；逐条检查写入结果，失败时整体回滚。
                for (const auto &p : yxList) {
                    int pointNo = 0;
                    if (!writeOk || !checkedInt(static_cast<qint64>(p.id) + m_yxOffset, &pointNo)) {
                        if (writeOk) error = QStringLiteral("遥信点号叠加偏移后超出整数范围。");
                        writeOk = false;
                        break;
                    }
                    if (!saveBay(ptStore.saveMasterPoint(m_projectId, pointNo, p.signalName, p.signalName,
                                                PointType::YX, pointNo, 0), p.bayName))
                        writeOk = false;
                }
                for (const auto &p : ycList) {
                    int pointNo = 0;
                    int ioa = 0;
                    if (!writeOk
                        || !checkedInt(static_cast<qint64>(p.id) + m_ycOffset, &pointNo)
                        || !checkedInt(static_cast<qint64>(pointNo) + 0x4000, &ioa)) {
                        if (writeOk) error = QStringLiteral("遥测点号或 IOA 叠加偏移后超出整数范围。");
                        writeOk = false;
                        break;
                    }
                    if (!saveBay(ptStore.saveMasterPoint(m_projectId, pointNo, p.signalName, p.signalName,
                                                PointType::YC, ioa, 0, p.ratio), p.bayName))
                        writeOk = false;
                }
                for (const auto &p : ykList) {
                    int pointNo = 0;
                    int ioa = 0;
                    const qint64 adjusted = static_cast<qint64>(p.id) + m_ykOffset;
                    if (!writeOk || !checkedInt(adjusted, &pointNo)
                        || !checkedInt(p.startIoa > 0
                                           ? static_cast<qint64>(p.startIoa) + adjusted - 1
                                           : adjusted,
                                       &ioa)) {
                        if (writeOk) error = QStringLiteral("遥控点号或 IOA 叠加偏移后超出整数范围。");
                        writeOk = false;
                        break;
                    }
                    if (!saveBay(ptStore.saveMasterPoint(m_projectId, pointNo, p.signalName, p.signalName,
                                                PointType::YK, ioa, 0), p.bayName))
                        writeOk = false;
                }

                // 偏移参数与点表数据同事务提交；失败时保留上次成功配置。
                PointTableImportConfig importConfig;
                importConfig.fileType = ProjectManager::FT_POINT;
                importConfig.yxOffset = m_yxOffset;
                importConfig.ycOffset = m_ycOffset;
                importConfig.ykOffset = m_ykOffset;
                if (writeOk && !importConfigStore.save(m_projectId, importConfig))
                    writeOk = false;

                // 主站关联和点表写入在同一事务，避免失败后映射指向被回滚的点。
                if (writeOk) {
                    const auto rcdAll = ptStore.loadAllRcdPoints();
                    const auto masterAll = ptStore.loadAllMasterPoints();
                    if (!masterAll.isEmpty() && !rcdAll.isEmpty()) {
                        emit progressText(QStringLiteral("正在关联 RCD→主站点表..."));
                        if (MappingRebuild::buildMasterToRcdMapping(
                                mapStore, m_projectId, masterAll, rcdAll, {}) < 0) {
                            error = QStringLiteral("重建 RCD→主站点表映射失败。");
                            writeOk = false;
                        }
                    }
                }
                if (writeOk && m_fileRegistration.needsRegistration) {
                    writeOk = projectStore.saveProjectFileInTransaction(
                        m_fileRegistration.fileType, m_fileRegistration.version,
                        m_fileRegistration.fileName, m_fileRegistration.filePath,
                        m_fileRegistration.fileSize, m_fileRegistration.md5) > 0;
                    if (!writeOk)
                        error = QStringLiteral("登记主站点表文件版本失败。");
                }
                if (writeOk && m_fileRegistration.needsRegistration) writeOk = ReacceptanceStore::create(conn, m_fileRegistration.fileType, retest, &error);
                if (!writeOk || !conn.commit()) {
                    if (error.isEmpty())
                        error = QStringLiteral("主站点表写库失败，原数据保持不变：%1")
                                    .arg(conn.lastError().text());
                    conn.rollback();
                    return false;
                }
                saved = totalPoints;
                return true;
            }();

            // 2.3 收尾：先关闭连接，句柄随作用域销毁后统一移除，避免 removeDatabase 告警
            conn.close();
        }
    }
    // 连接句柄已全部销毁，此时移除连接最安全（含打开失败分支）
    closeConnection();

    emit progressText(ok ? QStringLiteral("导入完成") : QStringLiteral("导入失败"));
    emit finished(ok, error, saved);
}
