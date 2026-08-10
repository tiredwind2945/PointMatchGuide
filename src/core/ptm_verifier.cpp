#include "ptm_verifier.h"

#include <QtMath>

bool PtmVerifier::verifyYX(bool sent, bool recv, quint8 quality, bool requireGood)
{
    if (requireGood && (quality & 0x80))
        return false;   // 品质无效（IV，IEC 60870-5-101 QDS bit7=0x80）
    return sent == recv;
}

bool PtmVerifier::verifyYC(double sent, double recv, double thresholdPct,
                           quint8 quality, bool requireGood, double *errPct)
{
    if (requireGood && (quality & 0x80))
        return false;   // 品质无效（IV，IEC 60870-5-101 QDS bit7=0x80）

    // 相对误差：以 |发送值| 为基准（发送值为 0 时按绝对值判断）
    const double base = qMax(qAbs(sent), 1.0);
    const double err = qAbs(sent - recv) / base * 100.0;
    if (errPct) *errPct = err;
    return err <= thresholdPct;
}
