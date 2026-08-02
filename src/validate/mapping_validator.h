#pragma once

#include "validate_types.h"
#include "parser/scdparser.h"
#include "parser/rcdparser.h"

/// SCD 与 RCD 一致性校核（核心）
class MappingValidator
{
public:
    MappingValidator(const QVector<IEDInfo> &ieds,
                     const RcdParser &rcdParser);

    /// 执行所有一致性校核规则
    void validate(ValidateResult &result);

private:
    // Rule001: IED 是否存在
    void checkIedExist(ValidateResult &result);
    // Rule004: Reference 是否存在
    void checkReferenceExist(ValidateResult &result);
    // Rule005: FC 是否一致
    void checkFcConsistency(ValidateResult &result);
    // Rule008: IOA 是否唯一
    void checkIoaUnique(ValidateResult &result);
    // Rule009: 孤儿点（RCD 有但 SCD 无）
    void checkOrphanPoints(ValidateResult &result);
    // Rule010: 未配置点（SCD 有但 RCD 无）
    void checkUnconfiguredPoints(ValidateResult &result);

    const QVector<IEDInfo> &m_ieds;
    const RcdParser &m_rcdParser;

    // 构建 SCD 所有 reference 集合
    QSet<QString> buildScdReferences() const;
    // 构建 RCD 所有 reference 集合
    QSet<QString> buildRcdReferences() const;

    /// 归一化 RCD 引用（第 3 个 $ 之后的 $ 替换为 .，与自动映射策略一致）
    QString normalizeRef(const QString &ref) const;

    /// RCD 引用是否在 SCD 中存在（先精确、再归一化后精确）
    bool isScdMatched(const QSet<QString> &scdRefs, const QString &rcdRef) const;
};
