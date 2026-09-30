#pragma once
#include "reporttypes.h"
class ReportExcelWriter {
public:
    static bool write(const ReportData &data,const QString &path,QString *error=nullptr);
};
