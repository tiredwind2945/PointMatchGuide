#pragma once
#include "report/tablereportwriter.h"
#include "store/metadata/metadatatypes.h"

// Publishes an immutable static-validation/comparison snapshot with local audit evidence.
class StaticReportExport final
{
public:
    static QString write(TableReport report, const QString &path,
                         const QString &configPath, const UserInfo &user = {});
};
