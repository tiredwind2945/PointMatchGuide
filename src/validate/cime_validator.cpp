#include "cime_validator.h"

#include <QSet>

CimeValidator::CimeValidator(const CIMEParser &parser)
    : m_parser(parser)
{
}

void CimeValidator::validate(ValidateResult &result)
{
    checkSubstation(result);
    checkPointDuplicate(result);
    checkEmptyName(result);
}

// 规则 CIME001~003：变电站结构与基本字段
void CimeValidator::checkSubstation(ValidateResult &result)
{
    const auto &subs = m_parser.substations();
    if (subs.isEmpty()) {
        result.addError("CIME", "CIME001", "未解析到变电站",
            "CIME 文件中未找到任何 <Substation> 节点，请检查文件内容。");
        return;
    }

    for (auto it = subs.constBegin(); it != subs.constEnd(); ++it) {
        const Substation &sub = it.value();
        if (sub.name.trimmed().isEmpty()) {
            result.addWarning("CIME", "CIME002", "变电站名称缺失",
                QString("变电站 mRID=%1 的 name 为空").arg(sub.mRID), sub.pathName);
        }
        if (sub.yxPoints.isEmpty() && sub.ycPoints.isEmpty()) {
            result.addWarning("CIME", "CIME003", "变电站无测点",
                QString("变电站 %1 未解析到任何遥信/遥测点").arg(sub.name), sub.pathName);
        }
    }
}

// 规则 CIME004：同一变电站内测点 mRID 重复
void CimeValidator::checkPointDuplicate(ValidateResult &result)
{
    const auto &subs = m_parser.substations();
    for (auto it = subs.constBegin(); it != subs.constEnd(); ++it) {
        const Substation &sub = it.value();
        QSet<QString> seen;

        const auto checkList = [&](const QList<FesPoint> &pts, const QString &type) {
            for (const auto &pt : pts) {
                if (pt.mRID.trimmed().isEmpty())
                    continue;
                if (seen.contains(pt.mRID)) {
                    result.addError("CIME", "CIME004", "测点 mRID 重复",
                        QString("变电站 %1 内重复的 %2 测点 mRID=%3").arg(sub.name, type, pt.mRID));
                }
                seen.insert(pt.mRID);
            }
        };

        checkList(sub.yxPoints, "遥信");
        checkList(sub.ycPoints, "遥测");
    }
}

// 规则 CIME005：测点名称缺失
void CimeValidator::checkEmptyName(ValidateResult &result)
{
    const auto &subs = m_parser.substations();
    for (auto it = subs.constBegin(); it != subs.constEnd(); ++it) {
        const Substation &sub = it.value();

        const auto checkList = [&](const QList<FesPoint> &pts, const QString &type) {
            for (const auto &pt : pts) {
                if (pt.name.trimmed().isEmpty()) {
                    result.addWarning("CIME", "CIME005", "测点名称缺失",
                        QString("变电站 %1 存在名称为空的 %2 测点（mRID=%3）")
                            .arg(sub.name, type, pt.mRID),
                        pt.mRID);
                }
            }
        };

        checkList(sub.yxPoints, "遥信");
        checkList(sub.ycPoints, "遥测");
    }
}
