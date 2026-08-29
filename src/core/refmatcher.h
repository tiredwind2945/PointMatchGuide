#pragma once

#include <QString>
#include <QSet>

/// 引用匹配公共口径（MappingStore / MappingValidator 共用，避免策略漂移）
///
/// 三级匹配策略（与 src/docs/匹配策略.md 一致）：
///   1. 精确匹配
///   2. 归一化匹配：第 3 个 $ 之后的 $ 替换为 .
///   3. 前缀匹配：IED/LD$FC$DO.首子属性
namespace RefMatcher
{
/// 归一化 RCD 引用："IED/LD$FC$DO$DA$X" → "IED/LD$FC$DO.DA.X"
QString normalizeRcdRef(const QString &ref);

/// 提取前缀："IED/LD$ST$DO$DA" → "IED/LD$ST$DO.DA"
QString extractLikePrefix(const QString &ref);

/// 返回 ST 状态叶子的兼容写法：general 与 stVal 互换；非这两种叶子返回空。
/// 该转换只表达厂家 RCD/SCD 的叶子命名差异，不放宽 IED、LD、LN、FC 或 DO。
QString alternateStateLeafReference(const QString &ref);

/// RCD 引用在 SCD reference 集合中是否存在（精确 → 归一化 → 前缀）
bool scdContains(const QSet<QString> &scdRefs, const QString &rcdRef);
}
