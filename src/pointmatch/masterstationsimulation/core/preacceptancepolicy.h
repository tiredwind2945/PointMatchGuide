#pragma once
#include "pointmatch/masterstationsimulation/store/preacceptancetypes.h"
struct PreAcceptanceComparison
{
    bool consistent = false;
    QString issue;
    QVector<PreAcceptanceEvent> samples;
};

class PreAcceptancePolicy final
{
public:
    static quint64 key(int type, quint32 ioa) { return (quint64(type) << 32) | ioa; }
    static QVariantList channels(const PreAcceptanceRun& run);
    static QString validateResume(const PreAcceptanceRun& frozen, const PreAcceptanceRun& current);
    static QString validateRun(const PreAcceptanceRun& run);
    static QString validateEvent(const PreAcceptanceRun& run, const PreAcceptanceEvent& event);
    // cutoff 是人工确认引用的事件序号；后续样本不能改变历史结论。
    static PreAcceptanceComparison compare(const PreAcceptanceRun& run,
        const QVector<PreAcceptanceEvent>& events, int type, quint32 ioa, int cutoff);
    static QString describe(const PreAcceptanceRun& run, const PreAcceptanceComparison& comparison);
    static QString validateBasis(const QVector<MasterPointRecord>& points, const QVariantList& files);
    static QString validateConfirmation(const PreAcceptanceRun& run,
        const QVector<PreAcceptanceEvent>& events, const PreAcceptanceConfirmation& confirmation);
};
