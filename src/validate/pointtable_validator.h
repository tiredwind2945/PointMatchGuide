#pragma once

#include "validate_types.h"
#include <QString>

/// 主站点表（Excel）合法性校核
class PointTableValidator
{
public:
    explicit PointTableValidator(const QString &filePath);

    /// 执行所有校核规则
    void validate(ValidateResult &result);

private:
    void checkFileExists(ValidateResult &result);
    void checkSheetExists(ValidateResult &result, bool isYX);
    void checkColumnMapping(ValidateResult &result, bool isYX);
    void checkPointDuplicate(ValidateResult &result, bool isYX);
    void checkEmptySignal(ValidateResult &result, bool isYX);
    void checkPointRange(ValidateResult &result, bool isYX);

    const QString &m_filePath;
};
