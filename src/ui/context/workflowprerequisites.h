#pragma once

#include "pointmatch/common/core/projectmode.h"
#include <QSet>
#include <QVariantList>

/// 页面准入只消费已提交的数据状态；通信、权限和任务执行仍由各用例检查。
struct WorkflowPrerequisites
{
    bool hasProject = false;
    QString mode;
    QSet<int> fileTypes;
    bool simulationAvailable = false;
    bool reportAvailable = false;
    bool validationCompleted = false;
    bool executionCompleted = false;
    bool reportExported = false;

    QVariantList navigation() const
    {
        QString simulationReason;
        if (mode == QLatin1String(ProjectMode::kMasterStationSimulation))
            simulationReason = fileTypes.contains(4) ? QStringLiteral("主站点表没有有效点位，请重新导入。")
                                                    : QStringLiteral("请先导入主站点表。");
        else if (!ProjectMode::isValid(mode))
            simulationReason = QStringLiteral("工程模式不支持对点，请打开有效工程。");
        else if (!fileTypes.contains(1) || !fileTypes.contains(2))
            simulationReason = QStringLiteral("请先导入 SCD 和 RCD 文件。");
        else if (mode != QLatin1String(ProjectMode::kStationRemoteCheck) && !fileTypes.contains(4))
            simulationReason = QStringLiteral("请先导入主站点表。");
        else if (!simulationAvailable)
            simulationReason = mode == QLatin1String(ProjectMode::kMasterStationPointMatch)
                ? QStringLiteral("主站点表没有有效点位，请检查导入结果。")
                : QStringLiteral("尚无可执行映射；请在静态校验页检查并维护关联。");
        const bool inputsReady = ProjectMode::isValid(mode)
            && (mode == QLatin1String(ProjectMode::kMasterStationSimulation) ? fileTypes.contains(4)
                : fileTypes.contains(1) && fileTypes.contains(2)
                    && (mode == QLatin1String(ProjectMode::kStationRemoteCheck) || fileTypes.contains(4)));
        const bool simulationReady = inputsReady && simulationAvailable;
        const auto step = [this](bool available, bool complete, const QString &reason) {
            return QVariantMap{{"available", hasProject && available}, {"complete", hasProject && available && complete},
                {"reason", !hasProject ? QStringLiteral("请先打开工程。") : available ? QString() : reason}};
        };
        return {QVariantMap{{"available", true}, {"complete", hasProject && inputsReady}, {"reason", QString()}},
            step(!fileTypes.isEmpty(), validationCompleted, QStringLiteral("请先成功导入至少一个工程文件。")),
            step(ProjectMode::isValid(mode), false, QStringLiteral("请打开支持通信的工程。")),
            step(simulationReady, executionCompleted, simulationReason),
            step(reportAvailable, reportExported, QStringLiteral("暂无可展示的报告数据或历史结果。"))};
    }
};
