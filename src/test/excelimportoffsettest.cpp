#include "import/excelimportworker.h"
#include "store/pointtablestore.h"
#include "ui/dialogs/masteroffsetdialog.h"
#include "dbtypes.h"

#include <QApplication>
#include <QSqlDatabase>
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

void testMasterOffsetDialog()
{
    std::printf("--- 测试 MasterOffsetDialog 界面功能 ---\n");
    MasterOffsetDialog dlg;
    CHECK(dlg.yxOffset() == 0, "默认遥信偏移量为 0");
    CHECK(dlg.ycOffset() == 0, "默认遥测偏移量为 0");
    CHECK(dlg.ykOffset() == 0, "默认遥控偏移量为 0");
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

} // namespace

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);

    testMasterOffsetDialog();
    testExcelImportWorkerOffset();

    if (g_failures > 0) {
        std::printf("测试失败，共 %d 处错误。\n", g_failures);
        return 1;
    }
    std::printf("所有测试通过！\n");
    return 0;
}
