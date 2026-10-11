#include "sequenceforwardingmapping.h"
#include "projectdata/pointtypes.h"
#include "projectdata/matching/refmatcher.h"
#include <algorithm>
namespace SequenceForwardingMapping
{
ScdIndex::ScdIndex(const QHash<QString, ScdPointRecord>& points)
{
    m_points.reserve(points.size());
    for (auto it = points.cbegin(); it != points.cend(); ++it)
        m_points.append({it.key(), it.value()});
    std::stable_sort(m_points.begin(), m_points.end(), [](const Entry& a, const Entry& b) {
        return a.point.reference < b.point.reference;
    });
    for (qsizetype i = 0; i < m_points.size(); ++i)
        m_exact.insert(m_points[i].key, int(i));
}

int ScdIndex::findPrefix(const QString& prefix) const
{
    if (prefix.isEmpty()) return -1;
    const auto cached = m_prefixes.constFind(prefix);
    if (cached != m_prefixes.cend()) return cached.value();
    const auto begin = std::lower_bound(m_points.cbegin(), m_points.cend(), prefix,
        [](const Entry& entry, const QString& value) { return entry.point.reference < value; });
    int match = -1;
    for (auto it = begin; it != m_points.cend() && it->point.reference.startsWith(prefix); ++it) {
        if (match < 0 || it->point.id < m_points[match].point.id)
            match = int(it - m_points.cbegin());
    }
    // Keep the smallest ID selection of the original scan, including partial prefixes.
    m_prefixes.insert(prefix, match);
    return match;
}

int ScdIndex::findIndex(const QString& reference, bool allowStateLeafCompatibility) const
{
    int match = m_exact.value(reference, -1);
    if (match >= 0) return match;
    match = m_exact.value(RefMatcher::normalizeRcdRef(reference), -1);
    if (match >= 0) return match;
    match = findPrefix(RefMatcher::extractLikePrefix(reference));
    if (match >= 0) return match;
    if (allowStateLeafCompatibility) {
        const auto alternate = RefMatcher::alternateStateLeafReference(reference);
        if (!alternate.isEmpty()) return findIndex(alternate, false);
    }
    return -1;
}

const ScdPointRecord* ScdIndex::find(const QString& reference) const
{
    auto cached = m_matches.constFind(reference);
    const int match = cached == m_matches.cend() ? findIndex(reference, true) : cached.value();
    if (cached == m_matches.cend()) m_matches.insert(reference, match);
    return match < 0 ? nullptr : &m_points[match].point;
}

bool usesMergedChild(const RcdPointRecord& rcd, const ScdIndex& scdByReference)
{
    return !rcd.selectedMergedReference.isEmpty() && scdByReference.find(rcd.reference) == nullptr;
}

/// 合成信号在原始 DST/DTS 未命中时，以当前选中的叶子子信号替代该引用。
PointMappingRecord effectiveMapping(const RcdPointRecord& rcd, PointMappingRecord mapping,
    const ScdIndex& scdByReference)
{
    if (!usesMergedChild(rcd, scdByReference))
        return mapping;

    const ScdPointRecord* scd = scdByReference.find(rcd.selectedMergedReference);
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
