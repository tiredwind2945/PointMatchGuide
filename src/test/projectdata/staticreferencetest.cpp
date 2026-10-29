// 真实解析器 → 统一引用规则 → 文件校验集成；只使用临时文件，不修改工程。
#include "projectdata/validate/mappingvalidator.h"
#include "projectdata/validate/rcdvalidator.h"
#include "projectdata/validate/signalreferencecheck.h"
#include "projectdata/pointtypes.h"
#include <QCoreApplication>
#include <QTemporaryFile>
#include <cstdio>

namespace {
int failures = 0;
#define CHECK(condition, message) do { \
    if (!(condition)) { std::printf("FAIL: %s (%d)\n", message, __LINE__); ++failures; } \
    else std::printf("OK: %s\n", message); \
} while (false)

bool hasCode(const ValidateResult &result, const QString &code)
{
    for (const auto &item : result.items)
        if (item.code == code) return true;
    return false;
}

void checkFixture()
{
    QTemporaryFile file;
    CHECK(file.open(), "创建临时RCD");
    file.write(
        "<!Entity=RCD>\n"
        "<合并计算参与量信息>\n@ sn reference des alias\n"
        "# 1 C_B5011XMEAS/CBMMXU1$MX$A$phsA$cVal$mag$f 电流 OP1\n"
        "</合并计算参与量信息>\n"
        "<合并计算生成量>\n@ sn merge_des data_id alias expression type private\n"
        "# 1 合成 DST1 NULL (OP1>1) YX NULL\n</合并计算生成量>\n"
        "<遥信转发信息>\n@ sn yxNo reference des alias type negative timeTag priv\n"
        "# 1 1 DST1 合成 NULL SinglePoint Positive true NULL\n"
        "# 2 2 Gate.LD0.C_B5011X.netErr 网络 NULL SinglePoint Positive true NULL\n"
        "# 3 3 C_B5011XLD0/GGIO1$ST$Alm1 告警 NULL SinglePoint Positive true NULL\n"
        "</遥信转发信息>\n"
        "<遥测转发信息>\n@ sn ycNo reference des alias type timeTag factor offset threshold priv\n"
        "# 1 1 C_B5011XMEAS/CBMMXU1$MX$A$phsA$cVal$mag$f 电流 NULL FloatValue true 1 0 0 NULL\n"
        "</遥测转发信息>\n");
    file.flush();
    RcdParser parser;
    CHECK(bool(parser.parse(file.fileName())), "解析遥信遥测和合成点");
    CHECK(parser.yxList().size() == 3 && parser.ycList().size() == 1, "解析点数");
    CHECK(!parser.yxList().value(0).mergedReferences.isEmpty(), "使用真实解析器展开子信号");
    QVector<IEDInfo> ieds(1);
    auto &ied = ieds[0];
    ied.name = "C_B5011X";
    Point analog;
    analog.reference = "C_B5011XMEAS/CBMMXU1$MX$A.phsA.cVal.mag.f";
    analog.fc = "MX";
    analog.daName = "cVal.mag.f";
    analog.ldInst = "MEAS";
    Point digital;
    digital.reference = "C_B5011XLD0/GGIO1$ST$Alm1$stVal";
    digital.fc = "ST";
    digital.daName = "stVal";
    digital.ldInst = "LD0";
    ied.points = {analog, digital};
    ValidateResult result;
    MappingValidator(ieds, parser).validate(result);
    CHECK(result.errorCount == 0 && result.warningCount == 0,
          "IED+LD域、遥信对象引用、MX子信号和网关监视的文件校验通过");
    CHECK(hasCode(result, "MAP011") && hasCode(result, "MAP012"), "特殊点使用独立信息项");
    ValidateResult format;
    RcdValidator(parser).validate(format);
    CHECK(format.errorCount == 0 && format.warningCount == 0, "统一格式规则接受合法引用");

    ied.points[0].fc = "ST";
    result.clear();
    MappingValidator(ieds, parser).validate(result);
    CHECK(hasCode(result, "MAP005") && result.errorCount == 2,
          "规范化匹配仍检查FC，父遥测与合成子信号均失败");
    ied.points[0].fc = "MX";
    ied.points.append(analog);
    result.clear();
    MappingValidator(ieds, parser).validate(result);
    CHECK(hasCode(result, "MAP014"), "文件校验保留重复记录并报告歧义");
    ied.points = {digital};
    result.clear();
    MappingValidator(ieds, parser).validate(result);
    CHECK(hasCode(result, "MAP001") && !hasCode(result, "MAP009"),
          "缺失LD引用明确诊断，不重复输出孤儿点错误");

    // 无子信号、未知引用、旧式引用、跨叶子和特殊点类型边界。
    const RefMatcher::Index index({{digital.reference, "ST", ied.name, "LD0", 1}}, {ied.name});
    CHECK(!checkSignalReference(index, "NULL", PointType::YX).valid(), "空合成信号不能免检");
    CHECK(!checkSignalReference(index, "", PointType::YX).valid(), "空引用不能免检");
    CHECK(!checkSignalReference(index, "Gate.LD0.C_B5011X.netAErr", PointType::YC).valid(),
          "网关网络告警不能声明为遥测");
    CHECK(!checkSignalReference(index, "DST1", PointType::YX, {"UNKNOWN"}).valid(),
          "未展开的子信号必须失败");
    CHECK(checkSignalReference(index, "DST1", PointType::YX,
                               {"Gate.LD0.C_B5011X.netBErr"}).valid(),
          "合成点可以包含已验证网关监视信号");
    const RefMatcher::Index legacy({{"IED1/LD0/GGIO1.Alm1.stVal", "ST", "IED1", "LD0", 1}});
    CHECK(checkSignalReference(legacy, "IED1/LD0/GGIO1.Alm1.stVal", PointType::YX).valid(),
          "旧式引用只接受完整相等且有明确FC的记录");
}

void sampleSmoke(const QString &scdPath, const QString &rcdPath)
{
    ScdParser scd;
    RcdParser rcd;
    if (!scd.parse(scdPath) || !rcd.parse(rcdPath)) {
        CHECK(false, "真实样本解析失败");
        return;
    }
    QVector<RefMatcher::Entry> entries;
    QSet<QString> names;
    for (const auto &ied : scd.getIED()) {
        names.insert(ied.name);
        for (const auto &pt : ied.points)
            entries.append({pt.reference, pt.fc, ied.name, pt.ldInst, 0, !pt.daName.isEmpty()});
    }
    const RefMatcher::Index index(entries, names);
    ValidateResult fileResult;
    MappingValidator(scd.getIED(), rcd).validate(fileResult);
    int issues = 0, ordinary = 0, synthetic = 0, gateway = 0, rejected = 0;
    auto check = [&](const QString &ref, int type, const QStringList &children) {
        const auto result = checkSignalReference(index, ref, type, children, rcd.mergedErrors(ref));
        issues += result.issues.size();
        if (!result.valid()) ++rejected;
        else if (result.kind == RefMatcher::SignalKind::Synthetic) ++synthetic;
        else if (result.kind == RefMatcher::SignalKind::Gateway) ++gateway;
        else ++ordinary;
    };
    for (const auto &pt : rcd.yxList()) check(pt.reference, PointType::YX, pt.mergedReferences);
    for (const auto &pt : rcd.ycList()) check(pt.reference, PointType::YC, pt.mergedReferences);
    int fileIssues = 0;
    QMap<QString, int> ruleCounts;
    for (const auto &item : fileResult.items) {
        if (item.severity == ValidationSeverity::Error && item.code != "MAP008") {
            ++fileIssues;
            ++ruleCounts[item.code];
            if (fileIssues <= 3)
                std::printf("SAMPLE ISSUE: %s %s\n", qPrintable(item.code), qPrintable(item.description));
        }
    }
    CHECK(fileIssues == issues, "真实样本文件校验与共用引用规则结果一致");
    CHECK(ordinary + synthetic + gateway + rejected == rcd.yxList().size() + rcd.ycList().size(),
          "真实样本每个遥信/遥测点均获得结论");
    std::printf("SAMPLE: IED=%lld SCD=%lld ordinary=%d synthetic=%d gateway=%d rejected=%d issues=%d\n",
                static_cast<long long>(names.size()), static_cast<long long>(entries.size()), ordinary, synthetic, gateway, rejected, issues);
    for (auto it = ruleCounts.cbegin(); it != ruleCounts.cend(); ++it)
        std::printf("SAMPLE RULE: %s=%d\n", qPrintable(it.key()), it.value());
}

void checkIncompleteInputs()
{
    QTemporaryFile file;
    CHECK(file.open(), "创建公式边界样本");
    QByteArray data = "<!Entity=RCD>\n<合并计算参与量信息>\n@ sn reference des alias\n"
                      "# 1 IED1LD0/GGIO1$ST$Alm1$stVal 告警 OP1\n</合并计算参与量信息>\n"
                      "<合并计算生成量>\n@ sn merge_des data_id alias expression type private\n";
    const QStringList expressions = {"OP1|UNDEFINED", "OP1|DST2", "OP1|||",
        "(OP1>1)&(OP1<10)", "DST4|DST4", "OP1>1e-3", "(OP1", "", "UNKNOWN"};
    // 空公式由NULL占位，与现场缺失定义同样必须拒绝。
    for (int i = 0; i < expressions.size(); ++i)
        data += QString("# %1 合成 DST%1 NULL %2 YX NULL\n").arg(i + 1)
            .arg(expressions[i].isEmpty() ? "NULL" : expressions[i]).toUtf8();
    data += "</合并计算生成量>\n<遥信转发信息>\n@ sn yxNo reference des alias type negative timeTag priv\n";
    for (int i = 0; i < expressions.size(); ++i)
        data += QString("# %1 %1 DST%1 合成 NULL SinglePoint Positive true NULL\n").arg(i + 1).toUtf8();
    data += "</遥信转发信息>\n";
    file.write(data); file.flush();
    RcdParser parser;
    CHECK(bool(parser.parse(file.fileName())), "保留有公式错误的点供静态诊断");
    const RefMatcher::Index index({{"IED1LD0/GGIO1$ST$Alm1$stVal", "ST", "IED1", "LD0", 1}});
    const auto points = parser.yxList();
    for (int i = 0; i < points.size(); ++i) {
        const auto &point = points[i];
        const bool expected = i >= 3 && i <= 5;
        const auto errors = parser.mergedErrors(point.reference);
        CHECK(errors.isEmpty() == expected, "语法、未知参与量、循环及合法共享依赖诊断正确");
        CHECK(checkSignalReference(index, point.reference, PointType::YX,
                                  point.mergedReferences, errors).valid() == expected,
              "部分展开也必须依据完整公式诊断判定");
    }
    CHECK(!points.value(0).mergedReferences.isEmpty(), "错误公式保留已知叶子供定位");
    ValidateResult standalone;
    RcdValidator(parser).validate(standalone);
    CHECK(hasCode(standalone, "RCD005"), "不导入SCD时文件校验也能发现公式错误");

    QTemporaryFile scdFile;
    CHECK(scdFile.open(), "创建未展开SDO样本");
    scdFile.write("<SCL><IED name=\"IED1\"><AccessPoint name=\"AP1\"><Server>"
                  "<LDevice inst=\"LD0\"><LN0 lnClass=\"LLN0\" inst=\"\">"
                  "<DataSet name=\"dsMX\"><FCDA ldInst=\"LD0\" lnClass=\"MMXU\" lnInst=\"1\""
                  " fc=\"MX\" doName=\"A.phsA\"/></DataSet></LN0><LN lnClass=\"MMXU\" inst=\"1\"/>"
                  "</LDevice></Server></AccessPoint></IED></SCL>");
    scdFile.flush();
    ScdParser scd;
    CHECK(bool(scd.parse(scdFile.fileName())), "解析缺少类型模板的SCD");
    QVector<RefMatcher::Entry> entries;
    for (const auto &ied : scd.getIED()) for (const auto &point : ied.points)
        entries.append({point.reference, point.fc, ied.name, point.ldInst, 0, !point.daName.isEmpty()});
    CHECK(!entries.isEmpty(), "未解析叶子的FCDA仍保留供诊断");
    const auto partial = RefMatcher::Index(entries).match("IED1LD0/MMXU1$MX$A$phsA");
    CHECK(partial.kind == RefMatcher::MatchKind::Partial && !partial.complete(),
          "SDO路径相等但没有值属性也不得通过");
}
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    checkFixture();
    checkIncompleteInputs();
    if (app.arguments().size() == 3)
        sampleSmoke(app.arguments()[1], app.arguments()[2]);
    std::printf("%s (%d failures)\n", failures ? "FAIL" : "ALL PASS", failures);
    return failures ? 1 : 0;
}
