#pragma once
#include "store/pointdata/pointdatarecords.h"
#include <QHash>
namespace SequenceForwardingMapping
{
// Owns one immutable snapshot; cached matches remain valid until the index is replaced.
class ScdIndex
{
public:
    ScdIndex() = default;
    explicit ScdIndex(const QHash<QString, ScdPointRecord>& points);
    const ScdPointRecord* find(const QString& reference) const;

private:
    struct Entry { QString key; ScdPointRecord point; };
    int findIndex(const QString& reference, bool allowStateLeafCompatibility) const;
    int findPrefix(const QString& prefix) const;
    QVector<Entry> m_points;
    QHash<QString, int> m_exact;
    mutable QHash<QString, int> m_matches, m_prefixes;
};
bool usesMergedChild(const RcdPointRecord& rcd, const ScdIndex& points);
PointMappingRecord effectiveMapping(
    const RcdPointRecord& rcd, PointMappingRecord mapping, const ScdIndex& points);
}
