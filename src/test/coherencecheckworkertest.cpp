#include "validate/coherencecheckworker.h"

#include "core/dbtypes.h"

#include <QCoreApplication>

#include <cstdio>

namespace {

int failures = 0;

#define CHECK(condition, message)                                                    \
    do {                                                                             \
        if (condition)                                                               \
            std::printf("OK:   %s\n", message);                                    \
        else {                                                                       \
            std::printf("FAIL: %s (%s:%d)\n", message, __FILE__, __LINE__);         \
            ++failures;                                                              \
        }                                                                            \
    } while (false)

CoherenceRow completeRow(int rowIndex)
{
    CoherenceRow row;
    row.rowIndex = rowIndex;
    row.rcdPointNo = QStringLiteral("1");
    row.rcdName = QStringLiteral("断路器位置");
    row.type = QStringLiteral("遥信");
    row.rcdRef = QStringLiteral("IED1/LD0$CO$Pos$Oper");
    row.scdRef = row.rcdRef;
    row.masterPointNo = QStringLiteral("1");
    row.masterName = row.rcdName;
    row.ioa = QStringLiteral("24577");
    row.rcdType = PointType::YX;
    row.scdType = PointType::YX;
    row.masterType = PointType::YX;
    return row;
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);

    QVector<CoherenceRow> rows;
    rows.append(completeRow(0));

    CoherenceRow noScd = completeRow(1);
    noScd.scdRef.clear();
    noScd.scdType = 0;
    rows.append(noScd);

    CoherenceRow noMaster = completeRow(2);
    noMaster.masterPointNo.clear();
    noMaster.masterName.clear();
    noMaster.ioa.clear();
    noMaster.masterType = 0;
    rows.append(noMaster);

    CoherenceRow synthetic = completeRow(3);
    synthetic.rcdName = QStringLiteral("合成遥信");
    synthetic.masterName = synthetic.rcdName;
    synthetic.rcdRef = QStringLiteral("DST001");
    synthetic.scdRef.clear();
    synthetic.scdType = 0;
    rows.append(synthetic);

    CoherenceRow typeMismatch = completeRow(4);
    typeMismatch.masterType = PointType::YC;
    rows.append(typeMismatch);

    CoherenceRow manual = completeRow(5);
    manual.manualConfirmed = true;
    rows.append(manual);

    QVector<CoherenceRowResult> results;
    CoherenceCheckWorker worker(rows, CoherenceCheckScope::RcdToScdToMaster);
    QObject::connect(&worker, &CoherenceCheckWorker::finished,
                     [&results](const QVector<CoherenceRowResult> &value) {
        results = value;
    });
    worker.process();

    CHECK(results.size() == rows.size(), "每个RCD核心行均返回校验结果");
    CHECK(results.value(0).role == QStringLiteral("pass"), "完整遥信三段链通过");
    CHECK(results.value(1).role == QStringLiteral("suspect")
              && results.value(1).reason.contains(QStringLiteral("无SCD")),
          "缺SCD关联失败");
    CHECK(results.value(2).role == QStringLiteral("suspect")
              && results.value(2).reason.contains(QStringLiteral("无主站")),
          "缺主站关联失败");
    CHECK(results.value(3).role == QStringLiteral("synthetic"),
          "有主站关联的RCD合成点允许无SCD实体");
    CHECK(results.value(4).role == QStringLiteral("suspect")
              && results.value(4).reason.contains(QStringLiteral("类型不一致")),
          "RCD与主站类型不一致失败");
    CHECK(results.value(5).role == QStringLiteral("manual"), "人工确认优先");

    QVector<CoherenceRow> twoSourceRows;
    CoherenceRow twoSource = completeRow(0);
    twoSource.masterPointNo.clear();
    twoSource.masterName.clear();
    twoSource.ioa.clear();
    twoSource.masterType = PointType::YC; // 双源模式必须忽略残留的主站侧字段。
    twoSourceRows.append(twoSource);

    QVector<CoherenceRowResult> twoSourceResults;
    CoherenceCheckWorker twoSourceWorker(twoSourceRows, CoherenceCheckScope::RcdToScd);
    QObject::connect(&twoSourceWorker, &CoherenceCheckWorker::finished,
                     [&twoSourceResults](const QVector<CoherenceRowResult> &value) {
        twoSourceResults = value;
    });
    twoSourceWorker.process();

    CHECK(twoSourceResults.value(0).role == QStringLiteral("pass"),
          "未导入主站点表时完整RCD到SCD链通过");
    CHECK(twoSourceResults.value(0).statusText.contains(QStringLiteral("仅RCD→SCD")),
          "双源校验结果明确显示当前校验范围");
    CHECK(!twoSourceResults.value(0).reason.contains(QStringLiteral("主站")),
          "双源校验不产生主站缺失或类型错误");

    std::printf("\n%s (%d 项失败)\n",
                failures == 0 ? "ALL PASS" : "HAS FAILURES", failures);
    return failures == 0 ? 0 : 1;
}
