#include "simu104mappingpolicy.h"

#include <QCoreApplication>
#include <QDebug>

namespace {

bool require(bool condition, const char *message)
{
    if (!condition)
        qCritical() << message;
    return condition;
}

PointMappingRecord validMapping()
{
    PointMappingRecord mapping;
    mapping.rcdPointId = 1;
    mapping.masterPointId = 2;
    mapping.rcdPointType = PointType::YX;
    mapping.masterPointType = PointType::YX;
    mapping.masterIoa = 1;
    return mapping;
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    bool ok = true;

    const auto mapped = validMapping();
    ok &= require(simu104MappingState(mapped) == Simu104MappingState::Mapped,
                  "完整且类型一致的映射应允许 IEC 104 操作");

    auto noMaster = mapped;
    noMaster.masterPointId = 0;
    ok &= require(simu104MappingState(noMaster) == Simu104MappingState::Unmapped,
                  "缺少主站点的 RCD 行应保留为未映射");

    auto noIoa = mapped;
    noIoa.masterIoa = 0;
    ok &= require(simu104MappingState(noIoa) == Simu104MappingState::Unmapped,
                  "缺少有效 IOA 的 RCD 行不应参与协议操作");

    auto wrongType = mapped;
    wrongType.masterPointType = PointType::YC;
    ok &= require(simu104MappingState(wrongType) == Simu104MappingState::TypeMismatch,
                  "RCD 与主站类型不一致时应显式标记冲突");

    return ok ? 0 : 1;
}

