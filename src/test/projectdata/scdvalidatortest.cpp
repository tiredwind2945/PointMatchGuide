// SCD 规则级测试：直接构造解析结果，隔离 XML 解析与校验职责。
// 覆盖 IED 名称/IP、AccessPoint、Reference 和 FC 五类规则。
#include "projectdata/validate/scdvalidator.h"

#include <QCoreApplication>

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

int countCode(const ValidateResult &result, const QString &code, const QString &level)
{
    int count = 0;
    for (const auto &item : result.items) {
        if (item.code == code && validationSeverityName(item.severity) == level)
            ++count;
    }
    return count;
}

IEDInfo validIed(const QString &name, const QString &ip, const QString &reference)
{
    IEDInfo ied;
    ied.name = name;
    AccessPointInfo accessPoint;
    accessPoint.name = QStringLiteral("S1");
    accessPoint.ip = ip;
    ied.accessPoints.append(accessPoint);
    Point point;
    point.iedName = name;
    point.reference = reference;
    point.fc = QStringLiteral("ST");
    ied.points.append(point);
    return ied;
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);

    QVector<IEDInfo> valid{
        validIed(QStringLiteral("IED1"), QStringLiteral("192.0.2.1"),
                 QStringLiteral("IED1/LD0/XCBR1.Pos.stVal")),
        validIed(QStringLiteral("IED2"), QStringLiteral("192.0.2.2"),
                 QStringLiteral("IED2/LD0/XCBR1.Pos.stVal"))};
    ValidateResult validResult;
    ScdValidator(valid).validate(validResult);
    CHECK(validResult.errorCount == 0, "合法 SCD 模型无 Error");
    CHECK(validResult.warningCount == 0, "合法 SCD 模型无 Warning");
    CHECK(countCode(validResult, QStringLiteral("SCD001"), QStringLiteral("Info")) == 1,
          "IED 名称唯一规则通过");
    CHECK(countCode(validResult, QStringLiteral("SCD004"), QStringLiteral("Info")) == 1,
          "Reference 唯一规则通过");

    QVector<IEDInfo> invalid;
    IEDInfo first = validIed(QStringLiteral("DUP"), QStringLiteral("192.0.2.10"),
                             QStringLiteral("DUP/LD0/XCBR1.Pos.stVal"));
    IEDInfo second = validIed(QStringLiteral("DUP"), QStringLiteral("192.0.2.10"),
                              QStringLiteral("DUP/LD0/XCBR1.Pos.stVal"));
    second.points[0].fc = QStringLiteral("BAD");
    IEDInfo noAccess;
    noAccess.name = QStringLiteral("NO_AP");
    invalid << first << second << noAccess;

    ValidateResult invalidResult;
    ScdValidator(invalid).validate(invalidResult);
    CHECK(countCode(invalidResult, QStringLiteral("SCD001"), QStringLiteral("Error")) == 1,
          "重复 IED 名称产生 Error");
    CHECK(countCode(invalidResult, QStringLiteral("SCD002"), QStringLiteral("Warning")) == 1,
          "重复 IP 产生 Warning");
    CHECK(countCode(invalidResult, QStringLiteral("SCD003"), QStringLiteral("Error")) == 1,
          "缺失 AccessPoint 产生 Error");
    CHECK(countCode(invalidResult, QStringLiteral("SCD004"), QStringLiteral("Warning")) == 1,
          "重复 Reference 产生 Warning");
    CHECK(countCode(invalidResult, QStringLiteral("SCD005"), QStringLiteral("Warning")) == 1,
          "非法 FC 产生 Warning");
    CHECK(invalidResult.totalRuleCount == invalidResult.items.size(),
          "规则计数与结果条目数一致");

    auto dualNetwork = valid;
    dualNetwork[0].accessPoints[0].ipB = "192.0.3.10";
    dualNetwork[1].accessPoints[0].ipB = "192.0.3.10";
    dualNetwork[0].points[0].fc = "CF";
    dualNetwork[1].points[0].fc = "DC";
    ValidateResult dualResult;
    ScdValidator(dualNetwork).validate(dualResult);
    CHECK(countCode(dualResult, "SCD002", "Warning") == 1, "B网重复IP同样报告");
    CHECK(countCode(dualResult, "SCD005", "Warning") == 0, "合法CF/DC与引用规则保持一致");
    dualNetwork[0].accessPoints[0].ipB = dualNetwork[0].accessPoints[0].ip;
    dualNetwork[1].accessPoints[0].ipB = dualNetwork[1].accessPoints[0].ip;
    dualResult.clear();
    ScdValidator(dualNetwork).validate(dualResult);
    CHECK(countCode(dualResult, "SCD002", "Warning") == 0, "不同隔离网络的同IP不误报重复");

    auto emptyFc = valid;
    emptyFc[0].points[0].fc = QStringLiteral("   ");
    ValidateResult emptyFcResult;
    ScdValidator(emptyFc).validate(emptyFcResult);
    CHECK(countCode(emptyFcResult, QStringLiteral("SCD005"), QStringLiteral("Warning")) == 1,
          "空白 FC 产生 Warning");

    invalidResult.clear();
    CHECK(invalidResult.items.isEmpty() && invalidResult.totalRuleCount == 0
              && invalidResult.errorCount == 0 && invalidResult.warningCount == 0,
          "ValidateResult 清理全部状态");

    std::printf("\n%s (%d 项失败)\n",
                g_failures == 0 ? "ALL PASS" : "HAS FAILURES", g_failures);
    return g_failures == 0 ? 0 : 1;
}
