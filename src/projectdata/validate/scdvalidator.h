#pragma once

#include "validatetypes.h"
#include "integration/powercomm/dataparsers.h"

/// SCD 文件合法性校核
class ScdValidator
{
public:
    explicit ScdValidator(const QVector<IEDInfo> &ieds);

    /// 执行所有 SCD 校核规则
    void validate(ValidateResult &result);

private:
    void checkIedNameDuplicate(ValidateResult &result);
    void checkIedIpDuplicate(ValidateResult &result);
    void checkAccessPoint(ValidateResult &result);
    void checkReferenceDuplicate(ValidateResult &result);
    void checkFcValid(ValidateResult &result);

    const QVector<IEDInfo> &m_ieds;
};
