#pragma once

#include "validatetypes.h"
#include "integration/powercomm/dataparsers.h"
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

    QString m_filePath; // 持有路径快照，不引用调用方临时字符串。
    QString m_parseError;
    QList<XlsxPoint> m_yxCache;  // 遥信缓存
    QList<XlsxPoint> m_ycCache;  // 遥测缓存
    bool m_parsed = false;
};
