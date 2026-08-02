#pragma once

#include "validate_types.h"
#include "parser/xlsxparser.h"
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
    void checkControlTable(ValidateResult &result);
    void checkControlDuplicate(ValidateResult &result);
    void checkControlEmptySignal(ValidateResult &result);

    const QString &m_filePath;
    QList<XlsxPointEx> m_yxCache;  // 遥信缓存
    QList<XlsxPointEx> m_ycCache;  // 遥测缓存
    QList<XlsxPointEx> m_ykCache;  // 遥控缓存
    bool m_parsed = false;
};
