#pragma once
#include "pointmatch/masterstationsimulation/store/preacceptancetypes.h"
class PreAcceptancePolicy final
{
public:
    static quint64 key(int type, quint32 ioa) { return (quint64(type) << 32) | ioa; }
    static QString validateBasis(const QVector<MasterPointRecord>& points, const QVariantList& files);
    static QString validateConfirmation(const PreAcceptanceRun& run,
        const QVector<PreAcceptanceEvent>& events, const PreAcceptanceConfirmation& confirmation);
};
