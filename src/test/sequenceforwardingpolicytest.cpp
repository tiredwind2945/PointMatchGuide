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

    // 首次加载默认全选；刷新、排序和切换子信号不扩大发送范围。
    const QHash<int, bool> selection{{11, true}, {22, false}};
    ok &= require(SequenceForwardingPolicy::restoredSelection(11, true, {}, true),
                  "首次加载可执行点应默认选中");
    ok &= require(!SequenceForwardingPolicy::restoredSelection(22, true, selection, false)
                      && SequenceForwardingPolicy::restoredSelection(11, true, selection, false),
                  "按稳定 RCD 主键保留取消和选中状态");
    ok &= require(!SequenceForwardingPolicy::restoredSelection(33, true, selection, false),
                  "刷新中新出现的点不应自动加入发送范围");
    ok &= require(!SequenceForwardingPolicy::restoredSelection(11, false, selection, false)
                      && !SequenceForwardingPolicy::restoredSelection(0, true, {}, true),
                  "失效点和无 RCD 的参考行不可选中");
    ok &= require(!SequenceForwardingPolicy::restoredSelection(11, true, {{11, false}}, false),
                  "全不选后刷新仍不选中");
    for (double value : {7.125, -0.001, 0.123456789012345, 1000000000.001, 0.0}) {
        ok &= require(SequenceForwardingPolicy::formatYcValue(value).toDouble() == value,
                      "遥测记录必须能无损还原为发送目标");
    }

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

    // 遥测发送值：RCD 点号加偏移量。
    SequenceForwardingConfig config;
    config.ycValueOffset = 50.0;
    double v = 0.0;
    ok &= require(SequenceForwardingPolicy::ycTestValue(config, 0, v) && v == 50.0,
                  "点号 0 应使用偏移量本身");
    ok &= require(SequenceForwardingPolicy::ycTestValue(config, 7, v) && v == 57.0,
                  "点号 7 应发送点号加偏移量");

    config.ycValueOffset = std::numeric_limits<double>::quiet_NaN();
    ok &= require(!SequenceForwardingPolicy::ycTestValue(config, 1, v),
                  "NaN 偏移量应拒发非法值");

    // 手动值必须是明确且可写入的类型。
    bool yxValue = false;
    ok &= require(SequenceForwardingPolicy::manualYxValue(QVariant(true), yxValue) && yxValue,
                  "手动遥信合状态应通过校验");
    ok &= require(!SequenceForwardingPolicy::manualYxValue(QVariant(QStringLiteral("合")), yxValue),
                  "手动遥信文本值不得隐式转换");
    double ycValue = 0.0;
    ok &= require(SequenceForwardingPolicy::manualYcValue(QVariant(12.5), ycValue)
                      && qFuzzyCompare(ycValue + 1.0, 13.5),
                  "手动遥测数值应通过校验");
    ok &= require(!SequenceForwardingPolicy::manualYcValue(
                      QVariant(std::numeric_limits<double>::infinity()), ycValue),
                  "手动遥测 Inf 应拒绝发送");

    // buildTaskRows：任务表以主站点表为行基准。
    {
        // 空输入应返回空集合。
        const auto empty = SequenceForwardingPolicy::buildTaskRows(
            PointType::YX, {}, {}, {});
        ok &= require(empty.isEmpty(), "空输入应返回空行集合");

        // 遥信场景：两个 YX 主站（一个已配对、一个未配对）、
        // 一个 YX RCD、一个 YC RCD、一个 YK 主站。
        // 非当前类型的主站/RCD 一律不进入本 Tab。
        RcdPointRecord yxRcd;
        yxRcd.id = 1;
        yxRcd.orderIndex = 1;
        yxRcd.pointType = PointType::YX;
        RcdPointRecord ycRcd;
        ycRcd.id = 2;
        ycRcd.orderIndex = 2;
        ycRcd.pointType = PointType::YC;
        MasterPointRecord yxMaster;
        yxMaster.id = 10;
        yxMaster.masterPointNo = 3001;
        yxMaster.pointType = PointType::YX;
        MasterPointRecord yxMasterFree;
        yxMasterFree.id = 11;
        yxMasterFree.masterPointNo = 1001;
        yxMasterFree.pointType = PointType::YX;
        MasterPointRecord ykMaster;
        ykMaster.id = 12;
        ykMaster.masterPointNo = 5001;
        ykMaster.pointType = PointType::YK;
        PointMappingRecord paired;
        paired.masterPointId = 10;
        paired.rcdPointId = 1;

        // 主站行全部保留（按点号升序），未配对的主站退化为参考行；
        // 已配对 RCD 不再作为兜底行；YC/YK 被类型过滤掉。
        const auto rows = SequenceForwardingPolicy::buildTaskRows(
            PointType::YX,
            {ycRcd, yxRcd},
            {yxMaster, yxMasterFree, ykMaster},
            {paired});
        ok &= require(rows.size() == 2, "YX 应只得到 2 行（主站行）");
        ok &= require(rows[0].masterPointId == 11 && rows[0].rcdPointId == 0,
                      "未配对主站行（点号 1001）应在前且无 RCD");
        ok &= require(rows[1].masterPointId == 10 && rows[1].rcdPointId == 1,
                      "已配对主站行（点号 3001）应在后且携带 RCD");

        // 无主站归属的 YX RCD 以兜底行保留，保证页面保留全部 RCD 点。
        const auto fallback = SequenceForwardingPolicy::buildTaskRows(
            PointType::YX, {yxRcd}, {}, {});
        ok &= require(fallback.size() == 1
                          && fallback[0].masterPointId == 0
                          && fallback[0].rcdPointId == 1,
                      "未被主站覆盖的 RCD 应保留为兜底行");

        // 两个主站映射到同一 RCD：只归属第一个主站行，第二个退化为参考行，
        // 避免同一 RCD 被重复转发。
        PointMappingRecord dup2;
        dup2.masterPointId = 11;
        dup2.rcdPointId = 1;
        const auto dup = SequenceForwardingPolicy::buildTaskRows(
            PointType::YX, {yxRcd}, {yxMaster, yxMasterFree}, {paired, dup2});
        ok &= require(dup.size() == 2
                          && dup[0].rcdPointId == 1
                          && dup[1].rcdPointId == 0,
                      "同一 RCD 只归属一个主站行，重复主站退化为参考行");

        // 非当前类型的主站不产生主站行；其指向的 RCD 作为兜底行保留。
        PointMappingRecord wrongTypePairing;
        wrongTypePairing.masterPointId = 12;   // YK 主站
        wrongTypePairing.rcdPointId = 1;       // YX RCD
        const auto wrongType = SequenceForwardingPolicy::buildTaskRows(
            PointType::YX, {yxRcd}, {ykMaster}, {wrongTypePairing});
        ok &= require(wrongType.size() == 1
                          && wrongType[0].masterPointId == 0
                          && wrongType[0].rcdPointId == 1,
                      "非当前类型主站的关联 RCD 应作为兜底行保留");
    }

    return ok ? 0 : 1;
}
