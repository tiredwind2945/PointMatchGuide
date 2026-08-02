#include "mapping_validator.h"
#include <QSet>
#include <QMap>
#include <QDebug>

MappingValidator::MappingValidator(const QVector<IEDInfo> &ieds,
                                   const RcdParser &rcdParser)
    : m_ieds(ieds)
    , m_rcdParser(rcdParser)
{
}

void MappingValidator::validate(ValidateResult &result)
{
    result.addInfo("Mapping", "MAP000", "开始 SCD ↔ RCD 一致性校核", "");

    checkIedExist(result);
    checkReferenceExist(result);
    checkFcConsistency(result);
    checkIoaUnique(result);
    checkOrphanPoints(result);
    checkUnconfiguredPoints(result);
}

QSet<QString> MappingValidator::buildScdReferences() const
{
    QSet<QString> refs;
    for (const auto &ied : m_ieds) {
        for (const auto &pt : ied.points) {
            if (!pt.reference.isEmpty())
                refs.insert(pt.reference);
        }
    }
    return refs;
}

QSet<QString> MappingValidator::buildRcdReferences() const
{
    QSet<QString> refs;
    for (const auto &yx : m_rcdParser.yxList()) {
        if (!yx.reference.isEmpty())
            refs.insert(yx.reference);
    }
    for (const auto &yc : m_rcdParser.ycList()) {
        if (!yc.reference.isEmpty())
            refs.insert(yc.reference);
    }
    return refs;
}

QString MappingValidator::normalizeRef(const QString &ref) const
{
    // 与 MappingStore::normalizeRcdRef 保持一致：
    // "IED/LD$FC$DO$DA$X" → "IED/LD$FC$DO.DA.X"
    if (!ref.contains('$') || ref.count('$') <= 3)
        return ref;
    int pos = -1;
    for (int i = 0; i < 3; ++i)
        pos = ref.indexOf('$', pos + 1);
    QString suffix = ref.mid(pos + 1);
    suffix.replace('$', '.');
    return ref.left(pos) + '$' + suffix;
}

bool MappingValidator::isScdMatched(const QSet<QString> &scdRefs,
                                    const QString &rcdRef) const
{
    if (scdRefs.contains(rcdRef))
        return true;
    const QString norm = normalizeRef(rcdRef);
    return norm != rcdRef && scdRefs.contains(norm);
}

void MappingValidator::checkIedExist(ValidateResult &result)
{
    QSet<QString> iedNames;
    for (const auto &ied : m_ieds)
        iedNames.insert(ied.name);

    QSet<QString> rcdIeds;
    for (const auto &yx : m_rcdParser.yxList()) {
        QString iedName = yx.reference.section('/', 0, 0);
        if (!iedName.isEmpty()) rcdIeds.insert(iedName);
    }
    for (const auto &yc : m_rcdParser.ycList()) {
        QString iedName = yc.reference.section('/', 0, 0);
        if (!iedName.isEmpty()) rcdIeds.insert(iedName);
    }

    for (const auto &rcdIed : rcdIeds) {
        if (!iedNames.contains(rcdIed)) {
            result.addError("Mapping", "MAP001", "IED 不存在",
                            QString("RCD 引用的 IED \"%1\" 在 SCD 中不存在").arg(rcdIed),
                            rcdIed, "请检查 SCD 是否包含该 IED，或 RCD 引用是否正确");
        }
    }
}

void MappingValidator::checkReferenceExist(ValidateResult &result)
{
    auto scdRefs = buildScdReferences();
    auto rcdRefs = buildRcdReferences();

    for (const auto &ref : rcdRefs) {
        if (!isScdMatched(scdRefs, ref)) {
            result.addError("Mapping", "MAP004", "Reference 在 SCD 中不存在",
                            QString("RCD 引用的 Reference \"%1\" 在 SCD 中未找到").arg(ref),
                            ref, "请确认 SCD 包含该数据点，或检查 RCD 引用是否正确");
        }
    }
}

void MappingValidator::checkFcConsistency(ValidateResult &result)
{
    // 根据 reference 查找 SCD 中的 FC，对比 RCD 中点类型
    QMap<QString, QString> scdFcMap;   // reference -> fc
    for (const auto &ied : m_ieds) {
        for (const auto &pt : ied.points) {
            if (!pt.reference.isEmpty())
                scdFcMap[pt.reference] = pt.fc;
        }
    }

    // RCD 遥信应对应 FC=ST，遥测应对应 FC=MX
    for (const auto &yx : m_rcdParser.yxList()) {
        QString fc = scdFcMap.value(yx.reference);
        if (!fc.isEmpty() && fc != "ST") {
            result.addWarning("Mapping", "MAP005", "FC 不一致",
                              QString("Reference \"%1\" RCD 定义为遥信，但 SCD 中 FC=\"%2\"")
                                  .arg(yx.reference, fc),
                              yx.reference, "请检查 RCD 点类型定义");
        }
    }
    for (const auto &yc : m_rcdParser.ycList()) {
        QString fc = scdFcMap.value(yc.reference);
        if (!fc.isEmpty() && fc != "MX") {
            result.addWarning("Mapping", "MAP005", "FC 不一致",
                              QString("Reference \"%1\" RCD 定义为遥测，但 SCD 中 FC=\"%2\"")
                                  .arg(yc.reference, fc),
                              yc.reference, "请检查 RCD 点类型定义");
        }
    }
}

void MappingValidator::checkIoaUnique(ValidateResult &result)
{
    int dupCount = 0;

    auto check = [&](int ioa, const QString &ref,
                     QMap<int, QString> &ioaMap, const QString &type) {
        if (ioa <= 0) return;
        if (ioaMap.contains(ioa)) {
            result.addError("Mapping", "MAP008", "IOA 重复",
                            QString("%1 IOA=%2 在 Reference \"%3\" 和 \"%4\" 中重复")
                                .arg(type).arg(ioa).arg(ioaMap[ioa]).arg(ref),
                            QString::number(ioa), "RCD 中 IOA 必须唯一");
            dupCount++;
        } else {
            ioaMap[ioa] = ref;
        }
    };

    {
        QMap<int, QString> yxMap;
        for (const auto &yx : m_rcdParser.yxList())
            check(yx.yxNo, yx.reference, yxMap, "遥信");
    }
    {
        QMap<int, QString> ycMap;
        for (const auto &yc : m_rcdParser.ycList())
            check(yc.ycNo, yc.reference, ycMap, "遥测");
    }
}

void MappingValidator::checkOrphanPoints(ValidateResult &result)
{
    auto scdRefs = buildScdReferences();
    auto rcdRefs = buildRcdReferences();

    QSet<QString> orphanRefs;
    for (const auto &ref : rcdRefs) {
        if (!isScdMatched(scdRefs, ref))
            orphanRefs.insert(ref);
    }

    if (!orphanRefs.isEmpty()) {
        result.addWarning("Mapping", "MAP009", "存在孤儿点",
                          QString("RCD 中有 %1 个点在 SCD 中不存在").arg(orphanRefs.size()),
                          {}, "请确认这些引用是否正确");
        // 最多列出前 10 个
        int count = 0;
        for (const auto &ref : orphanRefs) {
            if (++count > 10) {
                result.addInfo("Mapping", "MAP009", "孤儿点列表",
                               QString("... 及另外 %1 个").arg(orphanRefs.size() - 10));
                break;
            }
            result.addInfo("Mapping", "MAP009", "孤儿点",
                           QString("  %1").arg(ref), ref);
        }
    } else {
        result.addInfo("Mapping", "MAP009", "无孤儿点", "所有 RCD 引用均在 SCD 中找到");
    }
}

void MappingValidator::checkUnconfiguredPoints(ValidateResult &result)
{
    auto scdRefs = buildScdReferences();
    auto rcdRefs = buildRcdReferences();

    // RCD 引用连同其归一化形式都视为"已配置"，避免 $/点号 差异造成误报
    QSet<QString> rcdCovered = rcdRefs;
    for (const auto &ref : qAsConst(rcdRefs)) {
        const QString norm = normalizeRef(ref);
        if (norm != ref) rcdCovered.insert(norm);
    }

    QSet<QString> unconfigRefs;
    for (const auto &ref : scdRefs) {
        if (!rcdCovered.contains(ref))
            unconfigRefs.insert(ref);
    }

    if (!unconfigRefs.isEmpty()) {
        result.addWarning("Mapping", "MAP010", "存在未配置点",
                          QString("SCD 中有 %1 个点未在 RCD 中配置").arg(unconfigRefs.size()),
                          {}, "请检查这些点是否需要配置远动转发");
        int count = 0;
        for (const auto &ref : unconfigRefs) {
            if (++count > 10) {
                result.addInfo("Mapping", "MAP010", "未配置点列表",
                               QString("... 及另外 %1 个").arg(unconfigRefs.size() - 10));
                break;
            }
            result.addInfo("Mapping", "MAP010", "未配置点",
                           QString("  %1").arg(ref), ref);
        }
    } else {
        result.addInfo("Mapping", "MAP010", "无未配置点", "所有 SCD 点均在 RCD 中找到");
    }
}
