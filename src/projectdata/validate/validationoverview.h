#pragma once

#include <QString>
#include "coherencecheckworker.h"

/// 校验总览的一致性统计结果。
///
/// 每次 addRole 对应一个 RCD 核心点；该类型不依赖界面筛选状态。
struct ValidationOverviewStats
{
    int total = 0;
    int matched = 0;
    int unmatched = 0;
    int manual = 0;
    int synthetic = 0;
    int gateway = 0; // 已验证监视IED，不作为普通点匹配通过
    int similar = 0;
    int suspect = 0;
    int different = 0;

    /// 记录一个一致性校验角色；未知或空角色只计入总数。
    void addStatus(CoherenceRowResult::Status status)
    {
        ++total;
        if (status == CoherenceRowResult::Status::Pass) {
            ++matched;
            ++similar;
        } else if (status == CoherenceRowResult::Status::Manual) {
            ++matched;
            ++manual;
        } else if (status == CoherenceRowResult::Status::Synthetic) {
            ++synthetic;
        } else if (status == CoherenceRowResult::Status::Gateway) {
            ++gateway;
        } else if (status == CoherenceRowResult::Status::Suspect) {
            ++unmatched;
            ++suspect;
        } else if (status == CoherenceRowResult::Status::Different) {
            ++unmatched;
            ++different;
        }
    }
};

/// 返回首个非空值，否则返回统一占位符。
inline QString overviewDisplayValue(const QString &primary,
                                    const QString &fallback = QString())
{
    const QString preferred = primary.trimmed();
    if (!preferred.isEmpty())
        return preferred;
    const QString alternative = fallback.trimmed();
    return alternative.isEmpty() ? QStringLiteral("—") : alternative;
}
