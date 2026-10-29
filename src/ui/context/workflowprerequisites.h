#pragma once

#include "pointmatch/common/core/projectmode.h"
#include <QSet>
#include <QStringList>
#include <QVariantList>

/// 页面准入只消费已提交的数据状态；通信、权限和任务执行仍由各用例检查。
struct WorkflowPrerequisites
{
    bool hasProject = false;
    QString mode;
    QSet<int> fileTypes;
    bool reportAvailable = false;
    bool validationCompleted = false;
    bool executionCompleted = false;
    bool reportExported = false;

    QVariantList navigation() const
    {
        const bool inputsReady = ProjectMode::isValid(mode)
            && (mode == QLatin1String(ProjectMode::kMasterStationSimulation) ? fileTypes.contains(4)
                : fileTypes.contains(1) && fileTypes.contains(2)
                    && fileTypes.contains(4));
        QStringList missing;
        if (ProjectMode::isValid(mode)) {
            if (mode != QLatin1String(ProjectMode::kMasterStationSimulation)) {
                if (!fileTypes.contains(1)) missing << QStringLiteral("SCD");
                if (!fileTypes.contains(2)) missing << QStringLiteral("RCD");
            }
            if (!fileTypes.contains(4)) missing << QStringLiteral("主站点表");
        }
        const QString inputReason = ProjectMode::isValid(mode)
            ? QStringLiteral("请先导入必需资料：%1。").arg(missing.join(QStringLiteral("、")))
            : QStringLiteral("请打开有效工程。");
        const auto step = [this](bool available, bool complete, const QString &reason) {
            return QVariantMap{{"available", hasProject && available}, {"complete", hasProject && available && complete},
                {"reason", !hasProject ? QStringLiteral("请先打开工程。") : available ? QString() : reason}};
        };
        return {QVariantMap{{"available", true}, {"complete", hasProject && inputsReady}, {"reason", QString()}},
            step(inputsReady, validationCompleted, inputReason),
            step(inputsReady, false, inputReason),
            step(inputsReady, executionCompleted, inputReason),
            step(inputsReady && reportAvailable, reportExported, inputsReady ? QStringLiteral("暂无可展示的报告数据或历史结果。") : inputReason)};
    }
};
