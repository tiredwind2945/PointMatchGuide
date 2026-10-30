#include "iec61850triage.h"

#include <QCoreApplication>

namespace Iec61850Triage {
namespace {
QString tr(const char *s) { return QCoreApplication::translate("Iec61850Triage", s); }
}
QStringList sceneKeys() { return {QStringLiteral("service"), QStringLiteral("access"), QStringLiteral("disconnect"), QStringLiteral("rcb"), QStringLiteral("report"), QStringLiteral("peer")}; }
QString sceneTitle(const QString &key)
{
    if (key == QLatin1String("service")) return tr("服务未启动或启动失败");
    if (key == QLatin1String("access")) return tr("接收方未接入");
    if (key == QLatin1String("disconnect")) return tr("连接中断或反复断开");
    if (key == QLatin1String("rcb")) return tr("RCB 未启用");
    if (key == QLatin1String("report")) return tr("没有观察到 Report");
    if (key == QLatin1String("peer")) return tr("对端没有数据");
    return tr("自动判定");
}
Verdict evaluateScene(const QString &key, const Input &in)
{
    Verdict v; v.sceneKey = key;
    v.boundary = tr("事件缓存有界且可能被清空或淘汰；RCB 仅包括已观察到的状态。Report 来自可能不完整的本地快照，提交不能证明对端收到。");
    const auto stateText = in.serviceState == QLatin1String("running") ? tr("运行中")
        : in.serviceState == QLatin1String("starting") ? tr("启动中")
        : in.serviceState == QLatin1String("stopping") ? tr("停止中")
        : in.serviceState == QLatin1String("failed") ? tr("启动失败")
        : in.serviceState == QLatin1String("stopped") ? tr("未启动") : tr("未知");
    const bool knownService = in.serviceState == QLatin1String("running") || in.serviceState == QLatin1String("starting")
        || in.serviceState == QLatin1String("stopping") || in.serviceState == QLatin1String("failed") || in.serviceState == QLatin1String("stopped");
    v.steps.append({knownService ? QStringLiteral("observed") : QStringLiteral("unknown"), tr("当前服务状态：%1").arg(stateText)});
    if (in.targetSelected)
        v.steps.append({QStringLiteral("observed"), tr("所选网络腿配置%1；服务 IP %2；当前会话 %3 个")
            .arg(in.legConfigured ? tr("已启用") : tr("未启用"), in.legHasServiceIp ? tr("已填写") : tr("未填写"))
            .arg(in.activeSessions)});
    else v.steps.append({QStringLiteral("unknown"), tr("未选择 IED 和网络腿")});
    if (in.sessionSelected) {
        v.steps.append({QStringLiteral("observed"), in.sessionActive ? tr("所选会话当前接入") : in.sessionDisconnectObserved ? tr("已观察到所选会话断开") : tr("所选会话已不再显示，未观察到具体断开")});
        v.steps.append({in.observedRcbCount ? QStringLiteral("observed") : QStringLiteral("unknown"), (in.sessionActive ? tr("已观察 RCB %1 个，其中启用 %2 个") : tr("会话结束前最后观察到 RCB %1 个，其中启用 %2 个")).arg(in.observedRcbCount).arg(in.enabledRcbCount)});
        v.steps.append({in.submittedCount ? QStringLiteral("observed") : QStringLiteral("unknown"), (in.sessionActive ? tr("当前统计段观察到本地 Report 提交 %1 次；最近提交：%2") : tr("会话结束前的最后快照观察到本地 Report 提交 %1 次；最近提交：%2")).arg(in.submittedCount).arg(in.lastSubmittedAt.isEmpty() ? tr("未知") : in.lastSubmittedAt)});
    } else v.steps.append({QStringLiteral("unknown"), tr("未选择具体会话；RCB 和 Report 状态未知")});
    if (key == QLatin1String("service")) {
        if (in.serviceState == QLatin1String("running")) { v.applicability = Applicability::DoesNotHold; v.headline = tr("服务正在运行"); v.reason = tr("服务运行不代表网络可达或接收方已接入。"); }
        else if (in.serviceState == QLatin1String("failed")) { v.applicability = Applicability::Holds; v.severity = Severity::Critical; v.headline = tr("服务启动失败"); v.reason = in.serviceError.isEmpty() ? tr("未提供启动错误详情。") : in.serviceError; }
        else if (in.serviceState == QLatin1String("stopped")) { v.applicability = Applicability::Holds; v.severity = Severity::Warning; v.headline = tr("服务未启动"); v.reason = tr("尚未观察到运行中的服务。"); }
        else if (in.serviceState == QLatin1String("starting") || in.serviceState == QLatin1String("stopping")) { v.headline = tr("服务状态正在变化"); v.reason = tr("等待启动或停止完成后再判断。"); }
        else { v.headline = tr("服务状态未知"); v.reason = tr("没有可用的服务状态证据。"); }
        v.actions = {tr("核对服务配置及通信事件中的启动信息。")};
    } else if (key == QLatin1String("access")) {
        if (!in.targetSelected) { v.headline = tr("请先选择 IED 和网络腿"); v.reason = tr("未选择目标，无法判断其接入状态。"); }
        else if (!in.legConfigured) { v.headline = tr("所选网络腿的配置未启用"); v.reason = tr("配置不代表实际网络状态；不能据此判断接收方是否尝试接入。"); }
        else if (!in.legHasServiceIp) { v.headline = tr("所选网络腿未填写服务 IP"); v.reason = tr("该网络腿已配置使用，但服务 IP 为空；不能据此判断接收方是否尝试接入。"); }
        else if (in.activeSessions) { v.applicability = Applicability::DoesNotHold; v.headline = tr("所选网络腿已有接入会话"); v.reason = tr("当前观察到 %1 个会话。").arg(in.activeSessions); }
        else if (in.serviceState != QLatin1String("running")) { v.headline = tr("服务未确认运行，无法判断接入故障"); v.reason = tr("当前没有会话不能证明接收方尝试过接入。"); }
        else { v.applicability = Applicability::Holds; v.severity = Severity::Warning; v.headline = tr("当前没有匹配的接入会话"); v.reason = tr("没有会话不能证明对方没有尝试，也不能直接认定网络故障。"); }
        v.actions = {tr("核对网络腿配置、两端地址及通信事件中的接入记录。")};
    } else if (key == QLatin1String("disconnect")) {
        if (!in.sessionSelected) { v.headline = tr("请先选择具体会话"); v.reason = tr("没有会话身份，无法关联断开记录。"); }
        else if (in.sessionActive) { v.applicability = Applicability::DoesNotHold; v.headline = tr("所选会话当前仍接入"); v.reason = tr("本端中止请求不代表连接已断开。"); }
        else if (in.sessionDisconnectObserved) { v.applicability = Applicability::Holds; v.severity = Severity::Warning; v.headline = tr("已观察到所选会话断开"); v.reason = tr("断开原因及主动方未知；不能仅凭断开判定反复断开或根因。"); }
        else { v.headline = tr("所选会话已不再显示"); v.reason = tr("未观察到具体断开事件，原因及主动方未知。"); }
        v.actions = {tr("查看该会话的接入、断开及协议栈指示，并核对对端记录。")};
    } else if (key == QLatin1String("rcb")) {
        if (!in.sessionSelected || !in.observedRcbCount) { v.headline = tr("RCB 状态证据不足"); v.reason = tr("没有观察到 RCB 状态不等于未启用。"); }
        else if (in.enabledRcbCount > 0 && in.enabledRcbCount < in.observedRcbCount) { v.applicability = Applicability::Insufficient; v.severity = Severity::Warning; v.headline = tr("已观察到部分 RCB 停用"); v.reason = tr("%1 个已观察 RCB 中 %2 个启用；请核对具体 RCB，其他 RCB 状态未知。").arg(in.observedRcbCount).arg(in.enabledRcbCount); }
        else if (in.enabledRcbCount) { v.headline = tr("已观察到的 RCB 均为启用"); v.reason = tr("%1 个已观察 RCB 已启用；清单不完整，其他 RCB 状态未知，不能判定场景不成立。").arg(in.observedRcbCount); }
        else { v.applicability = Applicability::Holds; v.severity = Severity::Warning; v.headline = tr("已观察到的 RCB 均为停用"); v.reason = tr("这不是完整 RCB 清单，不能推断其他 RCB 的状态。"); }
        if (in.sessionSelected && !in.sessionActive) v.reason += tr(" 这是会话结束前的历史状态，不代表当前状态。");
        v.actions = {tr("核对接收方订阅的具体 RCB 及其配置。")};
    } else if (key == QLatin1String("report")) {
        if (!in.sessionSelected) { v.headline = tr("请先选择具体会话"); v.reason = tr("不能把其他会话的统计作为该会话的证据。"); }
        else if (in.submittedCount) { v.applicability = Applicability::DoesNotHold; v.headline = tr("已观察到本地 Report 提交，对端接收情况未知"); v.reason = (in.sessionActive ? tr("当前统计段已观察到提交 %1 次，最近一次 %2。") : tr("该会话结束前的最后快照观察到提交 %1 次，最近一次 %2。" )).arg(in.submittedCount).arg(in.lastSubmittedAt.isEmpty() ? tr("时间未知") : in.lastSubmittedAt); }
        else { v.headline = in.sessionActive ? tr("当前统计段未观察到 Report 提交") : tr("会话结束前的最后快照未观察到 Report 提交"); v.reason = tr("零次提交不能直接判定故障；快照可能不完整。"); }
        v.actions = {tr("核对接收方的 RCB、业务配置及接收日志。")};
    } else {
        v.headline = tr("对端接收情况未知"); v.reason = tr("本端会话、RCB 和提交事实不能证明对端收到或验收通过。");
        v.actions = {tr("结合接收方日志、RCB 和业务配置继续排查。")};
    }
    return v;
}
Verdict evaluate(const Input &in)
{
    if (in.serviceState != QLatin1String("running")) return evaluateScene(QStringLiteral("service"), in);
    if (in.targetSelected && (!in.legConfigured || !in.legHasServiceIp || !in.activeSessions) && !in.sessionSelected) return evaluateScene(QStringLiteral("access"), in);
    if (in.sessionSelected && !in.sessionActive) return evaluateScene(QStringLiteral("disconnect"), in);
    if (in.sessionSelected && in.observedRcbCount && !in.enabledRcbCount) return evaluateScene(QStringLiteral("rcb"), in);
    return evaluateScene(in.sessionSelected ? QStringLiteral("report") : QStringLiteral("access"), in);
}
}
