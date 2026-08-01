#include "validator_manager.h"
#include "scd_validator.h"
#include "rcd_validator.h"
#include "mapping_validator.h"
#include "pointtable_validator.h"
#include "cime_validator.h"

ValidatorManager::ValidatorManager()
{
}

void ValidatorManager::validateScd(const QVector<IEDInfo> &ieds,
                                    ValidateResult &result)
{
    ScdValidator validator(ieds);
    validator.validate(result);
}

void ValidatorManager::validateRcd(const RcdParser &rcdParser,
                                    ValidateResult &result)
{
    RcdValidator validator(rcdParser);
    validator.validate(result);
}

void ValidatorManager::validateMapping(const QVector<IEDInfo> &ieds,
                                        const RcdParser &rcdParser,
                                        ValidateResult &result)
{
    MappingValidator validator(ieds, rcdParser);
    validator.validate(result);
}

void ValidatorManager::validatePointTable(const QString &filePath,
                                           ValidateResult &result)
{
    PointTableValidator validator(filePath);
    validator.validate(result);
}

void ValidatorManager::validateCime(const CIMEParser &parser,
                                    ValidateResult &result)
{
    CimeValidator validator(parser);
    validator.validate(result);
}

void ValidatorManager::validateAll(const QVector<IEDInfo> &ieds,
                                    const RcdParser &rcdParser,
                                    ValidateResult &result)
{
    result.clear();
    validateScd(ieds, result);
    validateRcd(rcdParser, result);
    validateMapping(ieds, rcdParser, result);
}
