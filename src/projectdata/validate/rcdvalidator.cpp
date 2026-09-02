#include "rcdvalidator.h"
#include "projectdata/matching/refmatcher.h"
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
                   QString("遥信 %1，遥测 %2").arg(yxList.size()).arg(ycList.size()));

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
    auto check = [&](const QString &reference, const QStringList &children,
                     int sn, const QString &type) {
        const auto errors = m_parser.mergedErrors(reference);
        const auto kind = RefMatcher::signalKind(reference, !children.isEmpty() || !errors.isEmpty());
        for (const auto &error : errors)
            result.addError("RCD", "RCD005", "合成公式不完整", error, reference,
                            "修正公式语法或参与量定义后重新导入", sn, type);
        QStringList invalid;
        if (kind == RefMatcher::SignalKind::Unknown)
            invalid.append(reference);
        for (const auto &child : children) {
            const auto childKind = RefMatcher::signalKind(child);
            if (childKind != RefMatcher::SignalKind::Standard
                && childKind != RefMatcher::SignalKind::Gateway)
                invalid.append(child);
        }
        for (const auto &ref : invalid)
            result.addError("RCD", "RCD003", "引用未识别",
                            QString("%1 reference未识别或子信号未展开：%2（父点：%3）")
                            .arg(type, ref, reference), ref,
                            "请检查完整引用及合成信号定义", sn, type);
        if (kind == RefMatcher::SignalKind::Synthetic && children.isEmpty())
            result.addError("RCD", "RCD004", "合成点无已解析子信号",
                            "无法完成子信号引用校验：" + reference, reference,
                            "请补全合成信号定义或重新导入RCD", sn, type);
    };
    for (const auto &yx : m_parser.yxList())
        check(yx.reference, yx.mergedReferences, yx.sn, "遥信");
    for (const auto &yc : m_parser.ycList())
        check(yc.reference, yc.mergedReferences, yc.sn, "遥测");
}
