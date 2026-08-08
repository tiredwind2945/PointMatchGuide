#include "rcdimportworker.h"

#include "store/mappingstore.h"
#include "store/pointtablestore.h"
#include "store/iedstore.h"
#include "dbtypes.h"
#include "rcdparser.h"

#include <QSqlDatabase>
#include <QSqlError>
#include <QDebug>

RcdImportWorker::RcdImportWorker(const QString &projectDir, int projectId,
                                 const QString &filePath)
    : m_projectDir(projectDir)
    , m_projectId(projectId)
    , m_filePath(filePath)
{
    // 每个实例使用唯一连接名：重复导入时旧连接已移除，避免 addDatabase 命名冲突
    m_connName = QStringLiteral("rcd_worker_%1").arg(
        QString::number(reinterpret_cast<quintptr>(this), 16));
}

bool RcdImportWorker::openConnection(QSqlDatabase &db, QString *error) const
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

void RcdImportWorker::closeConnection()
{
    QSqlDatabase::removeDatabase(m_connName);
}

void RcdImportWorker::process()
{
    // 1. 解析（工作线程中执行，不阻塞主线程事件循环）
    emit progressText(QStringLiteral("正在解析 RCD 文件..."));
    RcdParser rcdParser;
    if (!rcdParser.parse(m_filePath)) {
        emit finished(false,
            QStringLiteral("RCD 文件解析失败，数据未入库。\n可到「静态校验」页查看详细错误。"), 0);
        return;
    }

    const auto yxList = rcdParser.yxList();
    const auto ycList = rcdParser.ycList();
    const int totalPoints = yxList.size() + ycList.size();
    if (totalPoints <= 0) {
        emit finished(false, QStringLiteral("未从文件中解析到有效的遥信/遥测数据。"), 0);
        return;
    }

    bool ok = false;
    QString error;
    int saved = 0;
    {
        QSqlDatabase conn;
        if (!openConnection(conn, &error)) {
            closeConnection();
            emit finished(false, error, 0);
            return;
        }
        PointTableStore ptStore;
        ptStore.setDatabase(conn);
        MappingStore mapStore;
        mapStore.setDatabase(conn);
        IedStore iedStore;
        iedStore.setDatabase(conn);

        // 2. 写库：清空旧 RCD 数据 + 批量插入（显式事务，避免逐条提交导致卡顿）
        emit progressText(QStringLiteral("正在保存 RCD 点表（共 %1 点）...").arg(totalPoints));
        conn.transaction();
        mapStore.deletePointMappings(m_projectId);
        ptStore.deleteRcdPoints(m_projectId);
        int tick = 0;
        for (const auto &yx : yxList) {
            ptStore.saveRcdPoint(m_projectId, yx.yxNo, 1, yx.des, yx.des, yx.alias,
                                 yx.reference, yx.negative.toInt(), yx.timeTag, yx.priv);
            if ((++tick % 200) == 0 || tick == totalPoints)
                emit progress(tick, totalPoints);
        }
        for (const auto &yc : ycList) {
            ptStore.saveRcdPoint(m_projectId, yc.ycNo, 2, yc.des, yc.des, yc.alias,
                                 yc.reference, 0, yc.timeTag, yc.priv);
            if ((++tick % 200) == 0 || tick == totalPoints)
                emit progress(tick, totalPoints);
        }
        conn.commit();
        saved = totalPoints;

        // 3. 重建映射（名称匹配等重活也在工作线程执行）
        const auto scdPoints = iedStore.loadAllScdPoints();
        const auto rcdSaved  = ptStore.loadAllRcdPoints();
        const auto masterAll = ptStore.loadMasterPoints(m_projectId);

        QVector<MasterPointRecord> projectMaster;
        for (const auto &mp : masterAll)
            if (mp.projectId == m_projectId)
                projectMaster.append(mp);

        const auto progressCb = [this](int done, int total) {
            if (total > 0) emit progress(done, total);
        };

        if (!rcdSaved.isEmpty() && !scdPoints.isEmpty()) {
            emit progressText(QStringLiteral("正在重建 RCD→SCD 映射..."));
            conn.transaction();
            mapStore.buildRcdToScdMapping(m_projectId, scdPoints, rcdSaved, progressCb);
            conn.commit();
        }
        if (!projectMaster.isEmpty() && !rcdSaved.isEmpty()) {
            emit progressText(QStringLiteral("正在重建 主站→RCD 映射..."));
            conn.transaction();
            mapStore.buildMasterToRcdMapping(m_projectId, projectMaster, rcdSaved, progressCb);
            conn.commit();
        }
        if (!projectMaster.isEmpty() && !scdPoints.isEmpty()) {
            emit progressText(QStringLiteral("正在匹配遥控/遥调点（名称相似度）..."));
            conn.transaction();
            mapStore.buildControlMappings(m_projectId, projectMaster, scdPoints, progressCb);
            conn.commit();
        }

        // 收尾：先关闭连接，句柄随作用域销毁后统一移除，避免 removeDatabase 告警
        conn.close();
        ok = true;
    }
    closeConnection();

    emit progressText(QStringLiteral("导入完成"));
    emit finished(ok, error, saved);
}
