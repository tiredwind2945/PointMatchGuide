#include "sequenceforwardingpolicy.h"

#include <QSet>

#include <QtGlobal>
#include <qmath.h>

namespace SequenceForwardingPolicy {

namespace {
constexpr const char *kCodeUnmapped = "UNMAPPED";
constexpr const char *kCodeMappingConflict = "MAPPING_CONFLICT";
constexpr const char *kCodeTypeMismatch = "TYPE_MISMATCH";
constexpr const char *kCodeReferenceEmpty = "REFERENCE_EMPTY";
constexpr const char *kCodeDirectionUnsupported = "DIRECTION_UNSUPPORTED";
constexpr const char *kCodeOrderInvalid = "ORDER_INVALID";
}

QString executabilityCode(int pointType, const RcdPointRecord &rcd,
                          const PointMappingRecord &mapping)
{
    // 遥控遥调不适用于 Server 顺序转发（需求 4.2 / 7 节）。
    if (pointType != PointType::YX && pointType != PointType::YC)
        return QString::fromLatin1(kCodeDirectionUnsupported);
    // 顺序值非法（缺失即 0 或负数）。
    if (rcd.orderIndex <= 0)
        return QString::fromLatin1(kCodeOrderInvalid);
    if (mapping.mappingStatus == QStringLiteral("CONFLICT"))
        return QString::fromLatin1(kCodeMappingConflict);
    const bool mappingConflict =
        mapping.id <= 0 && mapping.mappingStatus == QStringLiteral("MANUAL");
    const bool hasMapping = mapping.id > 0 && mapping.scdPointId > 0;
    if (mappingConflict)
        return QString::fromLatin1(kCodeMappingConflict);
    if (!hasMapping)
        return QString::fromLatin1(kCodeUnmapped);
    if (mapping.scdReference.isEmpty())
        return QString::fromLatin1(kCodeReferenceEmpty);
    if (mapping.scdPointType != pointType)
        return QString::fromLatin1(kCodeTypeMismatch);
    return {};
}

bool isHomogeneous(const QVector<SequenceForwardingItem> &items)
{
    if (items.isEmpty())
        return false;
    const int pointType = items.constFirst().pointType;
    if (pointType != PointType::YX && pointType != PointType::YC)
        return false;
    for (const auto &item : items) {
        if (item.pointType != pointType)
            return false;
    }
    return true;
}

bool isOrderValid(const QVector<SequenceForwardingItem> &items)
{
    if (!isHomogeneous(items))
        return false;
    QSet<int> seen;
    for (const auto &item : items) {
        if (item.orderIndex <= 0)
            return false;
        if (seen.contains(item.orderIndex))
            return false;   // 同类型集合内顺序值重复视为非法
        seen.insert(item.orderIndex);
    }
    return true;
}

bool ycTestValue(const SequenceForwardingConfig &config, int intervalIndex,
                 bool useIndexOffset, double &value)
{
    double result = config.ycInitialValue;
    switch (config.ycStrategy) {
    case SequenceForwardingYcStrategy::FixedValue:
        // 固定值策略：全部使用初值，忽略队列索引。
        result = config.ycInitialValue;
        break;
    case SequenceForwardingYcStrategy::MultiplyByIndex:
        // 初值 × (1 + 索引 × 步进比例)。
        result = config.ycInitialValue * (1.0 + intervalIndex * config.ycStepRatio);
        break;
    case SequenceForwardingYcStrategy::OffsetByIndex:
    default:
        // 初值 + 队列索引偏移（默认行为）。
        result = config.ycInitialValue + (useIndexOffset ? intervalIndex : 0);
        break;
    }

    // 拒绝 NaN / Inf，避免把无效值写入模型（需求 14 节）。
    if (qIsNaN(result) || qIsInf(result)) {
        value = 0.0;
        return false;
    }
    value = result;
    return true;
}

}  // namespace SequenceForwardingPolicy
