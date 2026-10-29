// 映射重建（MappingRebuild）单元测试（控制台程序，不依赖 GUI，无需网络）
// 覆盖评审项5 的回归：跨 worker 公共流程的重构是否正确串联三个 Store
// 与各类映射重建。用临时 SQLite 文件库执行，不污染工程数据。
//
// 覆盖场景：
//   1. 每个 RCD 点生成且只生成一条核心映射，缺 SCD 时仍保留 UNMAPPED 行
//   2. 四类主站点均按 (point_type, master_point_no) 附加到 RCD 核心行；
//      主站无对应 RCD 点时不生成占位行
//   3. 重建过程中进度/阶段文本回调被调用
//   4. 工程库单工程假设（loadAllMasterPoints 读取库内全部主站点）行为一致
//
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QTemporaryDir>
#include <QtCore/QCoreApplication>
#include <QtSql/QSqlDatabase>
#include <QtSql/QSqlQuery>
#include <QtSql/QSqlError>

#include "projectdata/pointtypes.h"
#include "store/pointdata/pointdatarecords.h"
#include "store/pointdata/iedstore.h"
#include "projectdata/mapping/mappingrebuild.h"
#include "store/pointdata/mappingstore.h"
#include "store/pointdata/pointtablestore.h"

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

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    // SQLite 驱动随测试可执行文件部署在 install/bin/sqldrivers。
    QCoreApplication::addLibraryPath(QCoreApplication::applicationDirPath());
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

        // SCD 点：1 个普通点 + 1 个遥控点，验证四类统一经过 RCD。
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

        // RCD 点：r1/r4 可关联 SCD；r2/r3 无 SCD 对应但仍必须保留。
        const int r1 = pt.saveRcdPoint(projectId, 1, 1, PointType::YX,
                                       QStringLiteral("线路遥信1"), QStringLiteral("描述"),
                                       QStringLiteral("别名"),
                                       QStringLiteral("IF1/MMXU1.Pos.stVal"),
                                       0, false, QString());
        const int r2 = pt.saveRcdPoint(projectId, 1, 1, PointType::YC,
                                       QStringLiteral("线路遥测1"), QStringLiteral("描述"),
                                       QStringLiteral("别名"),
                                       QStringLiteral("IF1/NO_REF_YC"),
                                       0, false, QString());
        const int r3 = pt.saveRcdPoint(projectId, 2, 2, PointType::YX,
                                       QStringLiteral("线路遥信2"), QStringLiteral("描述"),
                                       QStringLiteral("别名"),
                                       QStringLiteral("IF1/NO_REF_YX2"),
                                       0, false, QString());
        const int r4 = pt.saveRcdPoint(projectId, 1, 1, PointType::YK,
                                       QStringLiteral("断路器遥控"), QStringLiteral("描述"),
                                       QStringLiteral("别名"),
                                       QStringLiteral("IF1/CSWI1.Pos.Oper"),
                                       0, false, QString());
        CHECK(r1 > 0 && r2 > 0 && r3 > 0 && r4 > 0, "保存四类 RCD 核心点成功");

        // 主站点：m1/m2/m3/m5 可按类型内点号关联；m4 是无 RCD 的孤立点。
        const int m1 = pt.saveMasterPoint(projectId, 1, QStringLiteral("线路遥信1"),
                                          QStringLiteral("描述"), PointType::YX, 1, 1);
        const int m2 = pt.saveMasterPoint(projectId, 1, QStringLiteral("线路遥测1"),
                                          QStringLiteral("描述"), PointType::YC, 0x4001, 1);
        const int m3 = pt.saveMasterPoint(projectId, 2, QStringLiteral("线路遥信2"),
                                          QStringLiteral("描述"), PointType::YX, 2, 1);
        const int m4 = pt.saveMasterPoint(projectId, 3, QStringLiteral("备用遥测"),
                                          QStringLiteral("描述"), PointType::YC, 99, 1);
        const int m5 = pt.saveMasterPoint(projectId, 1, QStringLiteral("断路器遥控"),
                                          QStringLiteral("描述"), PointType::YK, 0x6001, 1);
        CHECK(m1 > 0 && m2 > 0 && m3 > 0 && m4 > 0 && m5 > 0, "保存主站点成功");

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
        CHECK(total == 4, "映射表行数严格等于 RCD 点数");

        q.exec("SELECT COUNT(*) FROM point_mapping WHERE mapping_status='AUTO'");
        int autoCount = 0;
        if (q.next()) autoCount = q.value(0).toInt();
        CHECK(autoCount == 2, "SCD和主站均关联的 AUTO 行 2 条");

        q.exec("SELECT COUNT(*) FROM point_mapping WHERE mapping_status='UNMAPPED'");
        int unmappedCount = 0;
        if (q.next()) unmappedCount = q.value(0).toInt();
        CHECK(unmappedCount == 2, "缺少SCD的RCD核心行保持 UNMAPPED");

        // m1 ↔ r1（YX,1），且 r1 行同时携带 RCD→SCD 的 s1 关联
        int rcd = 0, scd = 0;
        QString status;
        CHECK(mappingForMaster(q, m1, &rcd, &scd, &status), "查询 m1 映射行");
        CHECK(rcd == r1 && scd == s1 && status == QStringLiteral("AUTO"),
              "m1 复用 r1 的 RCD→SCD 行（rcd=r1, scd=s1, AUTO）");

        // m2 ↔ r2（YC,1）：即使协议 IOA=0x4001，也按类型内点号 1 关联。
        CHECK(mappingForMaster(q, m2, &rcd, &scd, &status), "查询 m2 映射行");
        CHECK(rcd == r2 && scd == 0 && status == QStringLiteral("UNMAPPED"),
              "m2 附加到缺SCD的RCD核心行并保持UNMAPPED");

        // m3 ↔ r3（YX,2）：同上，新建 AUTO 行
        CHECK(mappingForMaster(q, m3, &rcd, &scd, &status), "查询 m3 映射行");
        CHECK(rcd == r3 && scd == 0 && status == QStringLiteral("UNMAPPED"),
              "m3 附加到缺SCD的RCD核心行并保持UNMAPPED");

        CHECK(mappingForMaster(q, m5, &rcd, &scd, &status), "查询遥控映射行");
        CHECK(rcd == r4 && scd == s2 && status == QStringLiteral("AUTO"),
              "遥控同样按 RCD→SCD→主站形成完整链");

        CHECK(!mappingForMaster(q, m4, &rcd, &scd, &status),
              "无RCD的主站孤立点不生成映射占位行");

        // 主厂站页面必须以 master_point 为基准。删除 m4 的派生映射后，
        // 页面查询仍应返回全部 4 个主站点，并把 m4 标记为无映射。
        q.prepare("DELETE FROM point_mapping WHERE master_point_id = ?");
        q.addBindValue(m4);
        CHECK(q.exec(), "删除 m4 派生映射用于页面基准测试");
        const QVector<MasterStationPointRecord> masterStationPoints = map.loadMasterStationPointTable(projectId);
        CHECK(masterStationPoints.size() == 5, "主厂站页面查询包含全部主站点");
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

        // 以真实SQLite映射行为回归：完整匹配、旧前缀误关联的清除、歧义与人工保护。
        auto scdPoints = ied.loadAllScdPoints();
        auto rcdPoints = pt.loadAllRcdPoints();
        auto corePoint = *std::find_if(rcdPoints.cbegin(), rcdPoints.cend(),
            [r1](const RcdPointRecord &p) { return p.id == r1; });
        auto candidate = *std::find_if(scdPoints.cbegin(), scdPoints.cend(),
            [s1](const ScdPointRecord &p) { return p.id == s1; });
        corePoint.reference = "IED1LD0/GGIO1$ST$Alm1$stVal";
        candidate.reference = "IED1LD0/GGIO1$ST$Alm1.stVal";
        MappingRebuild::buildRcdToScdMapping(map, projectId, {candidate}, {corePoint});
        CHECK(mappingForMaster(q, m1, &rcd, &scd, &status) && scd == s1,
              "唯一完整规范化引用自动关联");
        corePoint.reference = "IED1LD0/GGIO1$ST$Alm1";
        MappingRebuild::buildRcdToScdMapping(map, projectId, {candidate}, {corePoint});
        CHECK(mappingForMaster(q, m1, &rcd, &scd, &status) && scd == s1,
              "遥信对象唯一状态值写入SCD关联");
        corePoint.reference = "IED1LD0/GGIO1$ST$Alm1$stVal";
        candidate.reference = "IED1LD0/GGIO1$ST$Alm1";
        MappingRebuild::buildRcdToScdMapping(map, projectId, {candidate}, {corePoint});
        CHECK(mappingForMaster(q, m1, &rcd, &scd, &status) && scd == 0,
              "仅部分引用时清除已有自动SCD关联");
        candidate.reference = corePoint.reference;
        auto duplicate = candidate;
        duplicate.id = s2;
        MappingRebuild::buildRcdToScdMapping(
            map, projectId, {candidate, duplicate}, {corePoint});
        CHECK(mappingForMaster(q, m1, &rcd, &scd, &status) && scd == 0,
              "两个完整候选不能任取一条");
        MappingRebuild::buildRcdToScdMapping(
            map, projectId, {duplicate, candidate}, {corePoint});
        CHECK(mappingForMaster(q, m1, &rcd, &scd, &status) && scd == 0,
              "歧义结果不依赖SCD遍历顺序");
        MappingRebuild::buildRcdToScdMapping(map, projectId, {candidate}, {corePoint});
        q.prepare("UPDATE point_mapping SET mapping_status='MANUAL' WHERE rcd_point_id=?");
        q.addBindValue(r1);
        CHECK(q.exec(), "设置人工映射");
        MappingRebuild::buildRcdToScdMapping(
            map, projectId, {candidate, duplicate}, {corePoint});
        CHECK(mappingForMaster(q, m1, &rcd, &scd, &status) && scd == s1 && status == "MANUAL",
              "规则收紧不覆盖用户人工映射");

        // 确认绑定关联内容，而不是仅绑定映射ID；无变化重建不能误清除。
        const int mappingId = m1It->mappingId;
        const auto confirmed = [&] {
            QSqlQuery value(db);
            value.prepare("SELECT manual_confirmed FROM point_mapping WHERE id=?");
            value.addBindValue(mappingId);
            return value.exec() && value.next() && value.value(0).toBool();
        };
        CHECK(map.setMappingManualConfirmed(mappingId, true, "tester"), "设置人工确认");
        CHECK(map.updateMappingLinks(mappingId, s1, r1, m1) && confirmed(), "原关联不变保留确认");
        CHECK(map.updateMappingLinks(mappingId, s2, r1, m1) && !confirmed(), "SCD关联变更撤销确认");
        CHECK(map.updateMappingRecord(mappingId, s1, r1, m1, "MANUAL")
                  && map.setMappingManualConfirmed(mappingId, true, "tester"),
              "准备带状态的关联更新");
        CHECK(map.updateMappingRecord(mappingId, s1, r1, m1, "AUTO") && confirmed(),
              "仅改变映射状态保留人工确认");
        CHECK(!map.updateMappingRecord(mappingId, s1, 0, m1, "AUTO") && confirmed()
                  && !map.updateMappingLinks(0, s1, r1, m1),
              "非法RCD或映射ID拒绝更新并保留原确认");
        CHECK(q.exec("CREATE TRIGGER reject_mapping_update BEFORE UPDATE ON point_mapping "
                     "BEGIN SELECT RAISE(ABORT,'injected mapping failure'); END"),
              "注入映射更新失败");
        CHECK(!map.updateMappingRecord(mappingId, s2, r1, m1, "UNMAPPED") && confirmed(),
              "SQL失败不改写关联或撤销原确认");
        CHECK(q.exec("DROP TRIGGER reject_mapping_update"), "移除映射更新故障");
        CHECK(map.updateMappingRecord(mappingId, 0, r1, 0, "UNMAPPED") && !confirmed(),
              "解除可选关联写入NULL并撤销确认");
        const auto detached = map.loadPointMappings(projectId);
        const auto detachedIt = std::find_if(detached.cbegin(), detached.cend(),
            [mappingId](const PointMappingRecord &record) { return record.id == mappingId; });
        CHECK(detachedIt != detached.cend() && detachedIt->scdPointId == 0
                  && detachedIt->masterPointId == 0 && detachedIt->mappingStatus == "UNMAPPED",
              "关联与状态在同次更新中保持一致");
        map.updateMappingLinks(mappingId, s1, r1, m1);
        map.updateMappingStatus(mappingId, "AUTO");
        map.setMappingManualConfirmed(mappingId, true, "tester");
        MappingRebuild::buildRcdToScdMapping(map, projectId, scdPoints, rcdPoints);
        MappingRebuild::buildMasterToRcdMapping(
            map, projectId, pt.loadAllMasterPoints(), rcdPoints);
        CHECK(confirmed(), "无变化自动重建保留确认");
        MappingRebuild::buildRcdToScdMapping(map, projectId, {}, {corePoint});
        CHECK(!confirmed(), "自动SCD关联失效撤销确认");
        map.updateMappingLinks(mappingId, s1, r1, m1);
        map.setMappingManualConfirmed(mappingId, true, "tester");
        MappingRebuild::buildMasterToRcdMapping(map, projectId, {}, rcdPoints);
        CHECK(!confirmed(), "主站不再覆盖该点时撤销确认");
        map.updateMappingLinks(mappingId, s1, r1, m1);
        map.setMappingManualConfirmed(mappingId, true, "tester");
        pt.deleteMasterPoints(projectId);
        CHECK(!confirmed(), "主站重导入前撤销确认，防止主键复用");

        // RCD 重导入只能清理目标工程映射，不得把同库其他工程一并删除。
        CHECK(q.exec("INSERT INTO project(id, name) VALUES(2, '其他工程')"), "创建其他工程");
        const int otherRcd = pt.saveRcdPoint(2, 1, 1, PointType::YX,
                                             QStringLiteral("其他工程点"), {}, {}, {},
                                             0, false, {});
        CHECK(otherRcd > 0
                  && map.savePointMapping(2, 0, otherRcd, 0, 0, 0.0, "UNMAPPED") > 0,
              "保存其他工程映射");
        QString deleteError;
        CHECK(map.deletePointMappings(projectId, &deleteError) && deleteError.isEmpty(),
              "按工程清理映射成功");
        CHECK(!map.hasPointMappings(projectId) && map.hasPointMappings(2),
              "清理目标工程不影响其他工程映射");
    } // 关闭连接句柄，允许 removeDatabase

    QSqlDatabase::removeDatabase(connName);

    std::printf("\n%s (%d 项失败)\n",
                g_failures == 0 ? "ALL PASS" : "HAS FAILURES", g_failures);
    return g_failures == 0 ? 0 : 1;
}
