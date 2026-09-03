#include "scdwriteworker.h"

#include "store/pointdata/iedstore.h"
#include "store/pointdata/mappingstore.h"
#include "projectdata/mapping/mappingrebuild.h"
#include "store/pointdata/pointtablestore.h"
#include "projectdata/pointtypes.h"
#include "integration/powercomm/dataparsers.h"

#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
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

        // 1. 同一事务内只清空旧 SCD/IED 与失效映射，再写入新 SCD 数据。
        //    清库与写库共用事务：写库失败（磁盘满/DB 异常等）时一并回滚，
        //    旧数据不丢失；RCD、主站点表、CIME 及 RCD 子信号选择必须保留，
        //    成功后使用这些既有数据重新建立映射。
        const int total = m_ieds.size();
        emit progressText(QStringLiteral("正在写入 IED 数据（共 %1 个 IED）...").arg(total));
        conn.transaction();
        mapStore.clearAll();
        iedStore.clearAll();
        QSqlQuery clearSeq(conn);
        clearSeq.exec(QStringLiteral(
            "DELETE FROM sqlite_sequence WHERE name IN ('ied', 'scd_point')"));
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
                const int pointType = pointTypeFromFc(pt.fc);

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

        // 提交前判定结果：全部 IED 写入失败（如同名冲突）时视为整体失败，
        // 回滚避免"已登记版本但无任何 IED 数据"的空库（此时提交已失败无回滚余地）
        bool commitOk = false;
        if (savedCount == 0 && !m_ieds.isEmpty()) {
            conn.rollback();
            error = QStringLiteral("未能写入任何 IED 数据，本次导入已回滚。");
        } else {
            commitOk = conn.commit();
            if (!commitOk) {
                conn.rollback();
                error = QStringLiteral("IED 数据写库失败：%1").arg(conn.lastError().text());
            }
        }

        // 2. 重建点映射：须在事务提交成功后立即重建，否则 104 点表 IED 列与映射表
        //    为空直到重开工程（与原 UI 线程逻辑一致）
        if (commitOk && savedCount > 0) {
            const auto progressCb = [this](int done, int total) {
                if (total > 0) emit progress(done, total);
            };
            MappingRebuild::rebuild(conn, mapStore, iedStore, ptStore, m_projectId,
                                    MappingRebuild::RcdToScd | MappingRebuild::MasterToRcd,
                                    progressCb,
                                    [this](const QString &text) { emit progressText(text); });
        }

        // 收尾：先关闭连接，句柄随作用域销毁后统一移除，避免 removeDatabase 告警
        conn.close();
        ok = commitOk;
    }
    closeConnection();

    emit progressText(QStringLiteral("写库完成"));
    emit finished(ok, error, savedCount);
}
