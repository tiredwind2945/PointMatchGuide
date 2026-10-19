#pragma once
#include "backendverificationtypes.h"

struct StationAutoRow {
    PointMappingRecord mapping;
    QString localStatus = QStringLiteral("UNTESTED");
    QString sent, received, backendStatus, reason, status = QStringLiteral("UNTESTED");
    QString time, detail;
};
namespace StationAutoSummary {
QVector<StationAutoRow> rows(const BackendVerificationSnapshot &snapshot);
bool completed(const BackendVerificationSnapshot &snapshot);
}
