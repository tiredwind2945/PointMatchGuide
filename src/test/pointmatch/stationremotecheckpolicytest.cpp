#include "projectdata/pointtypes.h"
#include "pointmatch/stationremotecheck/core/stationremotecheckpolicy.h"

#include <QCoreApplication>
#include <cstdio>

namespace {
int g_failures = 0;

#define CHECK(condition, message) do { \
    if (!(condition)) { std::printf("FAIL: %s\n", message); ++g_failures; } \
} while (false)

PointMappingRecord validMapping(int type, int pointNo)
{
    PointMappingRecord mapping;
    mapping.id = 1;
    mapping.rcdPointId = 10;
    mapping.rcdPointNo = pointNo;
    mapping.rcdPointType = type;
    mapping.scdPointId = 20;
    mapping.scdPointType = type;
    mapping.scdReference = QStringLiteral("IED1LD0/GGIO1.Ind1.stVal");
    // 特意不设置主站点与主站 IOA，验证站内模式不依赖主站点表。
    mapping.mappingStatus = QStringLiteral("UNMAPPED");
    return mapping;
}
}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);

    const auto yx = validMapping(PointType::YX, 12);
    CHECK(StationRemoteCheckPolicy::hasRcdScdMapping(yx),
          "有效 RCD-SCD 关联不应要求主站 IOA");
    CHECK(StationRemoteCheckPolicy::protocolIoa(yx) == 12,
          "遥信通信地址应直接采用 RCD 点号");
    CHECK(StationRemoteCheckPolicy::matchesScope(yx, QStringLiteral("AUTO")),
          "非人工的有效 RCD-SCD 关联应进入自动映射范围");

    const auto yc = validMapping(PointType::YC, 7);
    CHECK(StationRemoteCheckPolicy::protocolIoa(yc) == 0x4007,
          "遥测通信地址应按 RCD 点号应用 104 类型偏移");

    auto manual = yx;
    manual.mappingStatus = QStringLiteral("MANUAL");
    CHECK(StationRemoteCheckPolicy::matchesScope(manual, QStringLiteral("MANUAL")),
          "人工建立的 RCD-SCD 关联应进入人工范围");
    CHECK(!StationRemoteCheckPolicy::matchesScope(manual, QStringLiteral("AUTO")),
          "人工关联不应进入自动范围");

    auto missingPoint = yx;
    missingPoint.rcdPointNo = 0;
    CHECK(!StationRemoteCheckPolicy::hasRcdScdMapping(missingPoint),
          "缺少 RCD 点号时不可执行");
    CHECK(StationRemoteCheckPolicy::matchesScope(missingPoint, QStringLiteral("UNMAPPED")),
          "无有效 RCD 点号应进入未映射范围");

    auto typeConflict = yx;
    typeConflict.scdPointType = PointType::YC;
    CHECK(!StationRemoteCheckPolicy::hasRcdScdMapping(typeConflict),
          "RCD 与 SCD 类型冲突时不可执行");

    auto missingReference = yx;
    missingReference.scdReference.clear();
    CHECK(!StationRemoteCheckPolicy::hasRcdScdMapping(missingReference),
          "缺少 61850 Reference 时不可执行");

    std::printf("%s (%d failures)\n",
                g_failures == 0 ? "ALL PASS" : "HAS FAILURES", g_failures);
    return g_failures == 0 ? 0 : 1;
}
