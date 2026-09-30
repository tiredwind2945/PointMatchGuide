#pragma once
#include "report/reporttypes.h"
struct PointMatchReportSnapshot {
    ReportData data;
    QString directory, error;
};
class PointMatchReportReader {
public:
    static PointMatchReportSnapshot read(const QString &directory);
};
