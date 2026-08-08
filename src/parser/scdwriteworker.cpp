#include "scdwriteworker.h"

#include "store/iedstore.h"
#include "store/mappingstore.h"
#include "store/pointtablestore.h"
#include "dbtypes.h"
#include "scdparser.h"

#include <QSqlDatabase>
#include <QSqlError>
#include <QDebug>

ScdWriteWorker::ScdWriteWorker(const QString &projectDir, int projectId,
                               const QVector<IEDInfo> &ieds)
    : m_projectDir(projectDir)
    , m_projectId(projectId)
    , m_ieds(ieds)
{
    // 每个实例使用唯一连接名：重复导入时旧连接已移除，避免 addDatabase 命名冲突
    m_connName = QStringLiteral("scd_write_%1").arg(
        QString::number(reinterpret_cast<quintptr>(this), 16));
}

bool ScdWriteWorker::openConnection(QSqlDatabase &db, QString *error) const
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

void ScdWriteWorker::closeConnection()
{
    QSqlDatabase::removeDatabase(m_connName);
}

void ScdWriteWorker::process()
{
    bool ok = false;
    QString error;
    int savedCount = 0;
    {
        QSqlDatabase conn;
        if (!openConnection(conn, &error)) {
            closeConnection();
            emit finished(false, error, 0);
            return;
        }
        IedStore iedStore;
        iedStore.setDatabase(conn);
        MappingStore mapStore;
        mapStore.setDatabase(conn);
        PointTableStore ptStore;
        ptStore.setDatabase(conn);

        // 1. 写入选中的 IED 及点位（显式事务批量提交）
        const int total = m_ieds.size();
        emit progressText(QStringLiteral("正在写入 IED 数据（共 %1 个 IED）...").arg(total));
        conn.transaction();
        int index = 0;
        for (const IEDInfo &ied : m_ieds) {
            emit progressText(QStringLiteral("正在写入 %1 ...").arg(ied.name));

            QString apName, apIp, apSubnet, apGateway, apIpB, apSubnetB, apGatewayB;
            if (!ied.accessPoints.isEmpty()) {
                const AccessPointInfo &ap = ied.accessPoints.first();
                apName     = ap.name;
                apIp       = ap.ip;
                apSubnet   = ap.subnet;
                apGateway  = ap.gateway;
                apIpB      = ap.ipB;
                apSubnetB  = ap.subnetB;
                apGatewayB = ap.gatewayB;
            }

            const int iedId = iedStore.saveIED(
                ied.name, ied.manufacturer, ied.desc, apName, apIp,
                apSubnet, apGateway, apIpB, apSubnetB, apGatewayB);
            if (iedId < 0) {
                qWarning() << "Failed to save IED:" << ied.name;
                continue;
            }

            for (const Point &pt : ied.points) {
                int pointType = 0;
                if (pt.fc == "ST")       pointType = 1;
                else if (pt.fc == "MX")  pointType = 2;
                else if (pt.fc == "CO")  pointType = 3;
                else if (pt.fc == "SP")  pointType = 4;

                iedStore.saveScdPoint(
                    m_projectId, iedId,
                    pt.doName, pt.desc, pointType, pt.fc,
                    pt.ldInst, pt.lnClass, pt.lnInst,
                    pt.doName, pt.daName, pt.reference,
                    ied.name);
            }
            savedCount++;
            emit progress(++index, total);
        }
        conn.commit();

        // 2. 重建点映射：重导 SCD 时已清空 point_mapping，须在会话内立即重建，
        //    否则 104 点表 IED 列与映射表为空直到重开工程（与原 UI 线程逻辑一致）
        if (savedCount > 0) {
            const auto scdPoints = iedStore.loadAllScdPoints();
            const auto rcdPoints = ptStore.loadAllRcdPoints();
            const auto masterAll = ptStore.loadMasterPoints(m_projectId);

            const auto progressCb = [this](int done, int total) {
                if (total > 0) emit progress(done, total);
            };

            if (!rcdPoints.isEmpty()) {
                emit progressText(QStringLiteral("正在重建 RCD→SCD 映射..."));
                conn.transaction();
                mapStore.buildRcdToScdMapping(m_projectId, scdPoints, rcdPoints, progressCb);
                conn.commit();
            }

            QVector<MasterPointRecord> projectMaster;
            for (const auto &mp : masterAll)
                if (mp.projectId == m_projectId)
                    projectMaster.append(mp);
            if (!projectMaster.isEmpty() && !rcdPoints.isEmpty()) {
                emit progressText(QStringLiteral("正在重建 主站→RCD 映射..."));
                conn.transaction();
                mapStore.buildMasterToRcdMapping(m_projectId, projectMaster, rcdPoints, progressCb);
                conn.commit();
            }
        }

        // 收尾：先关闭连接，句柄随作用域销毁后统一移除，避免 removeDatabase 告警
        conn.close();
        ok = true;
    }
    closeConnection();

    emit progressText(QStringLiteral("写库完成"));
    emit finished(ok, error, savedCount);
}
