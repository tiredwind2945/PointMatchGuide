#include "signalreferencecheck.h"
#include "projectdata/pointtypes.h"

namespace {

void issue(SignalReferenceResult &result, const QString &code,
           const QString &message, const QString &reference)
{
    // 不完整或有歧义的引用也是未完成校验，不能以 Info 掩盖为通过。
    result.issues.append({ValidationCategory::Mapping, ValidationSeverity::Error, code, "RCD引用校验未通过",
                          message, reference, "请检查原始文件及引用，修正后重新校验"});
}

void checkLeaf(const RefMatcher::Index &index, const QString &reference,
               const QString &expectedFc, SignalReferenceResult &result)
{
    if (RefMatcher::signalKind(reference) == RefMatcher::SignalKind::Gateway) {
        if (!expectedFc.isEmpty() && expectedFc != "ST")
            issue(result, "MAP005", "网关网络告警应为遥信：" + reference, reference);
        const QString ied = RefMatcher::gatewayIed(reference);
        if (!index.containsIed(ied))
            issue(result, "MAP012", "网关监视的IED不存在：" + ied, reference);
        return;
    }
    if (RefMatcher::signalKind(reference) != RefMatcher::SignalKind::Standard) {
        issue(result, "MAP013", "引用未识别或子信号未展开：" + reference, reference);
        return;
    }
    const auto match = index.match(reference);
    if (!match.complete()) {
        if (match.kind == RefMatcher::MatchKind::Ambiguous) {
            QStringList candidates;
            for (const auto &entry : match.candidates) {
                if (candidates.size() == 3) break;
                candidates.append(entry.reference);
            }
            issue(result, "MAP014", QString("引用存在歧义（%1个候选），待确认：%2；候选：%3")
                  .arg(match.candidates.size()).arg(reference, candidates.join("；")), reference);
        } else if (match.kind == RefMatcher::MatchKind::Partial) {
            issue(result, "MAP015", "仅部分引用匹配，待确认：" + reference
                  + "；候选：" + match.candidates.first().reference, reference);
        } else {
            const QString domain = index.domainProblem(reference);
            issue(result, domain.isEmpty() ? "MAP004" : "MAP001",
                  domain.isEmpty() ? "Reference在SCD中不存在：" + reference
                                   : domain + "；引用：" + reference, reference);
        }
        return;
    }

    const auto &entry = match.candidates.first();
    const QString refFc = RefMatcher::referenceFc(reference);
    const QString fc = entry.fc.isEmpty() ? RefMatcher::referenceFc(entry.reference) : entry.fc;
    if (fc.isEmpty() || (!expectedFc.isEmpty() && fc != expectedFc)
        || (!refFc.isEmpty() && refFc != fc)) {
        issue(result, "MAP005", QString("FC不一致：%1（期望=%2，SCD=%3）")
              .arg(reference, expectedFc.isEmpty() ? refFc : expectedFc, fc), reference);
    }
    result.coveredReferences.insert(RefMatcher::canonicalReference(entry.reference));
    if (result.kind == RefMatcher::SignalKind::Standard)
        result.matchedReference = entry.reference;
}

} // namespace

SignalReferenceResult checkSignalReference(const RefMatcher::Index &index,
                                          const QString &reference, int pointType,
                                          const QStringList &mergedReferences,
                                          const QStringList &mergedErrors)
{
    SignalReferenceResult result;
    result.kind = RefMatcher::signalKind(reference, !mergedReferences.isEmpty() || !mergedErrors.isEmpty());
    for (const auto &error : mergedErrors)
        issue(result, "MAP016", "合成公式不完整：" + error, reference);
    if (result.kind == RefMatcher::SignalKind::Synthetic) {
        if (mergedReferences.isEmpty()) {
            issue(result, "MAP011", "合成点无已解析子信号，无法完成引用校验：" + reference, reference);
        } else {
            QSet<QString> checked;
            for (const auto &child : mergedReferences) {
                if (checked.contains(child)) continue;
                checked.insert(child);
                // 遥信合成公式可依赖遥测；不能用父点的 ST 强制约束 MX 子信号。
                checkLeaf(index, child, RefMatcher::referenceFc(child), result);
            }
        }
    } else {
        const QString expectedFc = pointType == PointType::YX ? "ST"
            : pointType == PointType::YC ? "MX" : QString();
        checkLeaf(index, reference, expectedFc, result);
    }
    return result;
}
