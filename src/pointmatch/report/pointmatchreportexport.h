#pragma once
#include "report/reporttypes.h"
#include "pointmatchreportreader.h"
#include "store/metadata/metadatatypes.h"
struct PointMatchReportExportResult { QString path, reportId, error; };
class PointMatchReportExport {
public:
    static PointMatchReportExportResult write(ReportData data,const QString &destination,const QString &configPath);
    static QString verify(const QString &path,const QString &configPath);
private:
    friend class ReportPageState;
    static PointMatchReportExportResult writeSnapshotForUser(PointMatchReportSnapshot snapshot,const QString &destination,const QString &configPath,const UserInfo &user);
    static PointMatchReportExportResult writeForUser(ReportData data,const QString &destination,const QString &configPath,const UserInfo &user);
};
