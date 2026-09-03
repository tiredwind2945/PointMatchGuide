#include "simulation/core/simu104commandpolicy.h"

#include <QCoreApplication>
#include <QDebug>

namespace {

bool check(bool condition, const char *message)
{
    if (!condition) qCritical() << message;
    return condition;
}

// 线上 IOA 换算策略：正常、边界与异常（含历史溢出缺陷回归）输入。
bool testWireIoa()
{
    bool ok = true;

    // 正常：不加偏移原样透传；加偏移叠加 0x6000。
    quint32 wire = 0xFFFFFFFFu;
    ok &= check(simu104WireIoa(1, false, &wire) && wire == 1,
                "raw IOA without offset must pass through");
    ok &= check(simu104WireIoa(100, true, &wire) && wire == 100 + 0x6000,
                "manual small IOA must gain NARI offset");
    ok &= check(simu104WireIoa(0x6100, true, &wire) && wire == 0x6100 + 0x6000,
                "offset applies on top of any valid raw IOA");

    // 边界：24 位上限，加偏移后恰好触顶仍合法。
    ok &= check(simu104WireIoa(0xFFFFFF, false, &wire) && wire == 0xFFFFFF,
                "max 24-bit IOA without offset must be accepted");
    ok &= check(simu104WireIoa(0xFFFFFF - 0x6000, true, &wire)
                && wire == 0xFFFFFF,
                "raw IOA reaching exactly max after offset must be accepted");

    // 异常：加偏移越限必须拒绝（旧实现先加后校验，存在有符号溢出回绕放行）。
    ok &= check(!simu104WireIoa(0xFFFFFF - 0x6000 + 1, true, &wire),
                "IOA overflowing past max after offset must be rejected");
    ok &= check(!simu104WireIoa(0xFFFFFF, true, &wire),
                "max IOA plus offset must be rejected");
    ok &= check(!simu104WireIoa(16777216, false, &wire),
                "IOA beyond 24-bit range must be rejected");
    ok &= check(!simu104WireIoa(2147483647, true, &wire),
                "INT_MAX input must be rejected instead of signed-overflowing");

    // 异常：0 与负数一律拒绝；失败时不得改写输出参数。
    wire = 7;
    ok &= check(!simu104WireIoa(0, false, &wire) && wire == 7,
                "zero IOA must be rejected without touching out-param");
    ok &= check(!simu104WireIoa(-1, true, &wire),
                "negative IOA must be rejected");

    // 输出指针可空，仅做合法性判断。
    ok &= check(simu104WireIoa(42, false), "null out-param must still validate");
    return ok;
}

// 在途命令上下文：归属匹配、防 IOA=0 误匹配与整体复位语义。
bool testCommandContext()
{
    bool ok = true;

    // 初始状态无在途命令：任何回调都不匹配（含 IOA=0 的迟到确认）。
    Simu104CommandContext ctx;
    ok &= check(!ctx.matches(0, false), "fresh context must not match IOA=0 callback");
    ok &= check(!ctx.matches(0x1234, false), "fresh context must not match anything");

    // 预置上下文：同 IOA 同类型才命中，类型或地址不同均不命中。
    ctx.begin(0x1234, false, true, false);
    ok &= check(ctx.matches(0x1234, false), "matching IOA/type must hit");
    ok &= check(!ctx.matches(0x1234, true), "type mismatch must not hit");
    ok &= check(!ctx.matches(0x1235, false), "ioa mismatch must not hit");
    ok &= check(ctx.isPreset && !ctx.isCancel, "preset flags must be preserved for consumer");

    // 复位后回到无在途状态。
    ctx.reset();
    ok &= check(!ctx.matches(0x1234, false), "reset context must not match anymore");

    // 新命令覆盖旧上下文，撤销语义可正确记录。
    ctx.begin(0x10, true, false, true);
    ok &= check(ctx.matches(0x10, true) && ctx.isCancel && !ctx.isPreset,
                "cancel context must overwrite previous command");

    // 无在途时收到 IOA=0 回调不得命中（回归：残留标志曾被 IOA=0 回调误消费）。
    ctx.begin(0, true, false, false);
    ok &= check(!ctx.matches(0, true), "begin with ioa=0 must stay unmatched");
    return ok;
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    if (!testWireIoa()) return 1;
    if (!testCommandContext()) return 2;
    return 0;
}
