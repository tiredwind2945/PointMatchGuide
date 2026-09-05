// 门槛/世代策略与实际Excel读写的回归测试，不启动产品程序。
#include "projectdata/validate/validationstate.h"
#include "projectdata/validate/pointtablevalidator.h"
#include "report/excelreportwriter.h"
#include "xlsxdocument.h"
#include <QApplication>
#include <QTemporaryDir>
#include <QFile>
#include <QTableWidget>
#include <algorithm>
#include <memory>
#include <cstdio>

namespace {
int failures = 0;
void check(bool condition, const char *message) {
    std::printf("%s: %s\n", condition ? "PASS" : "FAIL", message);
    if (!condition) ++failures;
}
void checkState()
{
    ValidationSession session;
    const auto old = session.ticket("projectA");
    check(session.accepts(old, "projectA"), "accept current batch");
    check(!session.accepts(old, "projectB"), "reject other project");
    session.invalidate();
    check(!session.accepts(old, "projectA"), "reject stale batch after reimport");
    check(session.accepts(session.ticket("projectB"), "projectB"), "new batch remains usable");
    ValidationGateInput input;
    check(!validationGateText(input).contains("下一步"), "empty scope not green");
    input.requiredCategories = {"SCD", "RCD"};
    input.completedCategories = {"SCD"};
    check(validationGateText(input).contains("未完成"), "partial file batch not green");
    input.completedCategories.insert("RCD");
    input.coherenceRequired = true;
    check(validationGateText(input).contains("未完成"), "missing coherence not green");
    input.coherenceComplete = true;
    check(validationGateText(input).startsWith("✅"), "all required checks green");
    input.running = true;
    check(validationGateText(input).contains("校验中"), "active batch not green");
    input.running = false;
    input.errors = 1;
    check(validationGateText(input).startsWith("❌"), "errors prevent green");
    input.errors = 0; input.warnings = 1;
    check(validationGateText(input).startsWith("⚠"), "warnings require confirmation");
}
void checkExportAndMaster()
{
    QTemporaryDir dir;
    QTableWidget table(3, 4);
    table.setHorizontalHeaderLabels({"点号", "主站点号", "主站名称", "结果"});
    for (int row = 0; row < 3; ++row) for (int col = 0; col < 4; ++col)
        table.setItem(row, col, std::make_unique<QTableWidgetItem>(QString("%1-%2").arg(row).arg(col)).release());
    table.hideColumn(1); table.hideColumn(2); table.hideRow(0);
    QVariantMap stats;
    stats["totalError"] = 1;
    stats["cats"] = QVariantMap{{"Mapping", QVariantMap{{"Error", 1}}}};
    for (bool coherence : {false, true}) {
        const QString path = dir.filePath(coherence ? "coherence.xlsx" : "files.xlsx");
        const bool saved = coherence ? ExcelReportWriter::exportCoherenceReport(path, &table, stats)
                                     : ExcelReportWriter::exportValidationReport(path, &table, stats);
        check(saved, "report saved");
        QXlsx::Document doc(path);
        check(doc.load() && doc.selectSheet("校验数据"), "report readable");
        check(doc.read(1, 2).toString() == "结果" && doc.read(2, 2).toString() == "1-3",
              "visible headers and values align, hidden rows compact");
        check(doc.read(3, 1).toString() == "2-0" && !doc.read(4, 1).isValid(), "no blank exported rows");
        if (!coherence) {
            doc.selectSheet("统计汇总");
            bool mapping = false;
            for (int row = 1; row < 20; ++row)
                if (doc.read(row, 1).toString() == "Mapping"
                    && doc.read(row, 2).toString() == "1 (100.0%)"
                    && doc.read(row, 5).toInt() == 1) mapping = true;
            check(mapping, "Mapping errors included in category totals");
        }
        const QString bad = dir.filePath("missing/report.xlsx");
        check(!(coherence ? ExcelReportWriter::exportCoherenceReport(bad, &table, {})
                          : ExcelReportWriter::exportValidationReport(bad, &table, {})), "save failure propagated");
    }
    const QString corrupt = dir.filePath("corrupt.xlsx");
    QFile file(corrupt); file.open(QIODevice::WriteOnly); file.write("not an xlsx file"); file.close();
    ValidateResult invalid;
    PointTableValidator(corrupt).validate(invalid);
    check(invalid.errorCount > 0, "xlsx parse failure is an Error");
    const QString raw = dir.filePath("master.xlsx");
    QXlsx::Document doc;
    for (const QString &sheet : {QStringLiteral("遥信"), QStringLiteral("遥测"), QStringLiteral("遥控")}) {
        doc.addSheet(sheet); doc.selectSheet(sheet);
        doc.write(1, 1, "点号"); doc.write(1, 2, "信号名称");
        doc.write(2, 1, 0); doc.write(2, 2, "测试信号");
        if (sheet == "遥控") {
            doc.write(3, 1, 0); doc.write(3, 2, "重复遥控");
            doc.write(4, 1, 2);
        }
    }
    check(doc.saveAs(raw), "create zero-based master fixture");
    ValidateResult result;
    PointTableValidator(raw).validate(result);
    const bool foundYkDuplicate = std::any_of(
        result.items.cbegin(), result.items.cend(), [](const ValidateItem &item) {
            return item.code == QStringLiteral("PT004")
                && item.title.contains(QStringLiteral("遥控"));
        });
    const bool foundSkippedYk = std::any_of(
        result.items.cbegin(), result.items.cend(), [](const ValidateItem &item) {
            return item.code == QStringLiteral("PT008")
                && item.title.contains(QStringLiteral("遥控"));
        });
    check(result.errorCount == 1 && result.warningCount == 1
              && foundYkDuplicate && foundSkippedYk,
          "zero-based YX/YC valid and YK duplicate/empty rows are validated");
}
}
int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    checkState(); checkExportAndMaster();
    return failures ? 1 : 0;
}
