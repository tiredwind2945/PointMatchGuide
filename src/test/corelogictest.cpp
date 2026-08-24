// 核心纯逻辑回归测试：不依赖数据库、界面或外部网络。
// 覆盖对点值判定、IEC 61850 引用匹配及后台告警核对的关键边界。
#include "core/backendverifier.h"
#include "core/ptmverifier.h"
#include "core/refmatcher.h"
#include "core/validationoverview.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QSet>

#include <cmath>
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

void testPtmVerifier()
{
    std::printf("--- 对点判定 ---\n");
    CHECK(PtmVerifier::verifyYX(true, true, 0, true), "遥信同值且品质 GOOD 通过");
    CHECK(!PtmVerifier::verifyYX(true, false, 0, true), "遥信值不一致失败");

    // IV/OV/BL/SB/NT 均应在要求好品质时阻断。
    for (const quint8 badQuality : {quint8(0x80), quint8(0x40), quint8(0x10),
                                    quint8(0x08), quint8(0x04)}) {
        CHECK(!PtmVerifier::verifyYX(true, true, badQuality, true),
              "遥信坏品质被拒绝");
        CHECK(PtmVerifier::verifyYX(true, true, badQuality, false),
              "关闭品质要求后只比较遥信值");
    }

    double error = -1.0;
    CHECK(PtmVerifier::verifyYC(100.0, 100.5, 0.5, 0, true, &error),
          "遥测误差等于阈值时通过");
    CHECK(std::fabs(error - 0.5) < 1e-9, "遥测相对误差计算正确");
    CHECK(!PtmVerifier::verifyYC(100.0, 100.51, 0.5, 0, true, &error),
          "遥测误差超过阈值时失败");
    CHECK(PtmVerifier::verifyYC(0.0, 0.005, 0.5, 0, true, &error),
          "发送零值时按最小基准计算误差");
    CHECK(!PtmVerifier::verifyYC(10.0, 10.0, 1.0, 0x80, true, &error),
          "遥测值一致但品质无效仍失败");
}

void testRefMatcher()
{
    std::printf("--- Reference 匹配 ---\n");
    const QString rcd = QStringLiteral("IED1/LD0$ST$Pos$stVal$q");
    CHECK(RefMatcher::normalizeRcdRef(rcd)
              == QStringLiteral("IED1/LD0$ST$Pos$stVal.q"),
          "第 3 个美元符后的分隔符归一化");
    CHECK(RefMatcher::extractLikePrefix(rcd)
              == QStringLiteral("IED1/LD0$ST$Pos.stVal"),
          "提取点引用前缀");

    QSet<QString> refs{QStringLiteral("IED1/LD0$ST$Pos$stVal.q"),
                       QStringLiteral("IED2/LD0$MX$A.phsA.cVal.mag.f")};
    CHECK(RefMatcher::scdContains(refs, rcd), "归一化后可匹配 SCD Reference");
    CHECK(RefMatcher::scdContains(
              refs, QStringLiteral("IED2/LD0$MX$A$phsA$cVal$mag$f")),
          "多层 RCD Reference 可通过前缀匹配");
    CHECK(!RefMatcher::scdContains(refs, QStringLiteral("IED9/LD0$ST$Pos$stVal")),
          "不同 IED 的引用不能误匹配");
    CHECK(RefMatcher::extractLikePrefix(QStringLiteral("invalid")).isEmpty(),
          "非法引用不产生前缀");
}

void testValidationOverview()
{
    std::printf("--- 校验总览统计 ---\n");
    ValidationOverviewStats stats;
    for (const QString &role : {QStringLiteral("pass"), QStringLiteral("manual"),
                                QStringLiteral("synthetic"), QStringLiteral("suspect"),
                                QStringLiteral("diff"), QString()}) {
        stats.addRole(role);
    }

    CHECK(stats.total == 6, "总览统计包含完整数据集");
    CHECK(stats.matched == 2 && stats.manual == 1, "自动通过和人工确认均计入已匹配");
    CHECK(stats.unmatched == 2, "疑似和不一致均计入未匹配");
    CHECK(stats.synthetic == 1, "合成点单独统计");
    CHECK(stats.similar == 1 && stats.suspect == 1 && stats.different == 1,
          "名称匹配分类统计正确");
    CHECK(overviewDisplayValue(QStringLiteral(" 110kV "), QStringLiteral("220kV"))
              == QStringLiteral("110kV"),
          "工程电压优先于文件名推断值");
    CHECK(overviewDisplayValue(QString(), QStringLiteral("220kV"))
              == QStringLiteral("220kV"),
          "工程电压为空时使用文件名推断值");
    CHECK(overviewDisplayValue(QString(), QString()) == QStringLiteral("—"),
          "空工程信息使用统一占位符");
}

PointMappingRecord testedMapping(int id, const QString &name, const QString &sent,
                                 const QString &time)
{
    PointMappingRecord mapping;
    mapping.id = id;
    mapping.rcdPointId = id;
    mapping.rcdPointNo = 100 + id;
    mapping.rcdPointType = PointType::YX;
    mapping.rcdPointName = name;
    mapping.masterPointName = name;
    mapping.masterIoa = 100 + id;
    mapping.checkStatus = QStringLiteral("PASS");
    mapping.testValueSent = sent;
    mapping.lastTestTime = time;
    return mapping;
}

HistoryEvent event(const QString &object, const QString &action, const QString &time)
{
    HistoryEvent value;
    value.object = object;
    value.action = action;
    value.time = QDateTime::fromString(time, QStringLiteral("yyyy-MM-dd HH:mm:ss"));
    value.time.setTimeSpec(Qt::UTC);
    return value;
}

void testBackendVerifier()
{
    std::printf("--- 后台告警核对 ---\n");
    QVector<PointMappingRecord> mappings{
        testedMapping(1, QStringLiteral("1号断路器"), QStringLiteral("控合"),
                      QStringLiteral("2026-08-18 08:00:00")),
        testedMapping(2, QStringLiteral("2号断路器"), QStringLiteral("控分"),
                      QStringLiteral("2026-08-18 08:01:00")),
        testedMapping(3, QStringLiteral("3号断路器"), QStringLiteral("合"),
                      QStringLiteral("2026-08-18 08:02:00"))};

    PointMappingRecord untested = testedMapping(
        4, QStringLiteral("未测试点"), QStringLiteral("合"),
        QStringLiteral("2026-08-18 08:03:00"));
    untested.checkStatus = QStringLiteral("UNTESTED");
    mappings.append(untested);

    const QVector<HistoryEvent> events{
        event(QStringLiteral("1号断路器"), QStringLiteral("SOE 合"),
              QStringLiteral("2026-08-18 08:00:05")),
        event(QStringLiteral("2号断路器"), QStringLiteral("SOE 合"),
              QStringLiteral("2026-08-18 08:01:05")),
        // 名称相同但超出 60 秒时间窗，不应命中第三个点。
        event(QStringLiteral("3号断路器"), QStringLiteral("SOE 合"),
              QStringLiteral("2026-08-18 08:04:00"))};

    // 精确字符串的编辑距离得分为 0.8；测试不依赖资源词典是否已加载。
    const auto results = BackendVerifier::verify(events, mappings, 0.8, 60);
    CHECK(results.size() == 3, "未测试映射不进入后台核对结果");
    CHECK(results.size() > 0 && results[0].status == QStringLiteral("PASS"),
          "名称、时间和动作一致时通过");
    CHECK(results.size() > 1 && results[1].status == QStringLiteral("SUSPECT"),
          "名称和时间匹配但动作不一致时标记可疑");
    CHECK(results.size() > 2 && results[2].status == QStringLiteral("NOT_FOUND"),
          "只有时间窗外告警时标记未找到");
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    testPtmVerifier();
    testRefMatcher();
    testValidationOverview();
    testBackendVerifier();
    std::printf("\n%s (%d 项失败)\n",
                g_failures == 0 ? "ALL PASS" : "HAS FAILURES", g_failures);
    return g_failures == 0 ? 0 : 1;
}
