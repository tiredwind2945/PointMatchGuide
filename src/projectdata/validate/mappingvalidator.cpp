#include "mappingvalidator.h"
#include "signalreferencecheck.h"
#include "projectdata/pointtypes.h"
#include <QMap>

MappingValidator::MappingValidator(const QVector<IEDInfo> &ieds, const RcdParser &rcdParser)
    : m_ieds(ieds), m_rcdParser(rcdParser)
{
}

void MappingValidator::validate(ValidateResult &result)
{
    result.addInfo("Mapping", "MAP000", "开始 RCD → SCD 一致性校核", "范围：遥信、遥测");
    QVector<RefMatcher::Entry> entries;
    QSet<QString> iedNames;
    for (const auto &ied : m_ieds) {
        iedNames.insert(ied.name);
        for (const auto &point : ied.points)
            entries.append({point.reference, point.fc, ied.name, point.ldInst, 0, !point.daName.isEmpty()});
    }
    const RefMatcher::Index index(entries, iedNames);
    QSet<QString> covered;
    auto check = [&](const QString &ref, int type, const QStringList &children, int sn) {
        auto checked = checkSignalReference(index, ref, type, children, m_rcdParser.mergedErrors(ref));
        covered.unite(checked.coveredReferences);
        for (auto item : checked.issues) {
            item.lineNumber = sn;
            item.pointType = pointTypeName(type);
            // 子信号错误保留所属父点，便于回到 RCD 定位。
            if (checked.kind == RefMatcher::SignalKind::Synthetic)
                item.description.prepend(QString("合成点 %1：").arg(ref));
            result.addItem(item);
        }
        if (checked.valid() && checked.kind == RefMatcher::SignalKind::Synthetic)
            result.addInfo("Mapping", "MAP011", "合成点子信号引用已验证",
                           "仅验证已展开子信号的引用，不计算合成公式", ref, {}, sn, pointTypeName(type));
        if (checked.valid() && checked.kind == RefMatcher::SignalKind::Gateway)
            result.addInfo("Mapping", "MAP012", "网关监视目标IED已验证",
                           "网关内部网络告警，无独立SCD数据点；不验证实时状态", ref, {}, sn, pointTypeName(type));
    };
    for (const auto &point : m_rcdParser.yxList())
        check(point.reference, PointType::YX, point.mergedReferences, point.sn);
    for (const auto &point : m_rcdParser.ycList())
        check(point.reference, PointType::YC, point.mergedReferences, point.sn);
    checkIoaUnique(result);

    // RCD 是范围基准；SCD 多出的可用数据不属于 RCD 错误，子信号计入覆盖。
    QSet<QString> unconfigured;
    for (const auto &entry : entries) {
        const QString fc = entry.fc.isEmpty() ? RefMatcher::referenceFc(entry.reference) : entry.fc;
        if ((fc == "ST" || fc == "MX")
            && !covered.contains(RefMatcher::canonicalReference(entry.reference)))
            unconfigured.insert(RefMatcher::canonicalReference(entry.reference));
    }
    result.addInfo("Mapping", "MAP010", "SCD远动配置范围",
                   QString("SCD中有 %1 个遥信/遥测引用未被RCD及其子信号使用（仅供参考）")
                   .arg(unconfigured.size()));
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
