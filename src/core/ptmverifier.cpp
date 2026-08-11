#include "ptmverifier.h"

#include <QtMath>

// IEC 60870-5-101 QDS 中表示“品质不可信”的位集合：
//   bit7 IV 无效 / bit6 OV 溢出 / bit4 BL 封锁 / bit3 SB 取代 / bit2 NT 非当前值
// requireQualityGood 时任一位置位均判不合格，避免把溢出/封锁数据当作 GOOD 放行
static const quint8 kBadQualityMask = 0x80 | 0x40 | 0x10 | 0x08 | 0x04;

bool PtmVerifier::verifyYX(bool sent, bool recv, quint8 quality, bool requireGood)
{
    if (requireGood && (quality & kBadQualityMask))
        return false;   // 品质不可信（IV/OV/BL/SB/NT）
    return sent == recv;
}

bool PtmVerifier::verifyYC(double sent, double recv, double thresholdPct,
                           quint8 quality, bool requireGood, double *errPct)
{
    if (requireGood && (quality & kBadQualityMask))
        return false;   // 品质不可信（IV/OV/BL/SB/NT）

    // 相对误差：以 |发送值| 为基准（发送值为 0 时按绝对值判断）
    const double base = qMax(qAbs(sent), 1.0);
    const double err = qAbs(sent - recv) / base * 100.0;
    if (errPct) *errPct = err;
    return err <= thresholdPct;
}
