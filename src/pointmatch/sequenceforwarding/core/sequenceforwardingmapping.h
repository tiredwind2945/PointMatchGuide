#pragma once
#include "store/pointdata/pointdatarecords.h"
#include <QHash>
namespace SequenceForwardingMapping
{
const ScdPointRecord* findScdPoint(const QString& reference, const QHash<QString, ScdPointRecord>& points,
    bool allowStateLeafCompatibility = true);
bool usesMergedChild(const RcdPointRecord& rcd, const QHash<QString, ScdPointRecord>& points);
PointMappingRecord effectiveMapping(
    const RcdPointRecord& rcd, PointMappingRecord mapping, const QHash<QString, ScdPointRecord>& points);
}
