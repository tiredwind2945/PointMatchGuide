#pragma once
#include "report/reporttypes.h"
#include "pointmatch/masterstationsimulation/store/preacceptancetypes.h"
class PreAcceptanceReportBuilder final
{
public:
    static ReportData build(const QString& projectName, const PreAcceptanceRun& run,
        const QVector<PreAcceptanceEvent>& events, const QVector<PreAcceptanceConfirmation>& confirmations);
};
