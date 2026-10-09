#include "projectdata/pointtypes.h"
#include "store/pointdata/pointtablestore.h"

#include <QCoreApplication>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>

#include <cstdio>

namespace {

bool require(bool condition, const char *message)
{
    if (!condition)
        std::fprintf(stderr, "FAIL: %s\n", message);
    return condition;
}

}  // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    // SQLite 驱动随测试可执行文件部署在 install/bin/sqldrivers。
    QCoreApplication::addLibraryPath(QCoreApplication::applicationDirPath());

    QTemporaryDir temporaryDir;
    if (!require(temporaryDir.isValid(), "临时目录必须可用"))
        return 1;

    bool ok = true;
    const QString connectionName = QStringLiteral("point_table_store_test");
    {
        QSqlDatabase database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connectionName);
        database.setDatabaseName(temporaryDir.filePath(QStringLiteral("project.db")));
        if (!database.open()) {
            std::fprintf(stderr, "SQLite 驱动不可用: %s；已发现驱动: %s\n",
                         database.lastError().text().toUtf8().constData(),
                         QSqlDatabase::drivers().join(QStringLiteral(", ")).toUtf8().constData());
            return 1;
        }

        PointTableStore store;
        store.setDatabase(database);
        store.createTables();
        QString schemaError;
        ok &= require(store.validateRcdSchema(&schemaError) && schemaError.isEmpty(),
                      "新建工程的 RCD 表结构应通过校验");

        // 遥信按 RCD 解析顺序插入为 2、1，读取时必须恢复为 1、2。
        ok &= require(store.saveRcdPoint(1, 2, 1002, PointType::YX,
                                         QStringLiteral("遥信二"), {}, {}, {}, 0, false, {}) > 0,
                      "应保存顺序为 2 的遥信点");
        ok &= require(store.saveRcdPoint(1, 1, 1001, PointType::YX,
                                         QStringLiteral("遥信一"), {}, {}, {}, 0, false, {}, {"未知参与量 OP404"}) > 0,
                      "应保存顺序为 1 的遥信点");
        // 遥测允许复用顺序值，因顺序只在同一点类型内唯一。
        ok &= require(store.saveRcdPoint(1, 1, 2001, PointType::YC,
                                         QStringLiteral("遥测一"), {}, {}, {}, 0, false, {}) > 0,
                      "应保存顺序为 1 的遥测点");
        ok &= require(store.saveRcdPoint(2, 1, 3001, PointType::YX,
                                         QStringLiteral("其他工程遥信"), {}, {}, {}, 0, false, {}) > 0,
                      "不同工程允许复用同类型顺序");

        const auto points = store.loadRcdPoints(1);
        ok &= require(points.value(0).mergedErrors == QStringList{"未知参与量 OP404"},
                      "工程RCD查询保留合成公式诊断");
        ok &= require(store.loadRcdPointByPointNo(1, 1001).mergedErrors == points.value(0).mergedErrors,
                      "单点查询保留合成公式诊断");
        ok &= require(store.loadAllRcdPoints().value(0).mergedErrors == points.value(0).mergedErrors,
                      "一致性校验快照查询保留合成公式诊断");
        ok &= require(points.size() == 3, "应读回全部 RCD 点");
        ok &= require(points.value(0).pointType == PointType::YX
                          && points.value(0).orderIndex == 1
                          && points.value(0).pointNo == 1001,
                      "遥信必须按同类型顺序读取");
        ok &= require(points.value(1).pointType == PointType::YX
                          && points.value(1).orderIndex == 2
                          && points.value(1).pointNo == 1002,
                      "遥信第二点必须保持顺序");
        ok &= require(points.value(2).pointType == PointType::YC
                          && points.value(2).orderIndex == 1,
                      "遥测必须使用独立顺序空间");

        QString duplicateError;
        ok &= require(store.saveRcdPoint(1, 1, 1003, PointType::YX,
                                         QStringLiteral("重复顺序"), {}, {}, {}, 0, false,
                                         {}, {}, &duplicateError) < 0,
                      "同工程同类型的重复顺序必须拒绝保存");
        ok &= require(duplicateError.contains(QStringLiteral("UNIQUE"), Qt::CaseInsensitive),
                      "重复顺序必须返回真实唯一约束错误");
        QString invalidOrderError;
        ok &= require(store.saveRcdPoint(1, 0, 1004, PointType::YX,
                                         QStringLiteral("非法顺序"), {}, {}, {}, 0, false,
                                         {}, {}, &invalidOrderError) < 0,
                      "非正顺序必须拒绝保存");
        ok &= require(invalidOrderError.contains(QStringLiteral("orderIndex")),
                      "非法顺序必须返回可定位的参数错误");

        // 参与量描述/别名必须和引用一起落库；切换选择不能覆盖元数据。
        const int rcdId = points.constFirst().id;
        const int firstMember = store.saveRcdMergedMember(1, rcdId, 1, "IED/first", true,
            QStringLiteral("智能终端B事故总信号"), "OP1");
        const int secondMember = store.saveRcdMergedMember(1, rcdId, 2, "IED/second", false);
        ok &= require(firstMember > 0 && secondMember > 0, "保存有描述和无描述的参与量");
        auto members = store.loadRcdMergedMembers(1);
        ok &= require(members.size() == 2
            && members.at(0).description == QStringLiteral("智能终端B事故总信号")
            && members.at(0).alias == "OP1" && members.at(0).reference == "IED/first"
            && members.at(1).description.isEmpty() && members.at(1).alias.isEmpty(),
            "参与量元数据必须原样读取，缺失值保持为空");
        ok &= require(!store.selectRcdMergedMember(1, rcdId, 999999), "拒绝不存在的参与量");
        ok &= require(store.loadRcdMergedMembers(1).value(0).selected, "失败选择保持原成员");
        ok &= require(store.selectRcdMergedMember(1, rcdId, secondMember), "切换有效参与量");
        members = store.loadRcdMergedMembers(1);
        ok &= require(members.value(1).selected && !members.value(0).selected
            && members.value(0).description == QStringLiteral("智能终端B事故总信号"),
            "选择切换不丢失描述");

        QString formulaError;
        const QMap<QString,QString> formulas{{"DST1","A|B"},{"DST2","!DST1"}};
        ok &= require(store.replaceRcdExpressions(1,formulas,&formulaError), "保存合成公式");
        ok &= require(store.loadRcdExpressions(1,&formulaError)==formulas, "嵌套公式原样往返");
        ok &= require(store.replaceRcdExpressions(2,{{"OTHER","A&B"}},&formulaError), "保存其他工程公式");
        ok &= require(!store.replaceRcdExpressions(0,formulas,&formulaError), "拒绝非法工程");
        ok &= require(database.transaction(), "开启公式替换事务");
        ok &= require(store.replaceRcdExpressions(1,{{"NEW","A&B"}},&formulaError), "替换公式");
        ok &= require(database.rollback() && store.loadRcdExpressions(1,&formulaError)==formulas, "回滚恢复完整旧公式");

        // RCD 重导入只能清理当前工程，不能影响其他工程的顺序任务。
        QString deleteError;
        ok &= require(store.deleteRcdPoints(1, &deleteError) && deleteError.isEmpty(),
                      "删除当前工程 RCD 数据应成功");
        ok &= require(store.loadRcdPoints(1).isEmpty(), "删除当前工程的 RCD 点");
        ok &= require(store.loadRcdMergedMembers(1).isEmpty(), "重导入清理旧参与量及其描述");
        ok &= require(store.loadRcdExpressions(1,&formulaError).isEmpty() && store.loadRcdExpressions(2,&formulaError).size()==1, "公式按工程清理");
        const auto otherProjectPoints = store.loadRcdPoints(2);
        ok &= require(otherProjectPoints.size() == 1
                          && otherProjectPoints.constFirst().pointNo == 3001,
                      "删除当前工程不能清理其他工程的 RCD 点");

        database.close();
    }
    QSqlDatabase::removeDatabase(connectionName);

    // 历史表只诊断、不补列：导入层据此在清库前拒绝并提示新建工程。
    const QString oldConnectionName = QStringLiteral("point_table_store_old_schema_test");
    {
        QSqlDatabase database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), oldConnectionName);
        database.setDatabaseName(temporaryDir.filePath(QStringLiteral("old-project.db")));
        ok &= require(database.open(), "应打开历史结构测试库");
        QSqlQuery schema(database);
        ok &= require(schema.exec(
            "CREATE TABLE rcd_point (id INTEGER PRIMARY KEY, project_id INTEGER NOT NULL, "
            "order_index INTEGER NOT NULL, point_no INTEGER, point_type INTEGER, name TEXT, "
            "description TEXT, alias TEXT, reference TEXT, negative INTEGER, time_tag INTEGER, "
            "private_info TEXT, remark TEXT)"), "应创建缺少诊断字段的历史 RCD 表");
        ok &= require(schema.exec(
            "CREATE TABLE rcd_merged_member (id INTEGER PRIMARY KEY, project_id INTEGER NOT NULL, "
            "rcd_point_id INTEGER NOT NULL, sequence_no INTEGER NOT NULL, reference TEXT NOT NULL, "
            "is_selected INTEGER NOT NULL DEFAULT 0)"), "应创建缺少元数据字段的历史合并成员表");

        PointTableStore store;
        store.setDatabase(database);
        QString schemaError;
        ok &= require(!store.validateRcdSchema(&schemaError), "历史 RCD 表结构必须被拒绝");
        ok &= require(schemaError.contains(QStringLiteral("rcd_point"))
                          && schemaError.contains(QStringLiteral("merged_errors"))
                          && schemaError.contains(QStringLiteral("rcd_merged_member"))
                          && schemaError.contains(QStringLiteral("description"))
                          && schemaError.contains(QStringLiteral("alias"))
                          && schemaError.contains(QStringLiteral("不迁移历史库")),
                      "历史库诊断必须列出缺失字段和处理方式");
        database.close();
    }
    QSqlDatabase::removeDatabase(oldConnectionName);
    return ok ? 0 : 1;
}
