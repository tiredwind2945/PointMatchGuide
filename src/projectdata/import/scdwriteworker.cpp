#include "store/metadata/reacceptancestore.h"
#include "scdwriteworker.h"

#include "projectdata/import/importdatabaseconnection.h"
#include "store/pointdata/iedstore.h"
#include "store/pointdata/mappingstore.h"
#include "projectdata/mapping/mappingrebuild.h"
#include "store/pointdata/pointtablestore.h"
#include "store/metadata/projectstore.h"
#include "projectdata/pointtypes.h"
#include "integration/powercomm/dataparsers.h"

#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QScopeGuard>
#include <QDebug>

ScdWriteWorker::ScdWriteWorker(const QString &projectDir, int projectId,
                               const QVector<IEDInfo> &ieds,
                               const ProjectFileRegistration &fileRegistration,
                               const QString &edition, const QString &headerVersion,
                               const QString &headerRevision, const QString &toolId)
    : m_projectDir(projectDir)
    , m_projectId(projectId)
    , m_ieds(ieds)
    , m_fileRegistration(fileRegistration)
    , m_edition(edition)
    , m_headerVersion(headerVersion)
    , m_headerRevision(headerRevision)
    , m_toolId(toolId)
{
    // 每个实例使用唯一连接名：重复导入时旧连接已移除，避免 addDatabase 命名冲突
    m_connName = QStringLiteral("scd_write_%1").arg(
        QString::number(reinterpret_cast<quintptr>(this), 16));
}

bool ScdWriteWorker::openConnection(QSqlDatabase &db, QString *error) const
{
    return ImportDatabase::openProjectDatabase(
        db, m_connName, m_projectDir + QStringLiteral("/project.db"), error);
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
        const auto connectionCleanup = qScopeGuard([this]() { closeConnection(); });
        QSqlDatabase conn;
        if (!openConnection(conn, &error)) {
            emit finished(false, error, 0);
            return;
        }
        IedStore iedStore;
        iedStore.setDatabase(conn);
        MappingStore mapStore;
        mapStore.setDatabase(conn);
        PointTableStore ptStore;
        ptStore.setDatabase(conn);
        ProjectStore projectStore;
        projectStore.setDatabase(conn);

        // 1. 同一事务内只清空旧 SCD/IED 与失效映射，再写入新 SCD 数据。
        //    清库与写库共用事务：写库失败（磁盘满/DB 异常等）时一并回滚，
        //    旧数据不丢失；RCD、主站点表、CIME 及 RCD 子信号选择必须保留，
        //    成功后使用这些既有数据重新建立映射。
        const int total = m_ieds.size();
        emit progressText(QStringLiteral("正在写入 IED 数据（共 %1 个 IED）...").arg(total));
        if (m_ieds.isEmpty()) {
            error = QStringLiteral("未选择任何可写入的 IED 数据。");
            conn.close();
            emit finished(false, error, 0);
            return;
        }
        if (!conn.transaction()) {
            error = QStringLiteral("无法开始 SCD 导入事务：%1").arg(conn.lastError().text());
            conn.close();
            emit finished(false, error, 0);
            return;
        }
        const auto retest = m_fileRegistration.needsRegistration ? ReacceptanceStore::capture(conn, &error) : QVariantList{};
        bool writeOk = error.isEmpty();
        const auto execSql = [&](const QString &sql, const QString &message) {
            QSqlQuery query(conn);
            if (query.exec(sql))
                return true;
            error = message + QStringLiteral("：") + query.lastError().text();
            return false;
        };
        writeOk = writeOk && execSql(QStringLiteral("DELETE FROM point_mapping"),
                          QStringLiteral("清理旧点映射失败"))
            && execSql(QStringLiteral("DELETE FROM scd_point"),
                       QStringLiteral("清理旧 SCD 点位失败"))
            && execSql(QStringLiteral("DELETE FROM ied"),
                       QStringLiteral("清理旧 IED 失败"))
            && execSql(QStringLiteral(
                           "DELETE FROM sqlite_sequence WHERE name IN ('ied', 'scd_point')"),
                       QStringLiteral("重置 SCD 数据序号失败"));
        int index = 0;
        for (const IEDInfo &ied : m_ieds) {
            if (!writeOk)
                break;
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
                error = QStringLiteral("保存 IED %1 失败。").arg(ied.name);
                writeOk = false;
                break;
            }

            for (const Point &pt : ied.points) {
                const int pointType = pointTypeFromFc(pt.fc);

                if (iedStore.saveScdPoint(
                    m_projectId, iedId,
                    pt.doName, pt.desc, pointType, pt.fc,
                    pt.ldInst, pt.lnClass, pt.lnInst,
                    pt.doName, pt.daName, pt.reference,
                    ied.name) <= 0) {
                    error = QStringLiteral("保存 IED %1 的点位 %2 失败。").arg(ied.name, pt.reference);
                    writeOk = false;
                    break;
                }
            }
            if (!writeOk)
                break;
            savedCount++;
            emit progress(++index, total);
        }

        // 提交前判定结果：全部 IED 写入失败（如同名冲突）时视为整体失败，
        // 回滚避免"已登记版本但无任何 IED 数据"的空库（此时提交已失败无回滚余地）
        if (writeOk) {
            const auto progressCb = [this](int done, int total) {
                if (total > 0) emit progress(done, total);
            };
            writeOk = MappingRebuild::rebuild(
                conn, mapStore, iedStore, ptStore, m_projectId,
                MappingRebuild::RcdToScd | MappingRebuild::MasterToRcd,
                progressCb, [this](const QString &text) { emit progressText(text); }, &error);
        }
        if (writeOk && m_fileRegistration.needsRegistration) {
            writeOk = projectStore.saveProjectFileInTransaction(
                m_fileRegistration.fileType, m_fileRegistration.version,
                m_fileRegistration.fileName, m_fileRegistration.filePath,
                m_fileRegistration.fileSize, m_fileRegistration.md5) > 0;
            if (!writeOk)
                error = QStringLiteral("登记 SCD 文件版本失败。");
        }
        if (writeOk && m_fileRegistration.isValid()) {
            writeOk = projectStore.updateProjectFileScdVersion(
                m_fileRegistration.filePath, m_edition, m_headerVersion,
                m_headerRevision, m_toolId);
            if (!writeOk)
                error = QStringLiteral("保存 SCD 版本信息失败。");
        }

        if (writeOk && m_fileRegistration.needsRegistration) writeOk = ReacceptanceStore::create(conn, m_fileRegistration.fileType, retest, &error);
        const bool commitOk = writeOk && conn.commit();
        if (!commitOk) {
            if (writeOk)
                error = QStringLiteral("SCD 导入事务提交失败：%1").arg(conn.lastError().text());
            conn.rollback();
        }

        // 收尾：先关闭连接，句柄随作用域销毁后统一移除，避免 removeDatabase 告警
        conn.close();
        ok = commitOk;
    }
    emit progressText(QStringLiteral("写库完成"));
    emit finished(ok, error, savedCount);
}
