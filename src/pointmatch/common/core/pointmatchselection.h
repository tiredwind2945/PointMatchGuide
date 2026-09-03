#pragma once

#include "store/pointdata/pointdatarecords.h"

#include <QSet>
#include <QVector>

/// 按界面勾选的 mappingId 选择映射，保持数据库点表顺序并自动去重。
inline QVector<PointMappingRecord> selectPointMappings(
    const QVector<PointMappingRecord> &mappings, const QVector<int> &mappingIds)
{
    const QSet<int> requested(mappingIds.cbegin(), mappingIds.cend());
    QVector<PointMappingRecord> selected;
    selected.reserve(qMin(mappings.size(), requested.size()));
    for (const auto &mapping : mappings) {
        if (mapping.id > 0 && requested.contains(mapping.id))
            selected.append(mapping);
    }
    return selected;
}
