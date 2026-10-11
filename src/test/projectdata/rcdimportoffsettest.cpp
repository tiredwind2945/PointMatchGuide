#include "projectdata/import/projectmanager.h"
#include "projectdata/import/rcdimportworker.h"
#include "projectdata/import/rcdpointtablepreview.h"
#include "projectdata/pointtypes.h"
#include "store/configuration/pointtableimportconfigstore.h"
#include "store/metadata/projectstore.h"
#include "store/pointdata/iedstore.h"
#include "store/pointdata/mappingstore.h"
#include "store/pointdata/pointtablestore.h"

#include <QCoreApplication>
#include <QByteArray>
#include <QFile>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>

#include <algorithm>
#include <cstdio>
#include <limits>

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

QString writeRcd(QTemporaryDir &directory, const QString &name, const QString &content)
{
    const QString path = directory.filePath(name);
    QFile file(path);
    const QByteArray bytes = content.toUtf8();
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size())
        return {};
    return path;
}

QString validRcdContent()
{
    return QStringLiteral(
        "<!Entity=RCD>\n"
        "<遥信转发信息>\n"
        "@ sn yxNo reference des alias type negative timeTag priv\n"
        "# 9 7 IED1/LD0$ST$A$stVal 遥信A NULL SinglePoint Positive true NULL\n"
        "# 2 3 IED1/LD0$ST$B$stVal 遥信B NULL SinglePoint Positive true NULL\n"
        "</遥信转发信息>\n"
        "<遥测转发信息>\n"
        "@ sn ycNo reference des alias type timeTag factor offset threshold priv\n"
        "# 5 20 IED1/LD0$MX$A$mag$f 遥测A NULL FloatValue true 1 0 0 NULL\n"
        "</遥测转发信息>\n"
        "<遥控转发信息>\n"
        "@ sn yk_no reference des type overtime controlMode associatedlockpoint associatedlocksate private\n"
        "# 8 30 IED1/CSWI1$CO$Pos 遥控A DoublePoint 30000 DirectControl NULL None NULL\n"
        "</遥控转发信息>\n"
        "<遥调转发信息>\n"
        "@ sn yt_no reference des type factor offset overtime controlMode associatedPoint private\n"
        "# 6 40 IED1/GGIO1$SP$SetMag$f 遥调A FloatValue 1 0 5000 DirectControl 20 NULL\n"
        "</遥调转发信息>\n");
}

void createImportSchema(const QSqlDatabase &db)
{
    PointTableStore pointStore;
    pointStore.setDatabase(db);
    pointStore.createTables();
    MappingStore mappingStore;
    mappingStore.setDatabase(db);
    mappingStore.createTables();
    IedStore iedStore;
    iedStore.setDatabase(db);
    iedStore.createTables();
    PointTableImportConfigStore configStore;
    configStore.setDatabase(db);
    configStore.createTables();
    ProjectStore projectStore;
    projectStore.setDatabase(db);
    projectStore.createTables();
    CHECK(projectStore.ensureProject(QStringLiteral("RCD 导入测试工程")) == 1,
          "创建唯一测试工程记录");
}

struct ImportResult
{
    bool ok = false;
    QString error;
    int saved = 0;
};

ImportResult runWorker(RcdImportWorker &worker)
{
    ImportResult result;
    QObject::connect(&worker, &RcdImportWorker::finished, &worker,
                     [&result](bool ok, const QString &error, int saved) {
        result.ok = ok;
        result.error = error;
        result.saved = saved;
    });
    worker.process();
    return result;
}

void testPreview(const QString &rcdPath)
{
    const RcdPointTablePreview preview = loadRcdPointTablePreview(rcdPath);
    CHECK(preview.isValid(), "RCD 导入前预览解析成功");
    CHECK(preview.yx.hasPoints && preview.yx.minimumPointNo == 3
              && preview.yx.pointCount == 2,
          "RCD 预览统计遥信最小点号与点数");
    CHECK(preview.yc.minimumPointNo == 20 && preview.yk.minimumPointNo == 30
              && preview.yt.minimumPointNo == 40,
          "RCD 预览覆盖遥测、遥控和遥调起始号");
    CHECK(preview.yc.hasPoints && preview.yc.pointCount == 1
              && preview.yk.hasPoints && preview.yk.pointCount == 1
              && preview.yt.hasPoints && preview.yt.pointCount == 1,
          "RCD 四遥摘要均保留存在标记与点数");
    CHECK(preview.pointTable && preview.pointTable->yxPoints.value(0).yxNo == 7
              && preview.pointTable->yxPoints.value(1).yxNo == 3,
          "计算最小点号不改变 RCD 文件内转发顺序");
}

void testPartialPreview(QTemporaryDir &directory)
{
    auto content = validRcdContent();
    content.truncate(content.indexOf(QStringLiteral("<遥测转发信息>")));
    const auto path = writeRcd(directory, QStringLiteral("onlyyx.rcd"), content);
    const auto preview = loadRcdPointTablePreview(path);
    CHECK(preview.isValid() && preview.yx.hasPoints && preview.yx.minimumPointNo == 3
              && preview.yx.pointCount == 2,
          "仅含遥信的 RCD 保留正确摘要");
    for (const auto &summary : {preview.yc, preview.yk, preview.yt})
        CHECK(!summary.hasPoints && summary.minimumPointNo == 0 && summary.pointCount == 0,
              "RCD 缺失点类型的预览摘要保持空状态、零点号和零点数");
}

void testWorkerOffsetAndRollback(QTemporaryDir &directory, const QString &rcdPath,
                                 const QSqlDatabase &db)
{
    const RcdPointTablePreview preview = loadRcdPointTablePreview(rcdPath);
    RcdImportWorker worker(directory.path(), 1, rcdPath, 10, -2, 20, -4,
                           preview.pointTable);
    const ImportResult imported = runWorker(worker);
    CHECK(imported.ok && imported.saved == 5, "RCD 四遥偏移导入成功");

    PointTableStore pointStore;
    pointStore.setDatabase(db);
    const auto points = pointStore.loadRcdPoints(1);
    const auto findPoint = [&points](int type, int pointNo) {
        return std::find_if(points.cbegin(), points.cend(),
                            [type, pointNo](const RcdPointRecord &point) {
            return point.pointType == type && point.pointNo == pointNo;
        });
    };
    const auto firstYx = findPoint(PointType::YX, 17);
    const auto secondYx = findPoint(PointType::YX, 13);
    CHECK(firstYx != points.cend() && secondYx != points.cend(),
          "RCD 遥信点号应用偏移");
    CHECK(findPoint(PointType::YC, 18) != points.cend()
              && findPoint(PointType::YK, 50) != points.cend()
              && findPoint(PointType::YT, 36) != points.cend(),
          "RCD 遥测、遥控和遥调点号应用各自偏移");
    CHECK(firstYx != points.cend() && secondYx != points.cend()
              && firstYx->orderIndex == 1 && secondYx->orderIndex == 2,
          "点号偏移不改变 RCD 文件内的类型稳定顺序");

    PointTableImportConfigStore configStore;
    configStore.setDatabase(db);
    const auto config = configStore.load(1, ProjectManager::FT_RCD);
    CHECK(config.yxOffset == 10 && config.ycOffset == -2
              && config.ykOffset == 20 && config.ytOffset == -4,
          "RCD 四遥偏移按独立文件类型保存");

    QSqlQuery query(db);
    CHECK(query.exec(QStringLiteral(
              "CREATE TRIGGER fail_rcd_offset BEFORE INSERT ON rcd_point "
              "BEGIN SELECT RAISE(FAIL,'test failure'); END")),
          "创建 RCD 写入失败触发器");
    RcdImportWorker failed(directory.path(), 1, rcdPath, 1, 2, 3, 4,
                           preview.pointTable);
    const ImportResult failedResult = runWorker(failed);
    CHECK(!failedResult.ok, "RCD 点写入失败时导入失败");
    CHECK(pointStore.loadRcdPoints(1).size() == 5,
          "RCD 写入失败时保留上次成功点表");
    const auto retainedConfig = configStore.load(1, ProjectManager::FT_RCD);
    CHECK(retainedConfig.yxOffset == 10 && retainedConfig.ytOffset == -4,
          "RCD 写入失败时保留上次成功偏移参数");
    CHECK(query.exec(QStringLiteral("DROP TRIGGER fail_rcd_offset")),
          "删除 RCD 写入失败触发器");

    CHECK(query.exec(QStringLiteral(
              "CREATE TRIGGER fail_rcd_config BEFORE UPDATE ON point_table_import_config "
              "WHEN NEW.file_type=%1 BEGIN SELECT RAISE(FAIL,'test config failure'); END")
                         .arg(ProjectManager::FT_RCD)),
          "创建 RCD 偏移参数写入失败触发器");
    RcdImportWorker configFailed(directory.path(), 1, rcdPath, 11, 12, 13, 14,
                                 preview.pointTable);
    const ImportResult configFailedResult = runWorker(configFailed);
    CHECK(!configFailedResult.ok, "RCD 偏移参数写入失败时导入失败");
    const auto pointsAfterConfigFailure = pointStore.loadRcdPoints(1);
    CHECK(pointsAfterConfigFailure.size() == 5
              && std::any_of(pointsAfterConfigFailure.cbegin(), pointsAfterConfigFailure.cend(),
                             [](const RcdPointRecord &point) {
                                 return point.pointType == PointType::YX
                                     && point.pointNo == 17 && point.orderIndex == 1;
                             }),
          "RCD 偏移参数写入失败时回滚新点表");
    const auto configAfterConfigFailure = configStore.load(1, ProjectManager::FT_RCD);
    CHECK(configAfterConfigFailure.yxOffset == 10
              && configAfterConfigFailure.ytOffset == -4,
          "RCD 偏移参数写入失败时保留上次成功参数");
    CHECK(query.exec(QStringLiteral("DROP TRIGGER fail_rcd_config")),
          "删除 RCD 偏移参数写入失败触发器");

    auto overflowData = std::make_shared<RcdPointTableData>();
    YXInfo overflowPoint{};
    overflowPoint.yxNo = std::numeric_limits<int>::max();
    overflowPoint.des = QStringLiteral("边界点");
    overflowPoint.reference = QStringLiteral("IED1/overflow");
    overflowData->yxPoints.append(overflowPoint);
    RcdImportWorker overflow(directory.path(), 1, QString(), 1, 0, 0, 0, overflowData);
    const ImportResult overflowResult = runWorker(overflow);
    CHECK(!overflowResult.ok && overflowResult.error.contains(QStringLiteral("超出整数范围")),
          "RCD 偏移溢出给出明确错误");
    CHECK(pointStore.loadRcdPoints(1).size() == 5,
          "RCD 偏移溢出不破坏上次成功数据");
}

void testInvalidPreview(QTemporaryDir &directory)
{
    const QString invalidPath = writeRcd(
        directory, QStringLiteral("invalid.rcd"),
        QStringLiteral("<!Entity=RCD>\n<未知区段>\n@ sn value\n# 1 bad\n</未知区段>\n"));
    const auto invalid = loadRcdPointTablePreview(invalidPath);
    CHECK(!invalid.isValid() && !invalid.error.isEmpty(),
          "无有效四遥数据的 RCD 不进入偏移确认");
    const auto missing = loadRcdPointTablePreview(directory.filePath(QStringLiteral("missing.rcd")));
    CHECK(!missing.isValid() && !missing.error.isEmpty(),
          "RCD 文件缺失时返回解析错误");
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QTemporaryDir directory;
    CHECK(directory.isValid(), "创建 RCD 偏移测试目录");
    if (!directory.isValid())
        return 1;

    const QString rcdPath = writeRcd(
        directory, QStringLiteral("offset.rcd"), validRcdContent());
    CHECK(!rcdPath.isEmpty(), "创建 RCD 偏移测试文件");
    testPreview(rcdPath);
    testPartialPreview(directory);
    testInvalidPreview(directory);

    const QString connectionName = QStringLiteral("rcd_offset_test_setup");
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connectionName);
        db.setDatabaseName(directory.filePath(QStringLiteral("project.db")));
        CHECK(db.open(), "打开 RCD 偏移测试数据库");
        if (db.isOpen()) {
            createImportSchema(db);
            testWorkerOffsetAndRollback(directory, rcdPath, db);
            db.close();
        }
    }
    QSqlDatabase::removeDatabase(connectionName);

    if (g_failures > 0) {
        std::printf("RCD import offset test failed: %d error(s).\n", g_failures);
        return 1;
    }
    std::printf("All RCD import offset checks passed.\n");
    return 0;
}
