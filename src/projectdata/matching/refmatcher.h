#pragma once

#include <QString>
#include <QSet>
#include <QHash>
#include <QStringList>
#include <QVector>

/// 引用匹配公共口径（MappingStore / MappingValidator 共用，避免策略漂移）
///
/// 完整匹配及可唯一确定状态值的对象引用可自动关联。
namespace RefMatcher
{
/// 规范引用只统一 DO/DA 层级分隔符，不改变 IED、LD、LN、FC 或属性名称。
QString canonicalReference(const QString &reference);
QString referenceFc(const QString &reference);
bool isKnownFc(const QString &fc); // 文件与引用校验共用FC集合。

enum class SignalKind { Standard, Synthetic, Gateway, Unknown };
SignalKind signalKind(const QString &reference, bool hasMergedMembers = false);
QString gatewayIed(const QString &reference);

struct Entry {
    QString reference;
    QString fc;
    QString iedName;
    QString ldInst;
    int id = 0;
    // SCD 解析/存储提供；旧记录缺失该元数据时，匹配器仅认可明确的标准值叶子，
    // 不会凭路径层数把任意 SDO 误判为完整值。
    bool valueLeafResolved = true;
};

enum class MatchKind { Exact, Normalized, ObjectValue, Partial, Ambiguous, Missing, Invalid };
struct MatchResult {
    MatchKind kind = MatchKind::Missing;
    QVector<Entry> candidates;
    /// 唯一完整匹配或唯一确定的状态值可用于自动映射。
    bool complete() const;
};

/// 每批数据建立一次索引；包含 IED/LD 域、规范叶子和对象前缀。
class Index {
public:
    Index() = default;
    explicit Index(const QVector<Entry> &entries, const QSet<QString> &iedNames = {});
    MatchResult match(const QString &reference) const;
    bool containsIed(const QString &name) const;
    QString domainProblem(const QString &reference) const;
private:
    QHash<QString, QVector<Entry>> m_exact;
    QHash<QString, QVector<Entry>> m_descendants;
    QSet<QString> m_iedNames;
    QSet<QString> m_domains;
};
/// 归一化 RCD 引用："IED/LD$FC$DO$DA$X" → "IED/LD$FC$DO.DA.X"
QString normalizeRcdRef(const QString &ref);

/// 提取前缀："IED/LD$ST$DO$DA" → "IED/LD$ST$DO.DA"
QString extractLikePrefix(const QString &ref);

/// 返回 ST 状态叶子的兼容写法：general 与 stVal 互换；非这两种叶子返回空。
/// 该转换只表达厂家 RCD/SCD 的叶子命名差异，不放宽 IED、LD、LN、FC 或 DO。
QString alternateStateLeafReference(const QString &ref);

/// 兼容入口：只接受唯一、完整的精确/规范化匹配，前缀不再视为存在。
bool scdContains(const QSet<QString> &scdRefs, const QString &rcdRef);
}
