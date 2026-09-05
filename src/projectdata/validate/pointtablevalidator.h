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
    void checkSheetExists(ValidateResult &result, const QString &type,
                          const QList<XlsxPoint> &points, bool required);
    void checkColumnMapping(ValidateResult &result, const QString &type,
                            const QList<XlsxPoint> &points);
    void checkPointDuplicate(ValidateResult &result, const QString &type,
                             const QList<XlsxPoint> &points);
    void checkEmptySignal(ValidateResult &result, const QString &type,
                          const QList<XlsxPoint> &points);
    void checkPointRange(ValidateResult &result, const QString &type,
                         const QList<XlsxPoint> &points);
    void checkParserDiagnostics(ValidateResult &result, const QString &type,
                                const XlsxSheetImportInfo &info);

    QString m_filePath; // 持有路径快照，不引用调用方临时字符串。
    QString m_parseError;
    QList<XlsxPoint> m_yxCache;  // 遥信缓存
    QList<XlsxPoint> m_ycCache;  // 遥测缓存
    QList<XlsxPoint> m_ykCache;  // 遥控缓存（工作表可选，存在时执行完整校验）
    XlsxSheetImportInfo m_yxInfo;
    XlsxSheetImportInfo m_ycInfo;
    XlsxSheetImportInfo m_ykInfo;
    bool m_parsed = false;
};
