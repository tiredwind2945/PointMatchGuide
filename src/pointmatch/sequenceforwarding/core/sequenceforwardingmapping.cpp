#include "sequenceforwardingmapping.h"
#include "projectdata/pointtypes.h"
#include "projectdata/matching/refmatcher.h"
namespace SequenceForwardingMapping
{
const ScdPointRecord* findScdPoint(const QString& reference,
    const QHash<QString, ScdPointRecord>& scdByReference, bool allowStateLeafCompatibility)
{
    auto it = scdByReference.constFind(reference);
    if (it != scdByReference.constEnd())
        return &it.value();

    const QString normalized = RefMatcher::normalizeRcdRef(reference);
    if (normalized != reference)
    {
        it = scdByReference.constFind(normalized);
        if (it != scdByReference.constEnd())
            return &it.value();
    }

    const QString prefix = RefMatcher::extractLikePrefix(reference);
    if (!prefix.isEmpty())
    {
        const ScdPointRecord* firstMatch = nullptr;
        for (auto point = scdByReference.constBegin(); point != scdByReference.constEnd(); ++point)
        {
            if (point.value().reference.startsWith(prefix)
                && (!firstMatch || point.value().id < firstMatch->id))
            {
                // MappingStore 的 SCD 列表按 id 升序加载；前缀匹配保持同一确定性选择。
                firstMatch = &point.value();
            }
        }
        if (firstMatch)
            return firstMatch;
    }

    // 部分 RCD 使用 "$general"，而 SCD FCDA 默认以 "$stVal" 保存同一状态值。
    // 只替换最后一个叶子名，主路径（IED/LD/LN/FC/DO）仍必须按原规则匹配。
    if (allowStateLeafCompatibility)
    {
        const QString compatibleReference = RefMatcher::alternateStateLeafReference(reference);
        if (!compatibleReference.isEmpty())
            return findScdPoint(compatibleReference, scdByReference, false);
    }
    return nullptr;
}

bool usesMergedChild(const RcdPointRecord& rcd, const QHash<QString, ScdPointRecord>& scdByReference)
{
    return !rcd.selectedMergedReference.isEmpty() && findScdPoint(rcd.reference, scdByReference) == nullptr;
}

/// 合成信号在原始 DST/DTS 未命中时，以当前选中的叶子子信号替代该引用。
PointMappingRecord effectiveMapping(const RcdPointRecord& rcd, PointMappingRecord mapping,
    const QHash<QString, ScdPointRecord>& scdByReference)
{
    if (!usesMergedChild(rcd, scdByReference))
        return mapping;

    const ScdPointRecord* scd = findScdPoint(rcd.selectedMergedReference, scdByReference);
    if (!scd)
    {
        mapping.scdPointId = 0;
        mapping.scdReference.clear();
        mapping.scdPointType = PointType::Unknown;
        mapping.iedName.clear();
        return mapping;
    }

    mapping.scdPointId = scd->id;
    mapping.scdReference = scd->reference;
    mapping.scdPointType = scd->pointType;
    mapping.iedName = scd->iedName;
    return mapping;
}

}
