#pragma once

#include "validatetypes.h"
#include "integration/powercomm/dataparsers.h"

/// SCD 与 RCD 一致性校核（核心）
class MappingValidator
{
public:
    MappingValidator(const QVector<IEDInfo> &ieds,
                     const RcdParser &rcdParser);

    /// 执行所有一致性校核规则
    void validate(ValidateResult &result);

private:
    // Rule008: IOA 是否唯一
    void checkIoaUnique(ValidateResult &result);

    const QVector<IEDInfo> &m_ieds;
    const RcdParser &m_rcdParser;

};
