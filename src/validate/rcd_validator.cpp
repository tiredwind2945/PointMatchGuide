#include "rcd_validator.h"
#include <QSet>
#include <QRegularExpression>
#include <QDebug>

RcdValidator::RcdValidator(const RcdParser &parser)
    : m_parser(parser)
{
}

void RcdValidator::validate(ValidateResult &result)
{
    auto yxList = m_parser.yxList();
    auto ycList = m_parser.ycList();

    qDebug() << "[RcdValidator] YX:" << yxList.size() << "YC:" << ycList.size();

    result.addInfo("RCD", "RCD000", "开始校核",
                   QString("共 %1 个遥信, %2 个遥测").arg(yxList.size()).arg(ycList.size()));

    checkIoaDuplicate(result);
    checkIoaRange(result);
    checkRefFormat(result);
}

void RcdValidator::checkIoaDuplicate(ValidateResult &result)
{
    int dupCount = 0;

    auto check = [&](int ioa, const QString &ref, const QString &type,
                     QSet<int> &ioaSet) {
        if (ioa <= 0) return;
        if (ioaSet.contains(ioa)) {
            result.addError("RCD", "RCD001", "IOA 重复",
                            QString("%1 IOA=%2 (ref=%3) 重复").arg(type).arg(ioa).arg(ref),
                            QString::number(ioa), "请检查 RCD 文件，确保 IOA 唯一",
                            ioa, type);
            dupCount++;
        } else {
            ioaSet.insert(ioa);
        }
    };

    {
        QSet<int> yxSet;
        for (const auto &yx : m_parser.yxList())
            check(yx.yxNo, yx.reference, "遥信", yxSet);
    }
    {
        QSet<int> ycSet;
        for (const auto &yc : m_parser.ycList())
            check(yc.ycNo, yc.reference, "遥测", ycSet);
    }

    if (dupCount == 0)
        result.addInfo("RCD", "RCD001", "IOA 唯一", "所有 IOA 均无重复");
}

void RcdValidator::checkIoaRange(ValidateResult &result)
{
    for (const auto &yx : m_parser.yxList()) {
        if (yx.yxNo < 1 || yx.yxNo > 65535) {
            result.addError("RCD", "RCD002", "IOA 越界",
                            QString("遥信 IOA=%1 (ref=%2) 超出有效范围 [1, 65535]")
                                .arg(yx.yxNo).arg(yx.reference),
                            QString::number(yx.yxNo), "请修正 RCD 中的 IOA 值",
                            yx.sn, "遥信");
        }
    }
    for (const auto &yc : m_parser.ycList()) {
        if (yc.ycNo < 1 || yc.ycNo > 65535) {
            result.addError("RCD", "RCD002", "IOA 越界",
                            QString("遥测 IOA=%1 (ref=%2) 超出有效范围 [1, 65535]")
                                .arg(yc.ycNo).arg(yc.reference),
                            QString::number(yc.ycNo), "请修正 RCD 中的 IOA 值",
                            yc.sn, "遥测");
        }
    }
}

void RcdValidator::checkRefFormat(ValidateResult &result)
{
    // IEC61850 Reference 格式: IED/LD/LN.DO.DA 或 IEDLD/LN$FC$DO$DA
    static const QRegularExpression refRe(
        "^[A-Za-z0-9_]+/[A-Za-z0-9_]+/[A-Za-z0-9_]+\\.|["
        "A-Za-z0-9_]+\\$[A-Z]+\\$[A-Za-z0-9_]+\\$[A-Za-z0-9_]+$"
    );

    for (const auto &yx : m_parser.yxList()) {
        if (!yx.reference.isEmpty() && !refRe.match(yx.reference).hasMatch()) {
            result.addWarning("RCD", "RCD003", "引用格式异常",
                              QString("遥信 reference \"%1\" 格式异常").arg(yx.reference),
                              yx.reference, "建议使用标准 IEC61850 引用格式",
                              yx.sn, "遥信");
        }
    }
    for (const auto &yc : m_parser.ycList()) {
        if (!yc.reference.isEmpty() && !refRe.match(yc.reference).hasMatch()) {
            result.addWarning("RCD", "RCD003", "引用格式异常",
                              QString("遥测 reference \"%1\" 格式异常").arg(yc.reference),
                              yc.reference, "建议使用标准 IEC61850 引用格式",
                              yc.sn, "遥测");
        }
    }
}
