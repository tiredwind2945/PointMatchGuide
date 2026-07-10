#pragma once

#include "validate_types.h"
#include "parser/rcdparser.h"

/// RCD 文件合法性校核
class RcdValidator
{
public:
    explicit RcdValidator(const RcdParser &parser);

    /// 执行所有 RCD 校核规则
    void validate(ValidateResult &result);

private:
    void checkIoaDuplicate(ValidateResult &result);
    void checkIoaRange(ValidateResult &result);
    void checkRefFormat(ValidateResult &result);

    const RcdParser &m_parser;
};
