// 核心纯逻辑回归测试：不依赖数据库、界面或外部网络。
// 覆盖对点值判定、IEC 61850 引用匹配及后台告警核对的关键边界。
#include "pointmatch/stationremotecheck/core/backendverifier.h"
#include "pointmatch/common/core/ptmverifier.h"
#include "projectdata/pointtypes.h"
#include "projectdata/matching/refmatcher.h"
#include "projectdata/validate/validationoverview.h"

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
          "多层 RCD Reference 完整规范化匹配");
    CHECK(!RefMatcher::scdContains(refs, QStringLiteral("IED9/LD0$ST$Pos$stVal")),
          "不同 IED 的引用不能误匹配");
    CHECK(RefMatcher::extractLikePrefix(QStringLiteral("invalid")).isEmpty(),
          "非法引用不产生前缀");
    CHECK(RefMatcher::alternateStateLeafReference(
              QStringLiteral("IED1/LD0$ST$Op$general"))
              == QStringLiteral("IED1/LD0$ST$Op$stVal"),
          "兼容 RCD general 状态叶子与 SCD stVal 状态叶子");
    CHECK(RefMatcher::alternateStateLeafReference(
              QStringLiteral("IED1/LD0$ST$Op$stVal"))
              == QStringLiteral("IED1/LD0$ST$Op$general"),
          "兼容 SCD stVal 状态叶子与 RCD general 状态叶子");
    CHECK(RefMatcher::alternateStateLeafReference(
              QStringLiteral("IED1/LD0$MX$A$mag$f")).isEmpty(),
          "非状态叶子不得放宽匹配");

    // 对象和叶子必须区分；完整路径之前/之后的不同分隔符不改变层级。
    const QString value = QStringLiteral("C_B5011XMEAS/CBMMXU1$MX$A$phsA$cVal$mag$f");
    const QString ancestor = QStringLiteral("C_B5011XMEAS/CBMMXU1$MX$A$phsA");
    QVector<RefMatcher::Entry> entries{
        {value, "MX", "C_B5011X", "MEAS", 1},
        {"C_B5011XLD0/GGIO1$ST$Alm10$stVal", "ST", "C_B5011X", "LD0", 2}};
    RefMatcher::Index index(entries);
    CHECK(index.match(value).complete(), "唯一完整引用可自动匹配");
    const QString persistedState =
        QStringLiteral("ZY1002PROT/sysGGIO1$ST$Ind1$stVal");
    const RefMatcher::Index legacyMetadata({
        {persistedState, "ST", "ZY1002PROT", "", 3, false}});
    CHECK(legacyMetadata.match(persistedState).complete(),
          "完整stVal引用不因旧记录缺少da_name降级为部分匹配");
    CHECK(index.domainProblem(value).isEmpty(), "IED和LD拼接域不能误报IED不存在");
    CHECK(index.domainProblem("C_B5011XBAD/GGIO1$ST$Alm1$stVal").contains("逻辑设备"),
          "已知IED的未知逻辑设备单独报告");
    CHECK(index.match(ancestor).kind == RefMatcher::MatchKind::Partial,
          "仅命中一个后代也只能是部分匹配");
    CHECK(!RefMatcher::Index({{ancestor.left(ancestor.lastIndexOf('$')), "MX", "C_B5011X", "MEAS", 9}})
              .match(ancestor.left(ancestor.lastIndexOf('$'))).complete(),
          "未展开的DO对象不能因字符串相等判为完整叶子");
    CHECK(!RefMatcher::Index({{ancestor, "MX", "C_B5011X", "MEAS", 10, false}})
              .match(ancestor).complete(),
          "缺少da_name的多层SDO仍不能冒充值叶子");
    CHECK(index.match("C_B5011XLD0/GGIO1$ST$Alm1$stVal").kind == RefMatcher::MatchKind::Missing,
          "Alm1不能匹配Alm10");
    CHECK(index.match("C_B5011XMEAS/CBMMXU1$MX$A$phsA$mag$f").kind == RefMatcher::MatchKind::Missing,
          "不能省略cVal伪造叶子等价");
    entries.append({"C_B5011XMEAS/CBMMXU1$MX$A.phsA.cVal.mag.f", "MX", "C_B5011X", "MEAS", 3});
    CHECK(RefMatcher::Index(entries).match(value).kind == RefMatcher::MatchKind::Ambiguous,
          "同一规范引用的多个记录不能自动选择第一条");
    CHECK(RefMatcher::signalKind("Gate.LD0.C_B5011X.netAErr") == RefMatcher::SignalKind::Gateway,
          "识别已支持的网关网络监视引用");
    CHECK(RefMatcher::signalKind("Gate.LD0.C_B5011X.unknown") == RefMatcher::SignalKind::Unknown,
          "未知网关引用不能免检");
    CHECK(RefMatcher::signalKind("DSTIEDLD0/GGIO1$ST$Alm1$stVal") == RefMatcher::SignalKind::Standard,
          "IED名称以DST开头不能误当合成点");
    CHECK(RefMatcher::signalKind("garbage IED/GGIO1$ST$Alm1$stVal") == RefMatcher::SignalKind::Unknown,
          "引用格式必须整串匹配");
    CHECK(!RefMatcher::scdContains({"garbage"}, "garbage"),
          "错误SCD记录中的非法引用也不能通过精确匹配");
}

void testValidationOverview()
{
    std::printf("--- 校验总览统计 ---\n");
    ValidationOverviewStats stats;
    for (const auto status : {CoherenceRowResult::Status::Pass,
                              CoherenceRowResult::Status::Manual,
                              CoherenceRowResult::Status::Synthetic,
                              CoherenceRowResult::Status::Suspect,
                              CoherenceRowResult::Status::Different,
                              CoherenceRowResult::Status::Unchecked}) {
        stats.addStatus(status);
    }

    CHECK(stats.total == 6, "总览统计包含完整数据集");
    CHECK(stats.matched == 2 && stats.manual == 1, "自动通过和人工确认均计入已匹配");
    CHECK(stats.unmatched == 2, "疑似和不一致均计入未匹配");
    CHECK(stats.synthetic == 1, "合成点单独统计");
    stats.addStatus(CoherenceRowResult::Status::Gateway);
    CHECK(stats.gateway == 1 && stats.total == 7 && stats.matched == 2 && stats.unmatched == 2,
          "网关监视独立统计，不混入合成点或普通点匹配");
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
    mapping.masterPointId = id;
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
    return value;
}

MasterStationYxEvent masterEvent(int ioa, bool value, const QString &time)
{
    MasterStationYxEvent event;
    event.ioa = static_cast<quint32>(ioa);
    event.value = value;
    event.sourceTime = QDateTime::fromString(time, QStringLiteral("yyyy-MM-dd HH:mm:ss"));
    event.receivedTime = event.sourceTime.addMSecs(20);
    return event;
}

void testBackendVerifier()
{
    std::printf("--- 后台告警核对 ---\n");
    const QVector<PointMappingRecord> mappings{
        testedMapping(1, QStringLiteral("1号断路器"), QStringLiteral("合"),
                      QStringLiteral("2026-08-18 08:00:00")),
        testedMapping(2, QStringLiteral("2号断路器"), QStringLiteral("分"),
                      QStringLiteral("2026-08-18 08:01:00")),
        testedMapping(3, QStringLiteral("3号断路器"), QStringLiteral("合"),
                      QStringLiteral("2026-08-18 08:02:00"))};

    const QVector<MasterStationYxEvent> masterEvents{
        masterEvent(101, true, QStringLiteral("2026-08-18 08:00:00")),
        masterEvent(102, false, QStringLiteral("2026-08-18 08:01:00")),
        masterEvent(103, true, QStringLiteral("2026-08-18 08:02:00"))};

    const QVector<HistoryEvent> events{
        event(QStringLiteral("1号断路器"), QStringLiteral("SOE 由分到合"),
              QStringLiteral("2026-08-18 08:00:05")),
        event(QStringLiteral("2号断路器"), QStringLiteral("SOE 由分到合"),
              QStringLiteral("2026-08-18 08:01:05")),
        // 名称相同但超出 60 秒时间窗，不应命中第三个点。
        event(QStringLiteral("3号断路器"), QStringLiteral("SOE 合"),
              QStringLiteral("2026-08-18 08:04:00"))};

    // 精确字符串的编辑距离得分为 0.8；测试不依赖资源词典是否已加载。
    const auto results = BackendVerifier::verify(masterEvents, events, mappings, 0.8, 60);
    CHECK(results.size() == 3, "每条模拟主站实收遥信生成一条核对结果");
    CHECK(results.size() > 0 && results[0].status == QStringLiteral("PASS"),
          "由分到合按最终状态合判定通过");
    CHECK(results.size() > 1 && results[1].status == QStringLiteral("SUSPECT"),
          "由分到合不能误判为最终状态分");
    CHECK(results.size() > 2 && results[2].status == QStringLiteral("NOT_FOUND"),
          "只有时间窗外告警时标记未找到");

    const QVector<MasterStationYxEvent> repeatedMaster{
        masterEvent(101, true, QStringLiteral("2026-08-18 08:00:00")),
        masterEvent(101, true, QStringLiteral("2026-08-18 08:00:01"))};
    const QVector<HistoryEvent> singleBackend{
        event(QStringLiteral("1号断路器"), QStringLiteral("SOE 合"),
              QStringLiteral("2026-08-18 08:00:02"))};
    const auto oneToOne = BackendVerifier::verify(
        repeatedMaster, singleBackend, mappings, 0.8, 60);
    CHECK(oneToOne.size() == 2
              && oneToOne[0].status == QStringLiteral("PASS")
              && oneToOne[1].status == QStringLiteral("NOT_FOUND"),
          "一条后台日志不得被多条模拟主站事件重复使用");

    auto badQuality = masterEvent(101, true, QStringLiteral("2026-08-18 08:00:00"));
    badQuality.quality = 0x80;
    const auto qualityResult = BackendVerifier::verify(
        {badQuality}, singleBackend, mappings, 0.8, 60);
    CHECK(qualityResult.size() == 1
              && qualityResult.first().status == QStringLiteral("SUSPECT"),
          "模拟主站收到坏品质遥信时不得判为一致");

    auto noSourceTime = masterEvent(101, true, QStringLiteral("2026-08-18 08:00:00"));
    noSourceTime.sourceTime = {};
    const auto fallbackTime = BackendVerifier::verify(
        {noSourceTime}, singleBackend, mappings, 0.8, 60);
    CHECK(fallbackTime.size() == 1
              && fallbackTime.first().status == QStringLiteral("PASS"),
          "无源端时标时使用模拟主站本地接收时刻匹配");

    auto noMasterMapping = mappings;
    noMasterMapping[0].masterPointId = 0;
    noMasterMapping[0].masterPointName.clear();
    const auto unmapped = BackendVerifier::verify(
        {masterEvent(101, true, QStringLiteral("2026-08-18 08:00:00"))},
        singleBackend, noMasterMapping, 0.8, 60);
    CHECK(unmapped.size() == 1
              && unmapped.first().status == QStringLiteral("UNMAPPED")
              && unmapped.first().note.contains(QStringLiteral("主站点表")),
          "缺少主站关联时返回明确诊断");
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
