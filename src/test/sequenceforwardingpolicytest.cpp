#include "core/sequenceforwardingpolicy.h"

#include <QCoreApplication>

#include <cmath>
#include <cstdio>
#include <limits>

namespace {

bool require(bool condition, const char *message)
{
    if (!condition)
        std::fprintf(stderr, "FAIL: %s\n", message);
    return condition;
}

SequenceForwardingItem item(int rcdId, int order, int type)
{
    SequenceForwardingItem result;
    result.rcdPointId = rcdId;
    result.scdPointId = rcdId;
    result.orderIndex = order;
    result.pointType = type;
    result.scdReference = QStringLiteral("ref%1").arg(rcdId);
    return result;
}

}  // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    bool ok = true;

    // 同类型判定
    ok &= require(SequenceForwardingPolicy::isHomogeneous(
                      {item(1, 1, PointType::YX), item(2, 2, PointType::YX)}),
                  "同类型遥信集合应为同类型");
    ok &= require(!SequenceForwardingPolicy::isHomogeneous({}),
                  "空集合不应视为同类型");
    ok &= require(!SequenceForwardingPolicy::isHomogeneous(
                      {item(1, 1, PointType::YX), item(2, 2, PointType::YC)}),
                  "遥信遥测混排不应视为同类型");
    ok &= require(!SequenceForwardingPolicy::isHomogeneous(
                      {item(1, 1, PointType::YK)}),
                  "遥控不应视为顺序转发同类型");

    // 顺序唯一性
    ok &= require(SequenceForwardingPolicy::isOrderValid(
                      {item(1, 1, PointType::YX), item(2, 3, PointType::YX)}),
                  "非连续但唯一的顺序值应合法");
    ok &= require(!SequenceForwardingPolicy::isOrderValid(
                      {item(1, 1, PointType::YX), item(2, 1, PointType::YX)}),
                  "重复顺序值应判为非法");
    ok &= require(!SequenceForwardingPolicy::isOrderValid(
                      {item(1, 0, PointType::YX)}),
                  "缺失顺序（0）应判为非法");

    // 可执行性原因代码
    RcdPointRecord rcd;
    rcd.id = 1;
    rcd.orderIndex = 1;
    rcd.pointType = PointType::YX;
    PointMappingRecord mapping;
    mapping.id = 9;
    mapping.scdPointId = 5;
    mapping.scdReference = QStringLiteral("IED1/ref");
    mapping.scdPointType = PointType::YX;
    ok &= require(SequenceForwardingPolicy::executabilityCode(PointType::YX, rcd, mapping).isEmpty(),
                  "映射完整应可执行");
    mapping.id = 0;
    ok &= require(SequenceForwardingPolicy::executabilityCode(PointType::YX, rcd, mapping)
                      == QStringLiteral("UNMAPPED"),
                  "未映射应返回 UNMAPPED");
    mapping.id = 9;
    mapping.mappingStatus = QStringLiteral("MANUAL");
    mapping.scdPointId = 0;
    ok &= require(SequenceForwardingPolicy::executabilityCode(PointType::YX, rcd, mapping)
                      == QStringLiteral("MAPPING_CONFLICT"),
                  "映射冲突应返回 MAPPING_CONFLICT");
    mapping.mappingStatus = QStringLiteral("CONFLICT");
    mapping.scdPointId = 5;
    ok &= require(SequenceForwardingPolicy::executabilityCode(PointType::YX, rcd, mapping)
                      == QStringLiteral("MAPPING_CONFLICT"),
                  "多个候选映射应返回 MAPPING_CONFLICT");
    mapping.mappingStatus.clear();
    mapping.scdPointId = 5;
    mapping.scdReference.clear();
    ok &= require(SequenceForwardingPolicy::executabilityCode(PointType::YX, rcd, mapping)
                      == QStringLiteral("REFERENCE_EMPTY"),
                  "Reference 为空应返回 REFERENCE_EMPTY");
    mapping.scdReference = QStringLiteral("IED1/ref");
    mapping.scdPointType = PointType::YC;
    ok &= require(SequenceForwardingPolicy::executabilityCode(PointType::YX, rcd, mapping)
                      == QStringLiteral("TYPE_MISMATCH"),
                  "类型不兼容应返回 TYPE_MISMATCH");
    mapping.scdPointType = PointType::YX;
    ok &= require(SequenceForwardingPolicy::executabilityCode(PointType::YK, rcd, mapping)
                      == QStringLiteral("DIRECTION_UNSUPPORTED"),
                  "遥控应返回 DIRECTION_UNSUPPORTED");
    RcdPointRecord rcdBadOrder = rcd;
    rcdBadOrder.orderIndex = 0;
    ok &= require(SequenceForwardingPolicy::executabilityCode(PointType::YX, rcdBadOrder, mapping)
                      == QStringLiteral("ORDER_INVALID"),
                  "无效顺序应返回 ORDER_INVALID");

    // 遥测值策略
    SequenceForwardingConfig config;
    config.ycStrategy = SequenceForwardingYcStrategy::OffsetByIndex;
    config.ycInitialValue = 50.0;
    double v = 0.0;
    ok &= require(SequenceForwardingPolicy::ycTestValue(config, 0, true, v) && v == 50.0,
                  "偏移策略第 0 项应为初值");
    ok &= require(SequenceForwardingPolicy::ycTestValue(config, 1, true, v) && v == 51.0,
                  "偏移策略第 1 项应为初值+1");

    config.ycStrategy = SequenceForwardingYcStrategy::FixedValue;
    ok &= require(SequenceForwardingPolicy::ycTestValue(config, 5, true, v) && v == 50.0,
                  "固定值策略应忽略索引");

    config.ycStrategy = SequenceForwardingYcStrategy::MultiplyByIndex;
    config.ycStepRatio = 0.1;
    ok &= require(SequenceForwardingPolicy::ycTestValue(config, 0, true, v) && qFuzzyCompare(v + 1.0, 51.0),
                  "倍率策略第 0 项应为初值");
    ok &= require(SequenceForwardingPolicy::ycTestValue(config, 2, true, v)
                      && qFuzzyCompare(v / 50.0, 1.2),
                  "倍率策略第 2 项应为初值×1.2");

    config.ycStrategy = SequenceForwardingYcStrategy::OffsetByIndex;
    config.ycInitialValue = std::numeric_limits<double>::quiet_NaN();
    ok &= require(!SequenceForwardingPolicy::ycTestValue(config, 0, true, v),
                  "NaN 初值应拒发非法值");

    return ok ? 0 : 1;
}
