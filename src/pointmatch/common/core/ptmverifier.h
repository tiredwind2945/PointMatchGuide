#pragma once

#include <QtGlobal>

/// 对点判定规则（纯逻辑，可独立测试）
class PtmVerifier
{
public:
    /// 遥信判定：值一致 + 品质合格（IV/OV/BL/SB/NT 任一位置位即不合格，IEC 60870-5-101 QDS）
    static bool verifyYX(bool sent, bool recv, quint8 quality, bool requireGood);

    /// 遥测判定：相对误差 ≤ 阈值 + 品质合格（IV/OV/BL/SB/NT 任一位置位即不合格）；errPct 输出误差（%）
    static bool verifyYC(double sent, double recv, double thresholdPct,
                         quint8 quality, bool requireGood, double *errPct);
};
