#pragma once

#include "projectdata/matching/refmatcher.h"
#include "validatetypes.h"

/// 文件校验与一致性页面共用的单个 RCD 点引用结果，无 UI/数据库依赖。
struct SignalReferenceResult
{
    RefMatcher::SignalKind kind = RefMatcher::SignalKind::Unknown;
    QVector<ValidateItem> issues;
    QString matchedReference;  // 普通点的唯一完整 SCD 引用
    QSet<QString> coveredReferences; // 包含合成点子信号的规范引用
    bool valid() const { return issues.isEmpty(); }
};

/// 合成表达式由 PowerComm::Data 展开；此处只校验叶子引用，不计算公式。
SignalReferenceResult checkSignalReference(const RefMatcher::Index &index,
                                          const QString &reference, int pointType,
                                          const QStringList &mergedReferences = {},
                                          const QStringList &mergedErrors = {});
