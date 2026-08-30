#include "excelimportworker.h"

#include "store/iedstore.h"
#include "store/mappingstore.h"
#include "store/pointtablestore.h"
#include "dbtypes.h"

#include <QSqlDatabase>
#include <QSqlError>
#include <QDebug>

ExcelImportWorker::ExcelImportWorker(const QString &projectDir, int projectId,
                                     const QString &filePath,
                                     int yxOffset, int ycOffset, int ykOffset)
    : m_projectDir(projectDir)
    , m_projectId(projectId)
    , m_filePath(filePath)
    , m_yxOffset(yxOffset)
    , m_ycOffset(ycOffset)
    , m_ykOffset(ykOffset)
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
    // 1. 解析（工作线程中执行，不阻塞主线程事件循环）
    emit progressText(QStringLiteral("正在解析遥信/遥测/遥控表..."));
    const auto parseResult = XlsxParser::parse(m_filePath);
    if (!parseResult) {
        emit finished(false, parseResult.error().message, 0);
        return;
    }
    const XlsxPointTable &pointTable = parseResult.value();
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

            // 2.1 先清空旧主站点数据（保留 RCD→SCD 映射），批量插入用事务
            const int totalPoints = yxList.size() + ycList.size() + ykList.size();
            emit progressText(QStringLiteral("正在保存主站点表（共 %1 点）...").arg(totalPoints));

            conn.transaction();
            ptStore.deleteMasterPoints(m_projectId);
            // 点表 IOA 即 104 信息体地址（与调度主站/远动装置的点表一致）：
            //   遥信段 0x0001 起（IOA=序号）；遥测段 0x4001 起（IOA=序号+0x4000）；
            //   遥控/遥调段起始位置各工程不同（如荡田变信息量表表头 "104通道起始位置6002"），
            //   按 起始位置 + 序号 - 1 换算；表头未识别时退化为按序号保存（由界面偏移手动处理）。
            // 若不处理段偏移，总召数据（装置按 0x4001+ 上送）将因 IOA 不匹配被点表丢弃。
            for (const auto &p : yxList) {
                const int pointNo = p.id + m_yxOffset;
                ptStore.saveMasterPoint(m_projectId, pointNo, p.signalName, p.signalName, 1, pointNo, 0);
            }
            for (const auto &p : ycList) {
                const int pointNo = p.id + m_ycOffset;
                ptStore.saveMasterPoint(m_projectId, pointNo, p.signalName, p.signalName, 2,
                                        pointNo + 0x4000, 0, p.ratio);
            }
            for (const auto &p : ykList) {
                const int pointNo = p.id + m_ykOffset;
                const int ioa = p.startIoa > 0 ? p.startIoa + pointNo - 1 : pointNo;
                ptStore.saveMasterPoint(m_projectId, pointNo, p.signalName, p.signalName, 3,
                                        ioa, 0);
            }
            conn.commit();
            saved = totalPoints;

            // 2.2 将四类主站点统一附加到 RCD 核心映射行
            const auto rcdAll    = ptStore.loadAllRcdPoints();
            const auto masterAll = ptStore.loadMasterPoints(m_projectId);
            if (!masterAll.isEmpty() && !rcdAll.isEmpty()) {
                emit progressText(QStringLiteral("正在关联 RCD→主站点表..."));
                conn.transaction();
                mapStore.buildMasterToRcdMapping(m_projectId, masterAll, rcdAll, {});
                conn.commit();
            }

            // 2.3 收尾：先关闭连接，句柄随作用域销毁后统一移除，避免 removeDatabase 告警
            conn.close();
            ok = true;
        }
    }
    // 连接句柄已全部销毁，此时移除连接最安全（含打开失败分支）
    closeConnection();

    emit progressText(QStringLiteral("导入完成"));
    emit finished(ok, error, saved);
}
