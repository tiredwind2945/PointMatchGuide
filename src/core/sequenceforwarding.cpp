#include "sequenceforwarding.h"

#include <QSet>

#include <QtGlobal>
#include <qmath.h>

#include <algorithm>
#include <limits>

QString SequenceForwardingPolicy::resultStatusText(const QString &status)
{
    if (status == QLatin1String("COMPLETED")) return QStringLiteral("已完成");
    if (status == QLatin1String("PENDING")) return QStringLiteral("未执行");
    if (status == QLatin1String("IN_PROGRESS")) return QStringLiteral("执行中");
    if (status == QLatin1String("PARTIAL")) return QStringLiteral("部分完成");
    if (status == QLatin1String("UNKNOWN")) return QStringLiteral("结果未知");
    return QStringLiteral("失败");
}

SequenceForwardingRunRecord SequenceForwardingPolicy::summarizeResults(
    SequenceForwardingRunRecord run, const QVector<SequenceForwardingResultRecord> &results)
{
    run.processedCount = run.succeededCount = run.failedCount = 0;
    for (const auto &result : results) {
        if (result.status == QLatin1String("PENDING") || result.status == QLatin1String("IN_PROGRESS"))
            continue;
        ++run.processedCount;
        if (result.status == QLatin1String("COMPLETED"))
            ++run.succeededCount;
        else
            ++run.failedCount;
    }
    return run;
}

namespace SequenceForwardingPolicy {

QString formatYcValue(double value)
{
    return QString::number(value, 'g', std::numeric_limits<double>::max_digits10);
}

bool restoredSelection(int rcdPointId, bool executable,
                       const QHash<int, bool> &previous, bool firstLoad)
{
    return rcdPointId > 0 && executable && previous.value(rcdPointId, firstLoad);
}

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
    // 人工映射缺少任一端点属于不完整配置，应明确提示冲突而非误报未映射。
    const bool mappingConflict = mapping.mappingStatus == QStringLiteral("MANUAL")
        && (mapping.id <= 0 || mapping.scdPointId <= 0);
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

bool ycTestValue(const SequenceForwardingConfig &config, int pointNo, double &value)
{
    const double result = pointNo + config.ycValueOffset;

    // 拒绝 NaN / Inf，避免把无效值写入模型（需求 14 节）。
    if (qIsNaN(result) || qIsInf(result)) {
        value = 0.0;
        return false;
    }
    value = result;
    return true;
}

bool manualYxValue(const QVariant &configuredValue, bool &value)
{
    if (!configuredValue.isValid() || configuredValue.type() != QVariant::Bool)
        return false;
    value = configuredValue.toBool();
    return true;
}

bool manualYcValue(const QVariant &configuredValue, double &value)
{
    bool ok = false;
    const double candidate = configuredValue.toDouble(&ok);
    if (!ok || qIsNaN(candidate) || qIsInf(candidate))
        return false;
    value = candidate;
    return true;
}

QVector<SequenceForwardingRow> buildTaskRows(int pointType,
    const QVector<RcdPointRecord> &rcdPoints,
    const QVector<MasterPointRecord> &masterPoints,
    const QVector<PointMappingRecord> &mappings)
{
    QHash<int, RcdPointRecord> rcdById;
    for (const auto &rcd : rcdPoints)
        rcdById.insert(rcd.id, rcd);
    // 每个主站点取第一条带有 RCD 的映射作为对应关系；未建立映射则只有主站行。
    QHash<int, int> rcdByMasterPointId;
    for (const auto &mapping : mappings) {
        if (mapping.masterPointId <= 0 || mapping.rcdPointId <= 0)
            continue;
        if (!rcdByMasterPointId.contains(mapping.masterPointId))
            rcdByMasterPointId.insert(mapping.masterPointId, mapping.rcdPointId);
    }

    // 主站点表输入顺序不具契约性；先按点号排好，保证“谁保留 RCD”确定。
    auto sortedMasters = masterPoints;
    std::stable_sort(sortedMasters.begin(), sortedMasters.end(),
        [](const MasterPointRecord &left, const MasterPointRecord &right) {
            return left.masterPointNo < right.masterPointNo;
        });
    QVector<SequenceForwardingRow> rows;
    QSet<int> coveredRcdIds;
    for (const auto &mp : sortedMasters) {
        if (mp.pointType != pointType)
            continue;
        SequenceForwardingRow row;
        row.masterPointId = mp.id;
        row.masterPointNo = mp.masterPointNo;
        const int rcdId = rcdByMasterPointId.value(mp.id, 0);
        const auto rcdIt = rcdById.constFind(rcdId);
        // 同一 RCD 只归属一个主站行，避免重复执行（数据异常时第二个主站退化为参考行）。
        if (rcdId > 0 && !coveredRcdIds.contains(rcdId)
            && rcdIt != rcdById.constEnd() && rcdIt->pointType == pointType) {
            row.rcdPointId = rcdId;
            coveredRcdIds.insert(rcdId);
        }
        rows.append(row);
    }
    // RCD 中无主站对应归属的点仍保留显示，保证“页面必须保留全部 RCD 点”。
    for (const auto &rcd : rcdPoints) {
        if (rcd.pointType != pointType || coveredRcdIds.contains(rcd.id))
            continue;
        SequenceForwardingRow row;
        row.rcdPointId = rcd.id;
        rows.append(row);
    }
    // 主站行为主并按点号升序；RCD 兜底行排在其后。
    std::stable_sort(rows.begin(), rows.end(),
        [](const SequenceForwardingRow &left, const SequenceForwardingRow &right) {
            if ((left.masterPointId > 0) != (right.masterPointId > 0))
                return left.masterPointId > 0;
            if (left.masterPointId > 0)
                return left.masterPointNo < right.masterPointNo;
            return left.rcdPointId < right.rcdPointId;
        });
    return rows;
}

}  // namespace SequenceForwardingPolicy
