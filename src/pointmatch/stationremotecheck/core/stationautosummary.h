#pragma once
#include "backendverificationtypes.h"
#include <QVariantList>
#include <QHash>

struct StationAutoRow {
    PointMappingRecord mapping;
    QString localStatus = QStringLiteral("UNTESTED");
    QString sent, received, backendStatus, reason, status = QStringLiteral("UNTESTED");
    QString time, detail;
    QString mappingStatus, mappingReason, childName, automaticSummary, backendSummary;
    QVariantList choices;
    int choice = -1, childMemberId = 0;
    bool choiceEnabled = false;
    QString readinessReason, frozenBlockReason, displayFailureSummary;
    bool interruptedBeforeDispatch = false;
};
namespace StationAutoSummary {
QVector<StationAutoRow> rows(const BackendVerificationSnapshot &snapshot);
QHash<int,QString> mappingErrors(const BackendVerificationContext &context);
// Partial projections must retain ambiguity diagnostics from the entire run.
QVector<StationAutoRow> rows(const BackendVerificationSnapshot &snapshot, const QHash<int,QString> &mappingErrors);
bool completed(const BackendVerificationSnapshot &snapshot);
}
