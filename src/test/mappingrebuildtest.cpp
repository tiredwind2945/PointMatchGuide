// 映射重建（MappingRebuild）单元测试（控制台程序，不依赖 GUI，无需网络）
// 覆盖评审项5 的回归：跨 worker 公共流程的重构是否正确串联三个 Store
// 与各类映射重建。用临时 SQLite 文件库执行，不污染工程数据。
//
// 覆盖场景：
//   1. RCD→SCD：按 reference 精确匹配，为 RCD 点生成 AUTO 关联
//   2. 主站→RCD：按 (point_type, master_point_no) 匹配，协议 IOA 可带段偏移——
//      已存在 RCD 行时复用该行（挂 master_point_id）；
//      RCD 无 SCD 关联时新建 AUTO 行；
//      主站无对应 RCD 点时落 UNMAPPED 占位行
//   3. 重建过程中进度/阶段文本回调被调用
//   4. 工程库单工程假设（loadMasterPoints 不按 projectId 过滤）行为一致
//
// 说明：遥控/遥调名称相似度匹配（MappingRebuild::Control）依赖词典资源且
// 属启发式算法，不在确定性单测覆盖范围。
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QTemporaryDir>
#include <QtSql/QSqlDatabase>
#include <QtSql/QSqlQuery>
#include <QtSql/QSqlError>

#include "dbtypes.h"
#include "store/iedstore.h"
#include "store/mappingrebuild.h"
#include "store/mappingstore.h"
#include "store/pointtablestore.h"

#include <algorithm>
#include <cstdio>

static int g_failures = 0;

#define CHECK(cond, msg)                                                             \
    do {                                                                             \
        if (cond) std::printf("OK:   %s\n", msg);                                    \
        else { std::printf("FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__);           \
               ++g_failures; }                                                       \
    } while (0)

// 查询指定映射行的关联字段
static bool mappingForMaster(QSqlQuery &q, int masterId,
                             int *rcdId, int *scdId, QString *status)
{
    q.prepare("SELECT rcd_point_id, scd_point_id, mapping_status"
              " FROM point_mapping WHERE master_point_id=?");
    q.addBindValue(masterId);
    if (!q.exec()) return false;
    if (!q.next()) return false;
    *rcdId = q.value(0).toInt();
    *scdId = q.value(1).toInt();
    *status = q.value(2).toString();
    return true;
}

int main()
{
    const int projectId = 1;

    // 临时目录，防止 Windows 下 SQLite 与已打开的 QTemporaryFile 句柄冲突
    QTemporaryDir tmpDir;
    if (!tmpDir.isValid()) {
        std::printf("FATAL: 无法创建临时目录\n");
        return 1;
    }

    const QString connName = QStringLiteral("pmg_test_mapping");
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connName);
        db.setDatabaseName(tmpDir.filePath(QStringLiteral("mapping_test.db")));
        if (!db.open()) {
            std::printf("FATAL: 无法打开测试数据库: %s\n",
                        db.lastError().text().toUtf8().constData());
            return 1;
        }

        // 工程表：rcd/master/scd/point_mapping 均带 FOREIGN KEY(project_id)
        // REFERENCES project(id)。IedStore::createTables() 检测到旧表结构时会
        // 执行 PRAGMA foreign_keys = ON（iedstore.cpp），因此必须先建好 project
        // 表并插入 id=1 的工程行，否则后续 INSERT 触发外键约束失败。
        {
            QSqlQuery ddl(db);
            ddl.exec("CREATE TABLE IF NOT EXISTS project ("
                     " id INTEGER PRIMARY KEY AUTOINCREMENT,"
                     " name TEXT)");
            ddl.exec("INSERT INTO project (id, name) VALUES (1, '测试工程')");
        }

        // 三个 Store 绑定同一连接并建表
        PointTableStore pt;
        IedStore ied;
        MappingStore map;
        pt.setDatabase(db);
        ied.setDatabase(db);
        map.setDatabase(db);
        pt.createTables();
        ied.createTables();
        map.createTables();

        // ---- 造数 ----
        const int iedId = ied.saveIED(QStringLiteral("IED1"),
                                      QStringLiteral("厂商"), QStringLiteral("描述"),
                                      QStringLiteral("AP"), QStringLiteral("1.1.1.1"));
        CHECK(iedId > 0, "保存 IED 成功");

        // SCD 点：1 个遥测（MX）+ 1 个遥控（CO，用于确认遥控不参与本测试匹配）
        const int s1 = ied.saveScdPoint(projectId, iedId,
                                        QStringLiteral("MMXU1"), QStringLiteral("线路遥测"),
                                        PointType::YC, QStringLiteral("MX"),
                                        QStringLiteral("IF1"), QStringLiteral("MMXU"),
                                        QStringLiteral("1"), QStringLiteral("Pos"),
                                        QStringLiteral("stVal"),
                                        QStringLiteral("IF1/MMXU1.Pos.stVal"));
        const int s2 = ied.saveScdPoint(projectId, iedId,
                                        QStringLiteral("CSWI1"), QStringLiteral("断路器遥控"),
                                        PointType::YK, QStringLiteral("CO"),
                                        QStringLiteral("IF1"), QStringLiteral("CSWI"),
                                        QStringLiteral("1"), QStringLiteral("Pos"),
                                        QStringLiteral("Oper"),
                                        QStringLiteral("IF1/CSWI1.Pos.Oper"));
        CHECK(s1 > 0 && s2 > 0, "保存 SCD 点成功");

        // RCD 点：r1 的 reference 精确匹配 s1；r2/r3 无 SCD 对应
        const int r1 = pt.saveRcdPoint(projectId, 1, PointType::YX,
                                       QStringLiteral("线路遥信1"), QStringLiteral("描述"),
                                       QStringLiteral("别名"),
                                       QStringLiteral("IF1/MMXU1.Pos.stVal"),
                                       0, false, QString());
        const int r2 = pt.saveRcdPoint(projectId, 1, PointType::YC,
                                       QStringLiteral("线路遥测1"), QStringLiteral("描述"),
                                       QStringLiteral("别名"),
                                       QStringLiteral("IF1/NO_REF_YC"),
                                       0, false, QString());
        const int r3 = pt.saveRcdPoint(projectId, 2, PointType::YX,
                                       QStringLiteral("线路遥信2"), QStringLiteral("描述"),
                                       QStringLiteral("别名"),
                                       QStringLiteral("IF1/NO_REF_YX2"),
                                       0, false, QString());
        CHECK(r1 > 0 && r2 > 0 && r3 > 0, "保存 RCD 点成功");

        // 主站点：m1↔(YX,1)、m2↔(YC,1)、m3↔(YX,2)、m4↔(YC,99) 无对应 RCD
        const int m1 = pt.saveMasterPoint(projectId, 1, QStringLiteral("线路遥信1"),
                                          QStringLiteral("描述"), PointType::YX, 1, 1);
        const int m2 = pt.saveMasterPoint(projectId, 1, QStringLiteral("线路遥测1"),
                                          QStringLiteral("描述"), PointType::YC, 0x4001, 1);
        const int m3 = pt.saveMasterPoint(projectId, 2, QStringLiteral("线路遥信2"),
                                          QStringLiteral("描述"), PointType::YX, 2, 1);
        const int m4 = pt.saveMasterPoint(projectId, 3, QStringLiteral("备用遥测"),
                                          QStringLiteral("描述"), PointType::YC, 99, 1);
        CHECK(m1 > 0 && m2 > 0 && m3 > 0 && m4 > 0, "保存主站点成功");

        // ---- 执行重建（RCD→SCD + 主站→RCD）----
        int progressCalls = 0;
        QStringList stageTexts;
        MappingRebuild::rebuild(db, map, ied, pt, projectId,
                                MappingRebuild::RcdToScd | MappingRebuild::MasterToRcd,
                                [&](int, int) { ++progressCalls; },
                                [&](const QString &t) { stageTexts.append(t); });
        CHECK(progressCalls > 0, "重建过程中进度回调被调用");
        CHECK(stageTexts.size() >= 2, "两个阶段文本回调均已触发");

        // ---- 校验结果 ----
        QSqlQuery q(db);
        q.exec("SELECT COUNT(*) FROM point_mapping");
        int total = 0;
        if (q.next()) total = q.value(0).toInt();
        CHECK(total == 4, "映射表共 4 行（r1/r2/r3 关联 + m4 占位）");

        q.exec("SELECT COUNT(*) FROM point_mapping WHERE mapping_status='AUTO'");
        int autoCount = 0;
        if (q.next()) autoCount = q.value(0).toInt();
        CHECK(autoCount == 3, "AUTO 行 3 条");

        q.exec("SELECT COUNT(*) FROM point_mapping WHERE mapping_status='UNMAPPED'");
        int unmappedCount = 0;
        if (q.next()) unmappedCount = q.value(0).toInt();
        CHECK(unmappedCount == 1, "UNMAPPED 占位行 1 条");

        // m1 ↔ r1（YX,1），且 r1 行同时携带 RCD→SCD 的 s1 关联
        int rcd = 0, scd = 0;
        QString status;
        CHECK(mappingForMaster(q, m1, &rcd, &scd, &status), "查询 m1 映射行");
        CHECK(rcd == r1 && scd == s1 && status == QStringLiteral("AUTO"),
              "m1 复用 r1 的 RCD→SCD 行（rcd=r1, scd=s1, AUTO）");

        // m2 ↔ r2（YC,1）：即使协议 IOA=0x4001，也按类型内点号 1 关联；
        // r2 无 SCD 关联，需新建 AUTO 行。
        CHECK(mappingForMaster(q, m2, &rcd, &scd, &status), "查询 m2 映射行");
        CHECK(rcd == r2 && scd == 0 && status == QStringLiteral("AUTO"),
              "m2 新建 AUTO 行（rcd=r2, scd=0）");

        // m3 ↔ r3（YX,2）：同上，新建 AUTO 行
        CHECK(mappingForMaster(q, m3, &rcd, &scd, &status), "查询 m3 映射行");
        CHECK(rcd == r3 && scd == 0 && status == QStringLiteral("AUTO"),
              "m3 新建 AUTO 行（rcd=r3, scd=0）");

        // m4（YC,99）无对应 RCD，落 UNMAPPED 占位
        CHECK(mappingForMaster(q, m4, &rcd, &scd, &status), "查询 m4 映射行");
        CHECK(rcd == 0 && scd == 0 && status == QStringLiteral("UNMAPPED"),
              "m4 落 UNMAPPED 占位行（rcd=0, scd=0）");

        // 主厂站页面必须以 master_point 为基准。删除 m4 的派生映射后，
        // 页面查询仍应返回全部 4 个主站点，并把 m4 标记为无映射。
        q.prepare("DELETE FROM point_mapping WHERE master_point_id = ?");
        q.addBindValue(m4);
        CHECK(q.exec(), "删除 m4 派生映射用于页面基准测试");
        const QVector<MasterStationPointRecord> masterStationPoints = map.loadMasterStationPointTable(projectId);
        CHECK(masterStationPoints.size() == 4, "主厂站页面查询包含全部主站点");
        const auto m1It = std::find_if(masterStationPoints.cbegin(), masterStationPoints.cend(),
            [m1](const MasterStationPointRecord &point) { return point.masterPointId == m1; });
        CHECK(m1It != masterStationPoints.cend() && m1It->mappingCount == 1
                  && m1It->mappingId > 0 && m1It->rcdPointId == r1
                  && m1It->scdPointId == s1,
              "完整 AUTO 三表映射必须在主厂站页面显示为已建立");
        const auto m4It = std::find_if(masterStationPoints.cbegin(), masterStationPoints.cend(),
            [m4](const MasterStationPointRecord &point) { return point.masterPointId == m4; });
        CHECK(m4It != masterStationPoints.cend() && m4It->mappingCount == 0
                  && m4It->mappingId == 0,
              "没有 point_mapping 的主站点仍显示为未映射");
    } // 关闭连接句柄，允许 removeDatabase

    QSqlDatabase::removeDatabase(connName);

    std::printf("\n%s (%d 项失败)\n",
                g_failures == 0 ? "ALL PASS" : "HAS FAILURES", g_failures);
    return g_failures == 0 ? 0 : 1;
}
