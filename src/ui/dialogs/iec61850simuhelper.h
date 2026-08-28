#pragma once

#include <QtGlobal>
#include <QString>
#include <QStringList>
#include <QtMath>

/// 61850 服务端模拟界面的纯逻辑辅助（与 UI 解耦，便于单元测试）。
///
/// 仅依赖 QtCore：点表过滤谓词与自动模拟取值算法。
/// UI 层（Iec61850ServerDialog）负责采集控件状态后调用本命名空间函数。
namespace Iec61850Simu {

/// 自动模拟模式（手动模式不进入取值算法）
enum class AutoMode { Periodic, Random, Sine };

/// 计算自动模拟下一拍遥测值：
///   Periodic — current + step，超出 [minV, maxV] 时回绕到另一端边界；
///   Random   — [minV, maxV] 区间取值，rand01 ∈ [0,1] 由调用方提供
///              （注入随机源便于确定性测试）；
///   Sine     — 以 minV/maxV 为幅值上下限的正弦序列，tick 为拍号。
/// 前置约定：minV < maxV（调用方负责归一化）。
double nextAutoValue(AutoMode mode, double current, double step,
                     double minV, double maxV, int tick, double rand01);

/// 点表过滤谓词：
///   filterIed / filterFc —— 空串或 "全部" 表示不过滤；
///   filterType          —— <= 0 表示不过滤（PointType 常量从 1 起）；
///   keyword             —— 匹配引用或描述（contains，不区分大小写），空串不过滤。
/// 全部条件按 AND 组合，全部为空时任何点都通过。
bool pointMatchesFilter(const QString &filterIed, int filterType,
                        const QString &filterFc, const QString &keyword,
                        const QString &ied, int pointType,
                        const QString &fc, const QString &ref,
                        const QString &desc);

/// 点是否存在真实接收路径：所属 IED 有 MMS association，或 GOOSE 正在运行且
/// Reference 确实属于某个 GOOSE DataSet。空 Reference 不允许仅靠 GOOSE 放行。
bool pointHasReceiver(bool mmsIedConnected, bool gooseRunning,
                      const QStringList &gooseReferences, const QString &reference);

/// 原始报文是否应投递到界面列表。总召报告属于批量操作，活跃期间仅显示
/// 开始/完成摘要，详细帧保留在通信日志，防止主线程因瞬时大量帧而阻塞。
inline bool shouldDisplayRawFrame(bool generalInterrogationActive)
{
    return !generalInterrogationActive;
}

/// 启动等待框的终态判定。服务已经运行（包括重复启动）或启动失败回到停止态时，
/// 等待框都应立即结束；仅 Starting 等非终态继续等待。
template<typename State>
bool serverStartHasFinished(State state, State stoppedState, State runningState)
{
    return state == stoppedState || state == runningState;
}

// ---------------------------------------------------------------------------
// inline 实现
// ---------------------------------------------------------------------------

inline double nextAutoValue(AutoMode mode, double current, double step,
                            double minV, double maxV, int tick, double rand01)
{
    switch (mode) {
    case AutoMode::Random: {
        // rand01 截断到 [0,1]，防御调用方传入越界值
        const double r = qBound(0.0, rand01, 1.0);
        return minV + r * (maxV - minV);
    }
    case AutoMode::Sine: {
        const double mid = (maxV + minV) / 2.0;
        const double amp = (maxV - minV) / 2.0;
        return mid + amp * qSin(tick * 0.1);
    }
    case AutoMode::Periodic:
    default: {
        double next = current + step;
        if (next > maxV)
            next = minV;
        if (next < minV)
            next = maxV;
        return next;
    }
    }
}

inline bool pointMatchesFilter(const QString &filterIed, int filterType,
                               const QString &filterFc, const QString &keyword,
                               const QString &ied, int pointType,
                               const QString &fc, const QString &ref,
                               const QString &desc)
{
    if (!filterIed.isEmpty() && filterIed != QStringLiteral("全部")
            && ied != filterIed)
        return false;
    if (filterType > 0 && pointType != filterType)
        return false;
    if (!filterFc.isEmpty() && filterFc != QStringLiteral("全部")
            && fc.compare(filterFc, Qt::CaseInsensitive) != 0)
        return false;
    const QString kw = keyword.trimmed();
    if (!kw.isEmpty()
            && !ref.contains(kw, Qt::CaseInsensitive)
            && !desc.contains(kw, Qt::CaseInsensitive))
        return false;
    return true;
}

inline bool pointHasReceiver(bool mmsIedConnected, bool gooseRunning,
                             const QStringList &gooseReferences, const QString &reference)
{
    if (mmsIedConnected)
        return true;
    return gooseRunning && !reference.isEmpty() && gooseReferences.contains(reference);
}

} // namespace Iec61850Simu
