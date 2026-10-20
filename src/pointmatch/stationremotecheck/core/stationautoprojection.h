#pragma once
#include "stationautosummary.h"
#include <QSet>

// Index immutable run evidence so live updates only project the affected points.
class StationAutoProjection final
{
public:
    void reset(const BackendVerificationSnapshot &snapshot);
    QVector<StationAutoRow> rows() const;
    QVector<StationAutoRow> appendResults(const QVector<BackendLifecycleEvent> &events);
    QVector<StationAutoRow> appendCapture(const QVector<MasterStationYxEvent> &events, const QString &state);

private:
    QVector<StationAutoRow> rows(const QSet<int> &ids) const;
    QSet<int> indexResults(const QVector<BackendLifecycleEvent> &events);
    QSet<int> indexCapture(const QVector<MasterStationYxEvent> &events);
    BackendVerificationSnapshot m_metadata;
    QHash<int,PointMappingRecord> m_mappings;
    QHash<int,QJsonObject> m_plans;
    QHash<int,QString> m_mappingErrors;
    QHash<int,QVector<BackendLifecycleEvent>> m_lifecycle;
    QHash<int,QVector<MasterStationYxEvent>> m_capture;
    QHash<int,QVector<BackendVerifyResult>> m_results;
    QHash<int,QSet<int>> m_idsByIoa;
};
