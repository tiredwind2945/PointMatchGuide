#pragma once
#include "backendverificationtypes.h"
#include <QVariantList>

struct StationAutoRow {
    PointMappingRecord mapping;
    QString localStatus = QStringLiteral("UNTESTED");
    QString sent, received, backendStatus, reason, status = QStringLiteral("UNTESTED");
    QString time, detail;
    QString mappingStatus, mappingReason, childName, automaticSummary, backendSummary;
    QVariantList choices;
    int choice = -1, childMemberId = 0;
    bool choiceEnabled = false;
    QString readinessReason;
};
namespace StationAutoSummary {
QVector<StationAutoRow> rows(const BackendVerificationSnapshot &snapshot);
bool completed(const BackendVerificationSnapshot &snapshot);
}
