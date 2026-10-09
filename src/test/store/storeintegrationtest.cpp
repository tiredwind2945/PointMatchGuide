// Store 层集成测试：通过临时 SQLite 文件验证多个 Store 的建表与 CRUD。
// 覆盖正常写读、唯一约束、更新/删除、版本递增。
#include "projectdata/pointtypes.h"
#include "store/metadata/configstore.h"
#include "store/metadata/projectstore.h"
#include "store/pointdata/iedstore.h"
#include "store/pointdata/mappingstore.h"
#include "store/pointdata/pointtablestore.h"

#include <QCoreApplication>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>

#include <cstdio>

namespace {

int g_failures = 0;

#define CHECK(condition, message)                                                    \
    do {                                                                             \
        if (condition)                                                               \
            std::printf("OK:   %s\n", message);                                    \
        else {                                                                       \
            std::printf("FAIL: %s (%s:%d)\n", message, __FILE__, __LINE__);         \
            ++g_failures;                                                            \
        }                                                                            \
    } while (false)

void testConfigStore(const QString &databasePath)
{
    const QString connectionName = QStringLiteral("pmg_store_config_test");
    {
        QSqlDatabase database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"),
                                                           connectionName);
        database.setDatabaseName(databasePath);
        CHECK(database.open(), "打开临时配置库");
        if (!database.isOpen())
            return;

        ConfigStore store;
        store.setDatabase(database);
        store.createTables();
        store.seedInitialAdministrator();
        CHECK(store.getAllUsers().size() == 1, "初始化唯一管理员");

        UserInfo user;
        CHECK(store.login(QStringLiteral("admin"), QStringLiteral("admin123"), &user),
              "正确账号可以登录");
        CHECK(user.role == QStringLiteral("管理员"), "登录返回完整用户信息");
        CHECK(user.mustChangePassword, "初始管理员必须修改密码");
        CHECK(!store.login(QStringLiteral("admin"), QStringLiteral("wrong")),
              "错误密码不能登录");
        QSqlQuery storedPassword(database);
        CHECK(storedPassword.exec(QStringLiteral(
                  "SELECT password_hash FROM users WHERE username='admin'"))
                  && storedPassword.next()
                  && storedPassword.value(0).toString().startsWith(QStringLiteral("pbkdf2-sha256$"))
                  && !storedPassword.value(0).toString().contains(QStringLiteral("admin123")),
              "密码只保存带盐PBKDF2散列");
        CHECK(!store.changePassword(user.id, QStringLiteral("short1")),
              "弱密码不能替换初始密码");
        CHECK(store.changePassword(user.id, QStringLiteral("StrongPass2026")),
              "强密码可以替换初始密码");
        UserInfo changedUser;
        CHECK(!store.login(QStringLiteral("admin"), QStringLiteral("admin123"))
                  && store.login(QStringLiteral("admin"), QStringLiteral("StrongPass2026"),
                                 &changedUser)
                  && !changedUser.mustChangePassword,
              "改密后旧密码失效且强制改密标记清除");
        CHECK(!store.addUser(QStringLiteral("admin"), QStringLiteral("OtherPass2026"),
                             QStringLiteral("管理员")),
              "用户名唯一约束生效");

        SecurityAuditEntry audit;
        audit.userId = changedUser.id;
        audit.username = changedUser.username;
        audit.action = QStringLiteral("TEST");
        audit.target = QStringLiteral("storeintegration");
        audit.result = QStringLiteral("SUCCESS");
        CHECK(store.appendSecurityAudit(audit) && store.getSecurityAudit().size() == 1,
              "安全审计记录只追加写入");
        QSqlQuery mutateAudit(database);
        CHECK(!mutateAudit.exec(QStringLiteral(
                  "UPDATE security_audit_log SET result='CHANGED'"))
                  && !mutateAudit.exec(QStringLiteral("DELETE FROM security_audit_log")),
              "数据库触发器拒绝修改或删除安全审计");

        const QString path = QStringLiteral("D:/projects/station-a");
        const int recentId = store.addRecentProject(
            QStringLiteral("工程A"), path, QStringLiteral("变电站A"));
        CHECK(recentId > 0, "保存最近工程");
        CHECK(store.updateRecentProject(path, QStringLiteral("工程A-更新"),
                                        QStringLiteral("变电站A-更新")),
              "更新最近工程");
        const auto recent = store.getRecentProjects();
        CHECK(recent.size() == 1 && recent[0].name == QStringLiteral("工程A-更新"),
              "读取更新后的最近工程");

        const QString pathB = QStringLiteral("D:/projects/station-b");
        CHECK(store.addRecentProject(QStringLiteral("工程B"), pathB,
                                     QStringLiteral("变电站B")) > 0,
              "保存第二个最近工程");
        CHECK(store.addRecentProject(QStringLiteral("工程A-更新"), path,
                                     QStringLiteral("变电站A-更新")) > 0,
              "重新打开已有工程时刷新最近记录");
        const auto reorderedRecent = store.getRecentProjects();
        CHECK(reorderedRecent.size() == 2 && reorderedRecent[0].path == path,
              "重新打开的工程移动到最近工程首位");

        CHECK(store.removeRecentProject(path), "删除最近工程");
        CHECK(store.removeRecentProject(pathB), "删除第二个最近工程");
        CHECK(store.getRecentProjects().isEmpty(), "最近工程删除后列表为空");

        database.close();
    }
    QSqlDatabase::removeDatabase(connectionName);
}

void testProjectStores(const QString &databasePath)
{
    const QString connectionName = QStringLiteral("pmg_store_project_test");
    {
        QSqlDatabase database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"),
                                                           connectionName);
        database.setDatabaseName(databasePath);
        CHECK(database.open(), "打开临时工程库");
        if (!database.isOpen())
            return;

        ProjectStore projectStore;
        projectStore.setDatabase(database);
        projectStore.createTables();
        const int projectId = projectStore.ensureProject(
            QStringLiteral("测试工程"), QStringLiteral("说明"),
            QStringLiteral("station_remote_check"));
        CHECK(projectId > 0, "创建工程记录");
        CHECK(projectStore.validateSingleProject(), "新建库满足一库一工程约束");
        CHECK(projectStore.ensureProject(QStringLiteral("测试工程-更新"),
                                         QStringLiteral("更新说明")) == projectId,
              "重复初始化更新唯一工程记录");
        QSqlQuery projectCount(database);
        CHECK(projectCount.exec(QStringLiteral("SELECT COUNT(*) FROM project"))
                  && projectCount.next() && projectCount.value(0).toInt() == 1,
              "重复初始化不会新增工程记录");
        QSqlQuery secondProject(database);
        CHECK(!secondProject.exec(QStringLiteral(
                  "INSERT INTO project (id, name) VALUES (2, '非法第二工程')")),
              "数据库约束拒绝第二条工程记录");
        CHECK(projectStore.projectMode() == QStringLiteral("station_remote_check"), "读取工程模式");

        const int file1 = projectStore.saveProjectFile(
            1, QString(), QStringLiteral("a.scd"), QStringLiteral("/tmp/a.scd"), 10,
            QStringLiteral("md5-a"));
        const int file2 = projectStore.saveProjectFile(
            1, QString(), QStringLiteral("b.scd"), QStringLiteral("/tmp/b.scd"), 20,
            QStringLiteral("md5-b"));
        CHECK(file1 > 0 && file2 > 0, "自动分配文件版本并保存");
        CHECK(projectStore.getNextFileVersion(1) == QStringLiteral("3"),
              "文件版本按数值递增");
        const auto files = projectStore.getProjectFiles(1);
        CHECK(files.size() == 2, "按类型读取工程文件");
        CHECK(files.size() == 2 && files[0].value(QStringLiteral("is_current")).toInt() == 1
                  && files[1].value(QStringLiteral("is_current")).toInt() == 0,
              "同类型仅最新文件为当前版本");

        QSqlQuery failCurrent(database);
        CHECK(failCurrent.exec(QStringLiteral(
                  "CREATE TRIGGER reject_current_switch BEFORE UPDATE OF is_current ON project_file "
                  "WHEN OLD.id=%1 AND NEW.is_current=0 "
                  "BEGIN SELECT RAISE(FAIL,'test current failure'); END").arg(file2)),
              "创建 current 切换失败触发器");
        CHECK(projectStore.saveProjectFile(
                  1, QString(), QStringLiteral("c.scd"), QStringLiteral("/tmp/c.scd"), 30,
                  QStringLiteral("md5-c")) < 0,
              "current 切换失败时文件版本保存失败");
        const auto retainedFiles = projectStore.getProjectFiles(1);
        CHECK(retainedFiles.size() == 2
                  && retainedFiles[0].value(QStringLiteral("id")).toInt() == file2
                  && retainedFiles[0].value(QStringLiteral("is_current")).toInt() == 1,
              "current 切换失败时回滚新版本并保留原当前版本");
        CHECK(failCurrent.exec(QStringLiteral("DROP TRIGGER reject_current_switch")),
              "删除 current 切换失败触发器");

        PointTableStore pointStore;
        pointStore.setDatabase(database);
        pointStore.createTables();
        IedStore iedStore;
        iedStore.setDatabase(database);
        iedStore.createTables();
        MappingStore mappingStore;
        mappingStore.setDatabase(database);
        mappingStore.createTables();
        const int rcdPointId = pointStore.saveRcdPoint(
            projectId, 1, 1, PointType::YX, QStringLiteral("合成遥信"), {},
            QStringLiteral("DST1"), QStringLiteral("DST1"), 0, true, {});
        CHECK(rcdPointId > 0, "保存合成 RCD 遥信");
        CHECK(pointStore.saveRcdMergedMember(projectId, rcdPointId, 1,
                                              QStringLiteral("IED1/LD0$ST$A$stVal"), true) > 0
                  && pointStore.saveRcdMergedMember(projectId, rcdPointId, 2,
                                                     QStringLiteral("IED1/LD0$ST$B$stVal"), false) > 0,
              "保存按公式顺序展开的合成子信号");
        const auto rcdPoints = pointStore.loadRcdPoints(projectId);
        CHECK(rcdPoints.size() == 1
                  && rcdPoints.constFirst().mergedReferences
                         == QStringList({QStringLiteral("IED1/LD0$ST$A$stVal"),
                                         QStringLiteral("IED1/LD0$ST$B$stVal")})
                  && rcdPoints.constFirst().selectedMergedReference
                         == QStringLiteral("IED1/LD0$ST$A$stVal"),
              "读取合成子信号顺序及默认第一项");
        CHECK(pointStore.saveRcdMergedMember(projectId, rcdPointId, 3,
                                              QStringLiteral("IED1/LD0$ST$C$stVal"), true) < 0,
              "同一合成信号只允许一个默认子信号");
        const auto members = pointStore.loadRcdMergedMembers(projectId);
        CHECK(members.size() == 2
                  && pointStore.selectRcdMergedMember(projectId, rcdPointId, members.at(1).id),
              "切换合成子信号选择");
        const auto selectedRcd = pointStore.loadRcdPointByPointNo(projectId, 1);
        CHECK(selectedRcd.selectedMergedReference == QStringLiteral("IED1/LD0$ST$B$stVal"),
              "重新读取时保留用户选择的子信号");
        CHECK(!pointStore.selectRcdMergedMember(projectId, rcdPointId, 999999)
                  && pointStore.loadRcdPointByPointNo(projectId, 1).selectedMergedReference
                         == QStringLiteral("IED1/LD0$ST$B$stVal"),
              "无效子信号选择不会清空既有选择");

        const int mappingId = mappingStore.savePointMapping(
            projectId, 0, rcdPointId, 0, 0, 1.0, QStringLiteral("AUTO"));
        CHECK(mappingId > 0, "保存逐点映射");
        QSqlQuery polarity(database);
        for (int negative : {0, 1, -1, 2}) {
            polarity.prepare("UPDATE rcd_point SET negative=? WHERE id=?");
            polarity.addBindValue(negative);
            polarity.addBindValue(rcdPointId);
            CHECK(polarity.exec(), "更新 RCD 极性测试输入");
            QString error;
            const auto mappings = mappingStore.loadPointMappings(projectId, &error);
            CHECK(error.isEmpty() && mappings.size() == 1
                      && mappings.constFirst().rcdNegative == negative,
                  "映射快照保留正常、取反和异常 RCD 极性值");
        }
        polarity.prepare("UPDATE rcd_point SET negative=NULL WHERE id=?");
        polarity.addBindValue(rcdPointId);
        CHECK(polarity.exec(), "设置缺失 RCD 极性测试输入");
        QString mappingError;
        const auto nullableMappings = mappingStore.loadPointMappings(projectId, &mappingError);
        CHECK(mappingError.isEmpty() && nullableMappings.size() == 1
                  && nullableMappings.constFirst().rcdNegative == 0,
              "缺失极性的映射沿用正极性默认值");
        PointAcceptanceMetadata metadata;
        metadata.actionTime = QStringLiteral("2026-09-17T10:00:00.000");
        metadata.acceptanceTime = QStringLiteral("2026-09-17T10:00:01.000");
        metadata.acceptorName = QStringLiteral("operator-a");
        metadata.channelResults = QStringLiteral("IEC104 A=PASS");
        CHECK(mappingStore.updateMappingTestResult(
                  mappingId, QStringLiteral("PASS"), QStringLiteral("合"),
                  QStringLiteral("合"), 0.0, QString(), metadata),
              "逐点结果同时写入当前状态和不可变过程记录");
        QSqlQuery acceptanceCount(database);
        CHECK(acceptanceCount.exec(QStringLiteral(
                  "SELECT COUNT(*), acceptor_name FROM point_acceptance_record"))
                  && acceptanceCount.next() && acceptanceCount.value(0).toInt() == 1
                  && acceptanceCount.value(1).toString() == QStringLiteral("operator-a"),
              "逐点验收记录保存验收人和过程字段");
        QSqlQuery mutateAcceptance(database);
        CHECK(!mutateAcceptance.exec(QStringLiteral(
                  "UPDATE point_acceptance_record SET status='FAIL'"))
                  && !mutateAcceptance.exec(QStringLiteral("DELETE FROM point_acceptance_record")),
              "数据库触发器拒绝修改或删除逐点验收记录");

        database.close();
    }
    QSqlDatabase::removeDatabase(connectionName);
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QTemporaryDir directory;
    CHECK(directory.isValid(), "创建测试数据库临时目录");
    if (!directory.isValid())
        return 1;

    testConfigStore(directory.filePath(QStringLiteral("config.db")));
    testProjectStores(directory.filePath(QStringLiteral("project.db")));
    std::printf("\n%s (%d 项失败)\n",
                g_failures == 0 ? "ALL PASS" : "HAS FAILURES", g_failures);
    return g_failures == 0 ? 0 : 1;
}
