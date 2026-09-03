#pragma once

#include "validatetypes.h"
#include "integration/powercomm/dataparsers.h"

/// CIME 文件合法性校核
///
/// 校验内容：是否解析到变电站、变电站基本字段、测点 mRID 唯一性、测点名称完整性。
class CimeValidator
{
public:
    explicit CimeValidator(const CIMEParser &parser);

    /// 执行所有 CIME 校核规则
    void validate(ValidateResult &result);

private:
    // CIME001/002/003: 变电站结构与基本字段
    void checkSubstation(ValidateResult &result);
    // CIME004: 同一变电站内测点 mRID 重复
    void checkPointDuplicate(ValidateResult &result);
    // CIME005: 测点名称缺失
    void checkEmptyName(ValidateResult &result);

    const CIMEParser &m_parser;
};
