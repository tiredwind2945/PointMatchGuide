#include "projectdata/pointtypes.h"
#include "sequenceforwarding.h"

#include <QSet>

#include <QtGlobal>
#include <qmath.h>

#include <algorithm>
#include "projectdata/matching/gatewaynetworkpolicy.h"

bool SequenceForwardingItem::isGatewayNetworkAction() const
{
    return gatewayNetworkTarget(rcdReference).isValid();
}

void SequenceForwardingAcceptanceProgress::recordSuccessfulAttempt(
    const QString &action, const QString &value)
{
    const QString normalizedValue = value.trimmed();
    if (action == QLatin1String("YX_OFF")
        || (action == QLatin1String("YX_WRITE") && normalizedValue == QStringLiteral("分"))) {
        yxOffSucceeded = true;
    } else if (action == QLatin1String("YX_ON")
               || (action == QLatin1String("YX_WRITE")
                   && normalizedValue == QStringLiteral("合"))) {
        yxOnSucceeded = true;
    } else if (action == QLatin1String("YC_WRITE")) {
        ycSucceeded = true;
    }
}

bool SequenceForwardingAcceptanceProgress::isAccepted(int pointType) const
{
    if (pointType == PointType::YX)
        return yxOffSucceeded && yxOnSucceeded;
    if (pointType == PointType::YC)
        return ycSucceeded;
    return false;
}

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

SequenceForwardingManualSessionProgress SequenceForwardingPolicy::summarizeManualSession(
    const QVector<SequenceForwardingResultRecord> &results,
    const QVector<SequenceForwardingAttemptRecord> &attempts)
{
    SequenceForwardingManualSessionProgress summary;
    QSet<int> attemptedPoints;
    QHash<int, SequenceForwardingAcceptanceProgress> successfulValues;
    for (const auto &attempt : attempts) {
        if (attempt.rcdPointId <= 0)
            continue;
        attemptedPoints.insert(attempt.rcdPointId);
        ++summary.attemptCount;
        if (attempt.success) {
            successfulValues[attempt.rcdPointId]
                .recordSuccessfulAttempt(attempt.action, attempt.value);
        }
    }

    for (const auto &result : results) {
        SequenceForwardingManualTypeProgress *type = nullptr;
        if (result.pointType == PointType::YX)
            type = &summary.yx;
        else if (result.pointType == PointType::YC)
            type = &summary.yc;
        if (!type)
            continue;

        ++type->totalCount;
        if (attemptedPoints.contains(result.rcdPointId))
            ++type->attemptedCount;
        else
            ++type->unattemptedCount;
        if (result.pointType == PointType::YX) {
            const auto progress = successfulValues.value(result.rcdPointId);
            if (progress.yxOffSucceeded != progress.yxOnSucceeded)
                ++type->singleStateCount;
        }
    }
    return summary;
}

namespace SequenceForwardingPolicy {

QString formatYcValue(double value)
{
    // 页面输入最多 3 位小数且绝对值不超过 1e9，15 位有效数字足以保留业务精度；
    // 避免 max_digits10 把 179.1 之类的二进制浮点误差展开成长小数。
    return QString::number(value, 'g', 15);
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
    // Gate 网关监视点没有 SCD 叶子；其分/合值直接控制目标 IED 的 A/B 网通信。
    // 仍要求 RCD 核心映射行存在，以保持主站显示范围和运行记录的稳定关联。
    if (gatewayNetworkTarget(rcd.reference).isValid()) {
        if (pointType != PointType::YX || rcd.pointType != PointType::YX)
            return QString::fromLatin1(kCodeTypeMismatch);
        return mapping.id > 0 ? QString() : QString::fromLatin1(kCodeUnmapped);
    }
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

QString executabilityReason(const QString &code)
{
    if (code.isEmpty())
        return {};
    if (code == QLatin1String(kCodeUnmapped))
        return QStringLiteral("未建立 RCD 到 IEC 61850 点的映射");
    if (code == QLatin1String(kCodeMappingConflict))
        return QStringLiteral("映射冲突或映射信息不完整");
    if (code == QLatin1String(kCodeTypeMismatch))
        return QStringLiteral("RCD 与 IEC 61850 点类型不一致");
    if (code == QLatin1String(kCodeReferenceEmpty))
        return QStringLiteral("IEC 61850 Reference 为空");
    if (code == QLatin1String(kCodeDirectionUnsupported))
        return QStringLiteral("该点类型不支持顺序转发");
    if (code == QLatin1String(kCodeOrderInvalid))
        return QStringLiteral("RCD 类型内顺序无效");
    if (code == QLatin1String("SCD_POINT_MISSING"))
        return QStringLiteral("对应的 SCD 点不存在");
    if (code == QLatin1String("RCD_POINT_MISSING"))
        return QStringLiteral("无对应 RCD 点");
    return code;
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

bool initialManualYcValue(int pointNo, double ycValueOffset, double &value)
{
    const double candidate = double(pointNo) + ycValueOffset;
    if (qIsNaN(candidate) || qIsInf(candidate)) {
        value = 0.0;
        return false;
    }
    value = candidate;
    return true;
}

bool nextManualYcValue(double sentValue, double ycValueOffset, double &value)
{
    const double candidate = sentValue + ycValueOffset;
    if (qIsNaN(candidate) || qIsInf(candidate) || candidate == sentValue) {
        value = 0.0;
        return false;
    }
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

    // 主站点表只限定页面可见范围；先按点号排序，执行时仍使用行内关联的 RCD。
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
    return rows;
}

}  // namespace SequenceForwardingPolicy
