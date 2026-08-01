#pragma once

#include "validate_types.h"
#include "parser/scdparser.h"
#include "parser/rcdparser.h"
#include "parser/cimeparser.h"

/// 校核管理器 - 统一调度所有 Validator
class ValidatorManager
{
public:
    ValidatorManager();

    /// 执行 SCD 合法性校核
    void validateScd(const QVector<IEDInfo> &ieds, ValidateResult &result);

    /// 执行 RCD 合法性校核
    void validateRcd(const RcdParser &rcdParser, ValidateResult &result);

    /// 执行 SCD ↔ RCD 一致性校核
    void validateMapping(const QVector<IEDInfo> &ieds,
                         const RcdParser &rcdParser,
                         ValidateResult &result);

    /// 执行主站点表合法性校核
    void validatePointTable(const QString &filePath, ValidateResult &result);

    /// 执行 CIME 合法性校核
    void validateCime(const CIMEParser &parser, ValidateResult &result);

    /// 执行全部校核（SCD + RCD + Mapping）
    void validateAll(const QVector<IEDInfo> &ieds,
                     const RcdParser &rcdParser,
                     ValidateResult &result);
};
