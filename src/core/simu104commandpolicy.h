#pragma once

#include <QtGlobal>

/// 104 线上信息体地址上限（24 位）
inline constexpr quint32 kSimu104MaxIoa = 0xFFFFFFu;
/// 南瑞段偏移（遥控/遥调手输地址可选叠加）
inline constexpr quint32 kSimu104NariOffset = 0x6000u;

/// 计算遥控/遥调线上 IOA：可选叠加南瑞段偏移并做 24 位范围校验。
///
/// 加偏移前先做上限判断，杜绝有符号溢出回绕导致非法地址被放行。
/// \param rawIoa         用户输入或点表选择的原始 IOA（必须为正）
/// \param withNariOffset 是否叠加 +0x6000 南瑞段偏移
/// \param wireIoa        输出：合法时的线上地址
/// \return 输入合法返回 true；越界或加偏移后超限返回 false
inline bool simu104WireIoa(int rawIoa, bool withNariOffset, quint32 *wireIoa = nullptr)
{
    // 负数、0 与超出 24 位表示范围的输入一律拒绝
    if (rawIoa <= 0 || rawIoa > static_cast<int>(kSimu104MaxIoa))
        return false;
    quint32 value = static_cast<quint32>(rawIoa);
    if (withNariOffset) {
        // 关键：先比较再加法，避免 rawIoa + 0x6000 的有符号回绕（UB/误放行）
        if (value > kSimu104MaxIoa - kSimu104NariOffset)
            return false;
        value += kSimu104NariOffset;
    }
    if (wireIoa)
        *wireIoa = value;
    return true;
}

/// 独立调试对话框单步遥控/遥调的在途命令上下文。
///
/// 记录最近一次 UI 发出的预置/执行/撤销参数，用于完成回调的归属匹配；
/// 命中后整体复位，避免残留的类型/阶段标志被后续 IOA=0 的迟到回调误匹配。
struct Simu104CommandContext
{
    quint32 ioa = 0;        ///< 在途命令 IOA；0 表示当前无在途命令
    bool isYt = false;      ///< true=遥调(C_SE_NC_1)，false=遥控(C_SC_NA_1)
    bool isPreset = false;  ///< 最近一次发送为预置（选择）
    bool isCancel = false;  ///< 最近一次发送为撤销

    /// 记录一次新发出的单步命令（覆盖旧上下文）。
    void begin(quint32 cmdIoa, bool yt, bool preset, bool cancel)
    {
        ioa = cmdIoa;
        isYt = yt;
        isPreset = preset;
        isCancel = cancel;
    }

    /// 清空上下文（连接断开或回调已消费后调用）。
    void reset()
    {
        ioa = 0;
        isYt = false;
        isPreset = false;
        isCancel = false;
    }

    /// 完成回调是否属于本上下文。
    ///
    /// 无在途命令（ioa==0）时恒不匹配，防止 IOA=0 的回调误命中。
    bool matches(quint32 cbIoa, bool cbIsYt) const
    {
        return ioa != 0 && ioa == cbIoa && isYt == cbIsYt;
    }
};
