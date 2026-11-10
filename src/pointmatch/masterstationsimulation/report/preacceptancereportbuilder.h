#pragma once
#include "report/reporttypes.h"
#include "pointmatch/masterstationsimulation/store/preacceptancetypes.h"
class PreAcceptanceReportBuilder final
{
public:
    static ReportData build(const QString& projectName, const PreAcceptanceRun& run,
        const QVector<PreAcceptanceEvent>& events, const QVector<PreAcceptanceConfirmation>& confirmations);
    /// 0 为完整批次，1/2 分别为遥信/遥测；过程审计保留完整批次。
    static QString selectReportType(ReportData& data, int scope);
};
