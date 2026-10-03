// 门槛/世代策略与实际Excel读写的回归测试，不启动产品程序。
#include "projectdata/validate/validationstate.h"
#include "projectdata/validate/pointtablevalidator.h"
#include "xlsxdocument.h"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QFile>
#include <algorithm>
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
void checkMasterInput()
{
    QTemporaryDir dir;
    const QString corrupt = dir.filePath("corrupt.xlsx");
    QFile file(corrupt);
    check(file.open(QIODevice::WriteOnly), "create invalid workbook fixture");
    check(file.write("not an xlsx file") > 0, "write invalid workbook fixture");
    file.close();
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
    QCoreApplication app(argc, argv);
    checkState(); checkMasterInput();
    return failures ? 1 : 0;
}
