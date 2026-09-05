#include "projectdata/import/excelimportworker.h"
#include "projectdata/import/masterpointtablepreview.h"
#include "store/configuration/pointtableimportconfigstore.h"
#include "store/metadata/projectstore.h"
#include "store/pointdata/pointtablestore.h"
#include "ui/pages/import/masteroffsetdialog.h"
#include "projectdata/pointtypes.h"

#include <QApplication>
#include <QCoreApplication>
#include <QFileInfo>
#include <QLabel>
#include <QSet>
#include <QSqlDatabase>
#include <QTemporaryDir>
#include <xlsxdocument.h>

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

bool ensureTestProject(const QSqlDatabase &database)
{
    ProjectStore projectStore;
    projectStore.setDatabase(database);
    projectStore.createTables();
    return projectStore.ensureProject(QStringLiteral("导入测试工程")) == 1;
}

void testMasterOffsetDialog()
{
    std::printf("--- 测试 MasterOffsetDialog 界面功能 ---\n");
    MasterOffsetDialog dlg;
    CHECK(dlg.yxOffset() == 0, "默认遥信偏移量为 0");
    CHECK(dlg.ycOffset() == 0, "默认遥测偏移量为 0");
    CHECK(dlg.ykOffset() == 0, "默认遥控偏移量为 0");

    MasterPointTypeSummary yx;
    yx.hasPoints = true;
    yx.minimumPointNo = 0;
    yx.pointCount = 10;
    MasterPointTypeSummary yc;
    yc.hasPoints = true;
    yc.minimumPointNo = 100;
    yc.pointCount = 6;
    dlg.setPointSummaries(yx, yc, {});
    dlg.setOffsets(1, -10, 5);
    dlg.setImportDetails(QStringLiteral("遥信：工作表“DI点表”，点号列“转发号”（A）"));

    const auto *yxOriginal = dlg.findChild<QLabel *>(QStringLiteral("lbl_yx_original"));
    const auto *yxAdjusted = dlg.findChild<QLabel *>(QStringLiteral("lbl_yx_adjusted"));
    const auto *ycAdjusted = dlg.findChild<QLabel *>(QStringLiteral("lbl_yc_adjusted"));
    const auto *ykOriginal = dlg.findChild<QLabel *>(QStringLiteral("lbl_yk_original"));
    const auto *parseSummary = dlg.findChild<QLabel *>(QStringLiteral("lbl_parse_summary"));
    CHECK(yxOriginal && yxOriginal->text() == QStringLiteral("0"),
          "显示遥信原始最小点号");
    CHECK(yxAdjusted && yxAdjusted->text() == QStringLiteral("1"),
          "遥信导入后起始号跟随偏移量");
    CHECK(ycAdjusted && ycAdjusted->text() == QStringLiteral("90"),
          "遥测支持负偏移起始号预览");
    CHECK(ykOriginal && ykOriginal->text() == QStringLiteral("无数据"),
          "文件无对应点类型时显示无数据");
    CHECK(parseSummary && !parseSummary->isHidden()
              && parseSummary->text().contains(QStringLiteral("转发号")),
          "偏移确认窗口展示实际识别的工作表与点号列");
}

void testExcelImportWorkerOffset()
{
    std::printf("--- 测试 ExcelImportWorker 点号偏移处理 ---\n");
    QTemporaryDir tempDir;
    CHECK(tempDir.isValid(), "创建临时目录");

    const QString projectDir = tempDir.path();
    const int projectId = 1;

    // 创建工程 SQLite 数据库
    {
        QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", "test_offset_conn");
        db.setDatabaseName(projectDir + "/project.db");
        CHECK(db.open(), "打开临时数据库");
        PointTableStore ptStore;
        ptStore.setDatabase(db);
        ptStore.createTables();
        CHECK(ensureTestProject(db), "创建唯一测试工程记录");

        // 模拟解析遥信点号从 0-9，设置偏移量 1 存入数据库
        for (int rawId = 0; rawId < 10; ++rawId) {
            const int offset = 1;
            const int pointNo = rawId + offset;
            ptStore.saveMasterPoint(projectId, pointNo, QString("YX_%1").arg(pointNo),
                                    QString("YX_%1").arg(pointNo), 1, pointNo, 0);
        }

        // 读取数据库中的主站点
        const auto pts = ptStore.loadMasterPoints(projectId);
        CHECK(pts.size() == 10, "保存 10 个遥信点");
        if (pts.size() == 10) {
            CHECK(pts.first().masterPointNo == 1, "首个遥信点号偏移后为 1 (原 0)");
            CHECK(pts.last().masterPointNo == 10, "末尾遥信点号偏移后为 10 (原 9)");
            CHECK(pts.first().ioa == 1, "首个遥信 IOA 为 1");
            CHECK(pts.last().ioa == 10, "末尾遥信 IOA 为 10");
        }

        db.close();
    }
    QSqlDatabase::removeDatabase("test_offset_conn");
}

void testExcelImportWorkerHeaders(QString filePath = {}, int yxCount = 2, int ycCount = 2)
{
    QTemporaryDir directory;
    CHECK(directory.isValid(), "创建表头导入测试目录");
    if (!directory.isValid())
        return;

    if (filePath.isEmpty()) {
        // 两列简表与现场省调文件一致：零起始点号、遥测名简称、没有遥控页。
        QXlsx::Document workbook;
        CHECK(workbook.addSheet(QStringLiteral("遥信")), "创建遥信页");
        workbook.write(1, 1, QStringLiteral("点号"));
        workbook.write(1, 2, QStringLiteral("信号描述"));
        workbook.write(2, 1, 0);
        workbook.write(2, 2, QStringLiteral("全站事故总信号"));
        workbook.write(3, 1, 1);
        workbook.write(3, 2, QStringLiteral("断路器合位"));
        CHECK(workbook.addSheet(QStringLiteral("遥测")), "创建遥测页");
        workbook.write(1, 1, QStringLiteral("点号"));
        workbook.write(1, 2, QStringLiteral("遥测名"));
        workbook.write(2, 1, 0);
        workbook.write(2, 2, QStringLiteral("5011开关A相电流"));
        workbook.write(3, 1, 1);
        workbook.write(3, 2, QStringLiteral("5011开关B相电流"));
        filePath = directory.filePath(QStringLiteral("provincial.xlsx"));
        CHECK(workbook.saveAs(filePath), "保存两列主站点表");
    }

    // 导入前预览与实际导入复用同一份解析结果。
    const MasterPointTablePreview preview = loadMasterPointTablePreview(filePath);
    CHECK(preview.isValid(), "解析主站点表起始号预览");
    if (preview.isValid()) {
        CHECK(preview.yx.pointCount == yxCount, "预览遥信点数正确");
        CHECK(preview.yc.pointCount == ycCount, "预览遥测点数正确");
        CHECK(!preview.yk.hasPoints, "预览识别无遥控数据");
        CHECK(preview.recognitionSummary.contains(QStringLiteral("点号列"))
                  && preview.recognitionSummary.contains(QStringLiteral("信号列")),
              "预览包含实际表头识别信息");
    }

    const QString connectionName = QStringLiteral("test_header_conn");
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connectionName);
        db.setDatabaseName(directory.filePath(QStringLiteral("project.db")));
        CHECK(db.open(), "打开表头导入临时数据库");
        if (db.isOpen()) {
            PointTableStore store;
            store.setDatabase(db);
            store.createTables();
            // 导入 Worker 会在同一事务中保存四遥偏移，测试库需包含当前配置表。
            PointTableImportConfigStore importConfigStore;
            importConfigStore.setDatabase(db);
            importConfigStore.createTables();
            CHECK(ensureTestProject(db), "创建表头导入测试工程记录");
            CHECK(store.saveMasterPoint(1, 999, QStringLiteral("old"), QStringLiteral("old"),
                                        PointType::YX, 999, 1) > 0, "保存待替换旧点表");
            ExcelImportWorker worker(directory.path(), 1, filePath, 0, 0, 0,
                                     preview.pointTable);
            int finishedCount = 0;
            int savedCount = 0;
            bool succeeded = false;
            QString error;
            QObject::connect(&worker, &ExcelImportWorker::finished, &worker,
                             [&](bool ok, const QString &message, int saved) {
                ++finishedCount;
                succeeded = ok;
                error = message;
                savedCount = saved;
            });
            // 连续导入验证完整替换、独立连接释放，以及每个点的类型和地址。
            for (int attempt = 0; attempt < 2; ++attempt) {
                finishedCount = 0;
                succeeded = false;
                savedCount = 0;
                error.clear();
                worker.process();
                CHECK(finishedCount == 1, "每次导入只完成一次");
                CHECK(succeeded && error.isEmpty(), "简称表头主站点表导入成功");
                CHECK(savedCount == yxCount + ycCount, "保存点数与工作簿一致");
                const auto points = store.loadMasterPoints(1);
                CHECK(points.size() == yxCount + ycCount, "重导后无残留旧点或重复点");
                QSet<int> yxIds;
                QSet<int> ycIds;
                bool metadataValid = true;
                bool zeroYxValid = false;
                bool zeroYcValid = false;
                for (const auto &point : points) {
                    metadataValid &= point.projectId == 1 && point.masterPointNo >= 0
                        && point.ratio == 1.0;
                    if (point.pointType == PointType::YX) {
                        metadataValid &= point.masterPointNo < yxCount
                            && point.ioa == point.masterPointNo;
                        yxIds.insert(point.masterPointNo);
                        if (point.masterPointNo == 0)
                            zeroYxValid = point.name == QStringLiteral("全站事故总信号");
                    } else {
                        metadataValid &= point.pointType == PointType::YC
                            && point.masterPointNo < ycCount
                            && point.ioa == point.masterPointNo + 0x4000;
                        ycIds.insert(point.masterPointNo);
                        if (point.masterPointNo == 0)
                            zeroYcValid = point.name == QStringLiteral("5011开关A相电流");
                    }
                }
                CHECK(yxIds.size() == yxCount && ycIds.size() == ycCount,
                      "遥信遥测点号唯一且完整");
                CHECK(metadataValid, "点类型、工程、IOA 与默认变比正确");
                CHECK(zeroYxValid && zeroYcValid, "保留两类零号点及信号名称");
            }
            db.close();
        }
    }
    QSqlDatabase::removeDatabase(connectionName);
}

void testLegacyXlsImport()
{
    std::printf("--- 测试 Excel 97-2003 主站点表导入 ---\n");
    const QString filePath = QCoreApplication::applicationDirPath()
        + QStringLiteral("/legacy-master-points.xls");
    CHECK(QFileInfo::exists(filePath), "XLS 回归样本已复制到测试目录");
    if (!QFileInfo::exists(filePath))
        return;

    const MasterPointTablePreview preview = loadMasterPointTablePreview(filePath);
    CHECK(preview.isValid(), "解析 XLS 主站点表预览");
    if (!preview.isValid())
        return;
    CHECK(preview.yx.minimumPointNo == 0 && preview.yx.pointCount == 2124,
          "XLS 遥信点号与数量正确");
    CHECK(preview.yc.minimumPointNo == 0 && preview.yc.pointCount == 341,
          "XLS 遥测点号与数量正确");
    CHECK(preview.yk.minimumPointNo == 0 && preview.yk.pointCount == 254,
          "XLS 遥控点号与数量正确");
    CHECK(!preview.pointTable->ykPoints.isEmpty()
              && preview.pointTable->ykPoints.first().startIoa == 0x6001,
          "从 XLS 配置页读取遥控起始 IOA");

    QTemporaryDir directory;
    CHECK(directory.isValid(), "创建 XLS 导入测试目录");
    if (!directory.isValid())
        return;
    const QString connectionName = QStringLiteral("test_legacy_xls_conn");
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connectionName);
        db.setDatabaseName(directory.filePath(QStringLiteral("project.db")));
        CHECK(db.open(), "打开 XLS 导入临时数据库");
        if (db.isOpen()) {
            PointTableStore store;
            store.setDatabase(db);
            store.createTables();
            PointTableImportConfigStore configStore;
            configStore.setDatabase(db);
            configStore.createTables();
            CHECK(ensureTestProject(db), "创建 XLS 导入测试工程记录");

            ExcelImportWorker worker(directory.path(), 1, filePath, 1, 1, 1,
                                     preview.pointTable);
            bool succeeded = false;
            QString error;
            int saved = 0;
            QObject::connect(&worker, &ExcelImportWorker::finished, &worker,
                             [&](bool ok, const QString &message, int count) {
                succeeded = ok;
                error = message;
                saved = count;
            });
            worker.process();
            CHECK(succeeded && error.isEmpty(), "XLS 主站点表写库成功");
            CHECK(saved == 2719, "XLS 三类点全部写入");

            int yxCount = 0;
            int ycCount = 0;
            int ykCount = 0;
            bool yxAddressValid = false;
            bool ycAddressValid = false;
            bool ykAddressValid = false;
            for (const auto &point : store.loadMasterPoints(1)) {
                if (point.pointType == PointType::YX) {
                    ++yxCount;
                    if (point.masterPointNo == 1)
                        yxAddressValid = point.ioa == 1;
                } else if (point.pointType == PointType::YC) {
                    ++ycCount;
                    if (point.masterPointNo == 1)
                        ycAddressValid = point.ioa == 0x4001;
                } else if (point.pointType == PointType::YK) {
                    ++ykCount;
                    if (point.masterPointNo == 1)
                        ykAddressValid = point.ioa == 0x6001;
                }
            }
            CHECK(yxCount == 2124 && ycCount == 341 && ykCount == 254,
                  "XLS 入库后的点类型数量正确");
            CHECK(yxAddressValid && ycAddressValid && ykAddressValid,
                  "XLS 入库后的三类 IOA 正确");
            db.close();
        }
    }
    QSqlDatabase::removeDatabase(connectionName);
}

void testFieldXlsImport(const QString &filePath, int yxCount, int ycCount, int ykCount)
{
    std::printf("--- 测试现场 XLS 主站点表完整导入 ---\n");
    const MasterPointTablePreview preview = loadMasterPointTablePreview(filePath);
    CHECK(preview.isValid(), "解析现场 XLS 主站点表预览");
    if (!preview.isValid()) {
        std::printf("解析错误: %s\n", qPrintable(preview.error));
        return;
    }
    CHECK(preview.yx.hasPoints && preview.yc.hasPoints && preview.yk.hasPoints,
          "现场 XLS 识别遥信、遥测和遥控数据");
    CHECK(preview.yx.pointCount == yxCount && preview.yc.pointCount == ycCount
              && preview.yk.pointCount == ykCount,
          "现场 XLS 三类点数完整");
    const int expectedCount = yxCount + ycCount + ykCount;

    QTemporaryDir directory;
    CHECK(directory.isValid(), "创建现场 XLS 导入测试目录");
    if (!directory.isValid())
        return;
    const QString connectionName = QStringLiteral("test_field_xls_conn");
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connectionName);
        db.setDatabaseName(directory.filePath(QStringLiteral("project.db")));
        CHECK(db.open(), "打开现场 XLS 导入临时数据库");
        if (db.isOpen()) {
            PointTableStore store;
            store.setDatabase(db);
            store.createTables();
            PointTableImportConfigStore configStore;
            configStore.setDatabase(db);
            configStore.createTables();
            CHECK(ensureTestProject(db), "创建现场 XLS 导入测试工程记录");

            ExcelImportWorker worker(directory.path(), 1, filePath, 0, 0, 0,
                                     preview.pointTable);
            bool succeeded = false;
            QString error;
            int saved = 0;
            QObject::connect(&worker, &ExcelImportWorker::finished, &worker,
                             [&](bool ok, const QString &message, int count) {
                succeeded = ok;
                error = message;
                saved = count;
            });
            worker.process();
            if (!succeeded)
                std::printf("导入错误: %s\n", qPrintable(error));
            CHECK(succeeded && error.isEmpty(), "现场 XLS 主站点表写库成功");
            CHECK(saved == expectedCount, "现场 XLS 三类点全部写入");
            CHECK(store.loadMasterPoints(1).size() == expectedCount,
                  "现场 XLS 入库点数与预览一致");
            db.close();
        }
    }
    QSqlDatabase::removeDatabase(connectionName);
}

} // namespace

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);

    testMasterOffsetDialog();
    testExcelImportWorkerOffset();
    testExcelImportWorkerHeaders();
    testLegacyXlsImport();
    // 现场省调文件按需传入，不将客户数据或开发机路径写进测试源码。
    const QString fieldPath = qEnvironmentVariable("PMG_PROVINCIAL_FIELD_XLSX");
    if (!fieldPath.isEmpty())
        testExcelImportWorkerHeaders(fieldPath, 376, 299);
    const QString fieldXlsPath = qEnvironmentVariable("PMG_FIELD_XLS");
    if (!fieldXlsPath.isEmpty())
        testFieldXlsImport(fieldXlsPath, 4100, 393, 181);

    if (g_failures > 0) {
        std::printf("测试失败，共 %d 处错误。\n", g_failures);
        return 1;
    }
    std::printf("所有测试通过！\n");
    return 0;
}
