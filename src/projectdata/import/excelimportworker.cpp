#include "excelimportworker.h"

#include "projectdata/mapping/mappingrebuild.h"
#include "store/configuration/pointtableimportconfigstore.h"
#include "store/pointdata/iedstore.h"
#include "store/pointdata/mappingstore.h"
#include "store/pointdata/pointtablestore.h"
#include "projectdata/import/projectmanager.h"
#include "projectdata/pointtypes.h"
#include "store/configuration/configurationtypes.h"

#include <QSqlDatabase>
#include <QSqlError>
#include <QDebug>
#include <utility>

ExcelImportWorker::ExcelImportWorker(const QString &projectDir, int projectId,
                                     const QString &filePath,
                                     int yxOffset, int ycOffset, int ykOffset)
    : ExcelImportWorker(projectDir, projectId, filePath,
                        yxOffset, ycOffset, ykOffset, {})
{
}

ExcelImportWorker::ExcelImportWorker(
    const QString &projectDir, int projectId, const QString &filePath,
    int yxOffset, int ycOffset, int ykOffset,
    std::shared_ptr<const XlsxPointTable> parsedPointTable)
    : m_projectDir(projectDir)
    , m_projectId(projectId)
    , m_filePath(filePath)
    , m_yxOffset(yxOffset)
    , m_ycOffset(ycOffset)
    , m_ykOffset(ykOffset)
    , m_parsedPointTable(std::move(parsedPointTable))
{
    // 每个实例使用唯一连接名：重复导入时旧连接已移除，避免 addDatabase 命名冲突
    m_connName = QStringLiteral("excel_worker_%1").arg(
        QString::number(reinterpret_cast<quintptr>(this), 16));
}

bool ExcelImportWorker::openConnection(QSqlDatabase &db, QString *error) const
{
    db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_connName);
    db.setDatabaseName(m_projectDir + QStringLiteral("/project.db"));
    if (!db.open()) {
        if (error)
            *error = QStringLiteral("无法打开工程数据库：%1").arg(db.lastError().text());
        return false;
    }
    return true;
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

            // 2.1 先清空旧主站点数据（保留 RCD→SCD 映射），批量插入用事务
            const int totalPoints = yxList.size() + ycList.size() + ykList.size();
            emit progressText(QStringLiteral("正在保存主站点表（共 %1 点）...").arg(totalPoints));

            ok = [&]() {
                if (!conn.transaction()) {
                    error = conn.lastError().text();
                    return false;
                }
                bool writeOk = true;
                ptStore.deleteMasterPoints(m_projectId);
                // 保持原点号/IOA 换算规则；逐条检查写入结果，失败时整体回滚。
                for (const auto &p : yxList) {
                    const int pointNo = p.id + m_yxOffset;
                    if (ptStore.saveMasterPoint(m_projectId, pointNo, p.signalName, p.signalName,
                                                PointType::YX, pointNo, 0) <= 0)
                        writeOk = false;
                }
                for (const auto &p : ycList) {
                    const int pointNo = p.id + m_ycOffset;
                    if (ptStore.saveMasterPoint(m_projectId, pointNo, p.signalName, p.signalName,
                                                PointType::YC, pointNo + 0x4000, 0, p.ratio) <= 0)
                        writeOk = false;
                }
                for (const auto &p : ykList) {
                    const int pointNo = p.id + m_ykOffset;
                    const int ioa = p.startIoa > 0 ? p.startIoa + pointNo - 1 : pointNo;
                    if (ptStore.saveMasterPoint(m_projectId, pointNo, p.signalName, p.signalName,
                                                PointType::YK, ioa, 0) <= 0)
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
                    const auto masterAll = ptStore.loadMasterPoints(m_projectId);
                    if (!masterAll.isEmpty() && !rcdAll.isEmpty()) {
                        emit progressText(QStringLiteral("正在关联 RCD→主站点表..."));
                        MappingRebuild::buildMasterToRcdMapping(
                            mapStore, m_projectId, masterAll, rcdAll, {});
                    }
                }
                if (!writeOk || !conn.commit()) {
                    error = QStringLiteral("主站点表写库失败，原数据保持不变：%1").arg(conn.lastError().text());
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
