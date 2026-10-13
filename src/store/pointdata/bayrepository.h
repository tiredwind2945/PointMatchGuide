#pragma once
#include "bayrecords.h"

/// Task-local reads/writes of the current engineering bay definitions.
class BayRepository final
{
public:
    static BaySnapshot read(const QString &directory, BayPointSource source);
    static BayWriteResult create(const QString &directory, const QString &fullName);
    // bayId=0 removes explicit assignments. Point import invalidates old IDs by FK cascade.
    static QString assign(const QString &directory, BayPointSource source,
        const QVector<int> &pointIds, int bayId);
};
