#include "projectdata/matching/refmatcher.h"
#include "projectdata/matching/gatewaynetworkpolicy.h" // 统一识别 RCD 的 IED A/B 网通信控制点。
#include <QRegularExpression>
#include <algorithm>

namespace RefMatcher
{

namespace {

bool hasExplicitValueLeaf(const QString &reference)
{
    const QString ref = canonicalReference(reference);
    const QStringList parts = ref.split('$');
    if (parts.size() < 4)
        return false;

    const QString fc = parts.at(1);
    const QString leaf = parts.constLast();
    // 兼容旧工程中 da_name 未同步回填、但 Reference 已明确包含值属性的记录。
    // 这里只识别 IEC 61850 中确定的值叶子，不把任意多层 SDO 路径当成完整值。
    if (fc == QLatin1String("ST"))
        return leaf == QLatin1String("stVal") || leaf == QLatin1String("general");
    if (fc == QLatin1String("MX") && parts.size() >= 5)
        return (leaf == QLatin1String("f") || leaf == QLatin1String("i"))
            && parts.at(parts.size() - 2) == QLatin1String("mag");
    return false;
}

} // namespace

QString canonicalReference(const QString &reference)
{
    const QString ref = reference.trimmed();
    const int first = ref.indexOf('$');
    const int second = ref.indexOf('$', first + 1);
    if (first < 0 || second < 0)
        return ref; // 旧式点分引用只做完整相等比较，不猜测 FC。
    QString attributes = ref.mid(second + 1);
    attributes.replace('.', '$');
    return ref.left(second + 1) + attributes;
}

QString referenceFc(const QString &reference)
{
    return reference.contains('$') ? reference.section('$', 1, 1) : QString();
}

bool isKnownFc(const QString &fc)
{
    static const QSet<QString> values = {"ST", "MX", "CO", "SP", "CF", "DC", "SG", "SE",
                                         "EX", "SR", "OR", "BL", "RP", "BR", "LG"};
    return values.contains(fc);
}

QString gatewayIed(const QString &reference)
{
    return gatewayNetworkTarget(reference).iedName;
}

SignalKind signalKind(const QString &reference, bool hasMergedMembers)
{
    const QString ref = reference.trimmed();
    static const QRegularExpression synthetic(QStringLiteral("^DST[A-Za-z0-9_]*$"));
    if (hasMergedMembers || ref == QStringLiteral("NULL") || synthetic.match(ref).hasMatch())
        return SignalKind::Synthetic;
    if (!gatewayIed(ref).isEmpty())
        return SignalKind::Gateway;
    // 完整 MMS 域/LN$FC$DO[.SDO]$DA 或兼容旧式斜线/点分引用。
    static const QRegularExpression mms(QStringLiteral(
        "^[A-Za-z0-9_]+/[A-Za-z0-9_]+\\$[A-Z]{2}\\$[A-Za-z0-9_]+([.$][A-Za-z0-9_]+)*$"));
    static const QRegularExpression legacy(QStringLiteral(
        "^[A-Za-z0-9_]+/([A-Za-z0-9_]+/)?[A-Za-z0-9_]+(\\.[A-Za-z0-9_]+)+$"));
    return (mms.match(ref).hasMatch() && isKnownFc(referenceFc(ref))) || legacy.match(ref).hasMatch()
        ? SignalKind::Standard : SignalKind::Unknown;
}

bool MatchResult::complete() const
{
    return (kind == MatchKind::Exact || kind == MatchKind::Normalized
            || kind == MatchKind::ObjectValue) && candidates.size() == 1;
}

Index::Index(const QVector<Entry> &entries, const QSet<QString> &iedNames)
    : m_iedNames(iedNames)
{
    for (const auto &entry : entries) {
        if (entry.reference.trimmed().isEmpty())
            continue;
        const QString key = canonicalReference(entry.reference);
        m_exact[key].append(entry);
        // 带分隔符的祖先索引，不允许 Alm1 前缀误命中 Alm10，也不跨 FC 匹配。
        QString parent = key;
        while (parent.count('$') > 2) {
            parent = parent.left(parent.lastIndexOf('$'));
            m_descendants[parent].append(entry);
        }
        if (!entry.iedName.isEmpty()) {
            m_iedNames.insert(entry.iedName);
            if (!entry.ldInst.isEmpty())
                m_domains.insert(entry.iedName + entry.ldInst);
            m_domains.insert(entry.reference.section('/', 0, 0));
        }
    }
}

MatchResult Index::match(const QString &reference) const
{
    // 非标准引用即使被错误写入SCD点表，也不能变成合法的精确匹配。
    if (signalKind(reference) != SignalKind::Standard)
        return {MatchKind::Invalid, {}};
    const QString key = canonicalReference(reference);
    auto candidates = m_exact.value(key);
    // 仅到 DO 的 MMS 引用即使与一条未展开的 FCDA 相等，也不是完整值叶子。
    if (key.count('$') == 2) {
        candidates += m_descendants.value(key);
        // 仅兼容 ST 对象的直接状态值，不能从多层对象或多个候选推测具体信号。
        if (referenceFc(key) == QLatin1String("ST") && candidates.size() == 1) {
            const auto &entry = candidates.first();
            const QString child = canonicalReference(entry.reference);
            if ((child == key + QLatin1String("$stVal")
                 || child == key + QLatin1String("$general"))
                && (entry.valueLeafResolved || hasExplicitValueLeaf(entry.reference)))
                return {MatchKind::ObjectValue, candidates};
        }
        if (!candidates.isEmpty())
            return {candidates.size() > 1 ? MatchKind::Ambiguous : MatchKind::Partial, candidates};
    }
    if (!candidates.isEmpty()) {
        if (candidates.size() > 1)
            return {MatchKind::Ambiguous, candidates};
        // da_name 是首选依据；旧工程可能只保存了已补全的 Reference，
        // 此时允许由明确的标准值叶子恢复，不能把合法精确匹配降为部分匹配。
        if (!candidates.first().valueLeafResolved
            && !hasExplicitValueLeaf(candidates.first().reference))
            return {MatchKind::Partial, candidates};
        return {candidates.first().reference == reference.trimmed()
                    ? MatchKind::Exact : MatchKind::Normalized, candidates};
    }
    candidates = m_descendants.value(key);
    QString parent = key;
    while (parent.count('$') > 2) {
        parent = parent.left(parent.lastIndexOf('$'));
        candidates += m_exact.value(parent);
    }
    std::sort(candidates.begin(), candidates.end(), [](const Entry &a, const Entry &b) {
        return a.reference == b.reference ? a.id < b.id : a.reference < b.reference;
    });
    if (candidates.size() > 1)
        return {MatchKind::Ambiguous, candidates};
    if (!candidates.isEmpty())
        return {MatchKind::Partial, candidates};
    return {MatchKind::Missing, {}};
}

bool Index::containsIed(const QString &name) const { return m_iedNames.contains(name); }

QString Index::domainProblem(const QString &reference) const
{
    const QString domain = reference.section('/', 0, 0);
    if (m_domains.contains(domain))
        return {};
    for (const auto &ied : m_iedNames) {
        if (domain == ied || domain.startsWith(ied))
            return QStringLiteral("逻辑设备域未找到（可能未纳入SCD点集），请核对IED/LD：%1").arg(domain);
    }
    return QStringLiteral("引用的IED不存在：%1").arg(domain);
}

QString normalizeRcdRef(const QString &ref)
{
    if (!ref.contains('$') || ref.count('$') <= 3)
        return ref;
    int pos = -1;
    for (int i = 0; i < 3; ++i)
        pos = ref.indexOf('$', pos + 1);
    QString suffix = ref.mid(pos + 1);
    suffix.replace('$', '.');
    return ref.left(pos) + '$' + suffix;
}

QString extractLikePrefix(const QString &ref)
{
    if (!ref.contains('$'))
        return {};
    const QStringList parts = ref.split('$');
    if (parts.size() < 4)
        return {};
    QString base = parts[0] + '$' + parts[1] + '$' + parts[2];
    if (!parts[3].isEmpty())
        base += '.' + parts[3];
    return base;
}

QString alternateStateLeafReference(const QString &ref)
{
    constexpr char kGeneral[] = "$general";
    constexpr char kStateValue[] = "$stVal";
    if (ref.endsWith(QLatin1String(kGeneral), Qt::CaseInsensitive))
        return ref.left(ref.size() - int(sizeof(kGeneral) - 1)) + QLatin1String(kStateValue);
    if (ref.endsWith(QLatin1String(kStateValue), Qt::CaseInsensitive))
        return ref.left(ref.size() - int(sizeof(kStateValue) - 1)) + QLatin1String(kGeneral);
    return {};
}

bool scdContains(const QSet<QString> &scdRefs, const QString &rcdRef)
{
    QVector<Entry> entries;
    for (const auto &ref : scdRefs)
        entries.append({ref, referenceFc(ref), {}, {}, 0});
    return Index(entries).match(rcdRef).complete();
}

} // namespace RefMatcher
