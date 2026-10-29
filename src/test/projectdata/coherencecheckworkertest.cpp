#include "projectdata/validate/coherencecheckworker.h"

#include "projectdata/pointtypes.h"

#include <QCoreApplication>
#include <QtConcurrent/QtConcurrentRun>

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
    row.mappingId = rowIndex + 100;
    row.rcdPointNo = QStringLiteral("1");
    row.rcdName = QStringLiteral("断路器位置");
    row.type = QStringLiteral("遥信");
    row.rcdRef = QStringLiteral("IED1LD0/GGIO1$ST$Pos$stVal");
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
    synthetic.mergedReferences = QStringList{completeRow(0).rcdRef};
    rows.append(synthetic);

    CoherenceRow typeMismatch = completeRow(4);
    typeMismatch.masterType = PointType::YC;
    rows.append(typeMismatch);

    CoherenceRow manual = completeRow(5);
    manual.manualConfirmed = true;
    rows.append(manual);

    // 特殊点、歧义和类型边界；所有测试使用同一完整SCD快照。
    CoherenceRow noChildren = synthetic;
    noChildren.rowIndex = 6;
    noChildren.mergedReferences.clear();
    rows.append(noChildren);
    CoherenceRow missingChild = synthetic;
    missingChild.rowIndex = 7;
    missingChild.mergedReferences.append("MISSINGLD0/GGIO1$ST$Pos$stVal");
    rows.append(missingChild);
    CoherenceRow gateway = completeRow(8);
    gateway.rcdRef = "Gate.LD0.IED1.netAErr";
    gateway.scdRef.clear();
    gateway.scdType = 0;
    rows.append(gateway);
    CoherenceRow missingGateway = gateway;
    missingGateway.rowIndex = 9;
    missingGateway.rcdRef = "Gate.LD0.MISSING.netBErr";
    rows.append(missingGateway);
    CoherenceRow misleadingName = completeRow(10);
    misleadingName.rcdName = misleadingName.masterName = "合成名称不是免检依据";
    misleadingName.rcdRef = "IED1LD0/GGIO1$ST$Absent$stVal";
    misleadingName.scdRef.clear();
    rows.append(misleadingName);
    CoherenceRow partial = completeRow(11);
    partial.rcdRef = "IED1LD0/GGIO1$ST$Pos";
    rows.append(partial);
    CoherenceRow ambiguous = completeRow(12);
    ambiguous.rcdRef = "IED1MEAS/MMXU1$MX$A$phsA";
    ambiguous.rcdType = ambiguous.scdType = ambiguous.masterType = PointType::YC;
    ambiguous.scdRef = "IED1MEAS/MMXU1$MX$A$phsA$cVal$mag$f";
    rows.append(ambiguous);
    CoherenceRow analogChild = synthetic;
    analogChild.rowIndex = 13;
    analogChild.mergedReferences = QStringList{ambiguous.scdRef};
    rows.append(analogChild);
    CoherenceRow wrongFc = completeRow(14);
    wrongFc.rcdRef = wrongFc.scdRef = ambiguous.scdRef;
    rows.append(wrongFc);
    CoherenceRow unknown = gateway;
    unknown.rowIndex = 15;
    unknown.rcdRef = "Gate.LD0.IED1.other";
    rows.append(unknown);
    CoherenceRow staleMapping = completeRow(16);
    staleMapping.scdRef = ambiguous.scdRef;
    rows.append(staleMapping);
    CoherenceRow identifier = gateway;
    identifier.rowIndex = 17;
    identifier.rcdRef = "Gate.LD0.IED1.netErr";
    identifier.rcdName = "IED1-8";
    identifier.masterName = "1号主变测控微机装置通讯异常";
    rows.append(identifier);
    CoherenceRow unrelatedName = identifier;
    unrelatedName.rowIndex = 18;
    unrelatedName.rcdName = "IED2-987";
    unrelatedName.masterName = "主变测控装置通讯异常";
    rows.append(unrelatedName);
    CoherenceRow identifierNoMaster = identifier;
    identifierNoMaster.rowIndex = 19;
    identifierNoMaster.masterName.clear();
    identifierNoMaster.masterPointNo.clear();
    rows.append(identifierNoMaster);
    CoherenceRow identifierNoIed = identifier;
    identifierNoIed.rowIndex = 20;
    identifierNoIed.rcdRef = "Gate.LD0.MISSING.netErr";
    identifierNoIed.rcdName = "MISSING-8";
    rows.append(identifierNoIed);

    const QVector<RefMatcher::Entry> entries{
        {completeRow(0).rcdRef, "ST", "IED1", "LD0", 1},
        {ambiguous.scdRef, "MX", "IED1", "MEAS", 2},
        {"IED1MEAS/MMXU1$MX$A$phsA$cVal$ang$f", "MX", "IED1", "MEAS", 3}};
    const QSet<QString> iedNames{"IED1"};

    QVector<CoherenceRowResult> results;
    CoherenceSnapshot snapshot;
    snapshot.coherenceRows = rows;
    snapshot.coherenceScope = CoherenceCheckScope::RcdToScdToMaster;
    snapshot.scdEntries = entries;
    snapshot.iedNames = iedNames;
    CoherenceCheckWorker worker(snapshot);
    rows[0].rcdRef.clear(); // Worker 必须持有创建时的不可变副本。
    QObject::connect(&worker, &CoherenceCheckWorker::finished,
                     [&results](const QVector<CoherenceRowResult> &value) {
        results = value;
    });
    worker.process();

    CHECK(results.size() == rows.size(), "每个RCD核心行均返回校验结果");
    CHECK(results.value(0).role == QStringLiteral("pass"), "校验批次不受源数据后续修改影响");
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
    CHECK(results.value(6).role == "suspect" && results.value(6).reason.contains("无已解析子信号"),
          "无子信号合成点不得通过");
    CHECK(results.value(7).role == "suspect" && results.value(7).reason.contains("MISSING"),
          "任一子信号缺失必须报告具体引用");
    CHECK(results.value(8).role == "gateway", "已知监视IED的网关告警单独分类");
    CHECK(results.value(9).role == "suspect", "不存在的网关监视IED失败");
    CHECK(results.value(10).role == "suspect", "点名含合成不能绕过引用校验");
    CHECK(results.value(11).role == "pass" && results.value(11).statusText.contains("唯一状态值"),
          "对象引用唯一状态值通过并说明匹配方式");
    CHECK(results.value(12).role == "suspect" && results.value(12).reason.contains("歧义"),
          "多候选引用不能判通过");
    CHECK(results.value(13).role == "synthetic", "遥信合成公式允许使用有效遥测子信号");
    CHECK(results.value(14).role == "suspect" && results.value(14).reason.contains("FC"),
          "引用匹配成功也必须校验FC");
    CHECK(results.value(15).role == "suspect", "未知网关引用不得免检");
    CHECK(results.value(16).role == "suspect" && results.value(16).reason.contains("引用不匹配"),
          "旧映射指向其他叶子必须失败");
    CHECK(results.value(17).role == "gateway" && results.value(17).reason.contains("未校验主站名称"),
          "网关设备标识不与主站中文描述比较，说明名称未校验");
    CHECK(results.value(18).role == CoherenceRowResult::Status::Different && results.value(18).reason.contains("名称不匹配"),
          "与目标IED不一致的标识不得跳过名称校验");
    CHECK(results.value(19).role == "suspect" && results.value(19).reason.contains("无主站"),
          "网关设备标识不能掩盖缺少主站关联");
    CHECK(results.value(20).role == "suspect" && results.value(20).reason.contains("MISSING"),
          "网关设备标识不能掩盖目标IED不存在");

    // 数据库旧记录可能遗漏 da_name，但完整 stVal Reference 本身已经明确到值叶子。
    CoherenceRow persistedLeaf = completeRow(17);
    persistedLeaf.rcdRef = QStringLiteral("ZY1002PROT/sysGGIO1$ST$Ind1$stVal");
    persistedLeaf.scdRef = persistedLeaf.rcdRef;
    const QVector<RefMatcher::Entry> persistedEntries{
        {persistedLeaf.rcdRef, "ST", "ZY1002PROT", "", 4, false}};
    QVector<CoherenceRowResult> persistedResults;
    CoherenceCheckWorker persistedWorker({persistedLeaf},
        CoherenceCheckScope::RcdToScdToMaster, persistedEntries, {"ZY1002PROT"});
    QObject::connect(&persistedWorker, &CoherenceCheckWorker::finished,
                     [&](const auto &value) { persistedResults = value; });
    persistedWorker.process();
    CHECK(persistedResults.value(0).role == "pass"
              && !persistedResults.value(0).reason.contains("部分"),
          "一致性页面接受缺少da_name元数据的完整stVal引用");

    QVector<CoherenceRow> twoSourceRows;
    CoherenceRow twoSource = completeRow(0);
    twoSource.masterPointNo.clear();
    twoSource.masterName.clear();
    twoSource.ioa.clear();
    twoSource.masterType = PointType::YC; // 双源模式必须忽略残留的主站侧字段。
    twoSourceRows.append(twoSource);

    QVector<CoherenceRowResult> twoSourceResults;
    CoherenceCheckWorker twoSourceWorker(twoSourceRows, CoherenceCheckScope::RcdToScd, entries, iedNames);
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

    CHECK(twoSourceResults.value(0).mappingId == twoSource.mappingId,
          "结果保留稳定映射ID，不依赖页面排序");
    auto brokenFormula = twoSource;
    brokenFormula.rcdRef = "DST1";
    brokenFormula.mergedReferences = QStringList{twoSource.rcdRef};
    brokenFormula.mergedErrors = QStringList{"公式包含未知参与量 OP404"};
    CoherenceCheckWorker brokenWorker({brokenFormula}, CoherenceCheckScope::RcdToScd, entries, iedNames);
    QVector<CoherenceRowResult> brokenResults;
    QObject::connect(&brokenWorker, &CoherenceCheckWorker::finished,
                     [&](const auto &value) { brokenResults = value; });
    brokenWorker.process();
    CHECK(brokenResults.value(0).role == "suspect" && brokenResults.value(0).reason.contains("OP404"),
          "数据库公式错误不能被可匹配的部分子信号掩盖");

    QVector<QFuture<QString>> concurrent;
    for (int i = 0; i < 8; ++i) concurrent.append(QtConcurrent::run([twoSource, entries, iedNames] {
        CoherenceCheckWorker check({twoSource}, CoherenceCheckScope::RcdToScd, entries, iedNames);
        QString role;
        QObject::connect(&check, &CoherenceCheckWorker::finished,
                         [&](const auto &value) { role = coherenceStatusName(value.value(0).role); });
        check.process();
        return role;
    }));
    for (auto &future : concurrent)
        CHECK(future.result() == "pass", "新旧批次并发时词典只读且结论稳定");

    std::printf("\n%s (%d 项失败)\n",
                failures == 0 ? "ALL PASS" : "HAS FAILURES", failures);
    return failures == 0 ? 0 : 1;
}
