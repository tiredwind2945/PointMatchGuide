// 点类型常量与辅助函数单元测试（控制台程序，不依赖 GUI，无需网络）
// 覆盖评审项4 的回归：
//   1. PointType 五种常量取值唯一且有序（Unknown=0..YT=4）
//   2. pointTypeName：编号 → 中文名（含未知类型兜底）
//   3. pointTypeFromFc：SCD 功能码 ST/MX/CO/SP → 点类型
//   4. pointTypeFromName：中文名 → 点类型（未知返回 0）
//   5. 编号 ↔ 中文名往返一致
#include "projectdata/pointtypes.h"

#include <cstdio>

static int g_failures = 0;

#define CHECK(cond, msg)                                                             \
    do {                                                                             \
        if (cond) std::printf("OK:   %s\n", msg);                                    \
        else { std::printf("FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__);           \
               ++g_failures; }                                                       \
    } while (0)

int main()
{
    // ---- 1. 常量取值 ----
    CHECK(PointType::Unknown == 0, "Unknown 为 0");
    CHECK(PointType::YX      == 1, "YX 为 1");
    CHECK(PointType::YC      == 2, "YC 为 2");
    CHECK(PointType::YK      == 3, "YK 为 3");
    CHECK(PointType::YT      == 4, "YT 为 4");

    // ---- 2. 编号 → 中文名 ----
    CHECK(pointTypeName(PointType::YX) == QStringLiteral("遥信"), "1 → 遥信");
    CHECK(pointTypeName(PointType::YC) == QStringLiteral("遥测"), "2 → 遥测");
    CHECK(pointTypeName(PointType::YK) == QStringLiteral("遥控"), "3 → 遥控");
    CHECK(pointTypeName(PointType::YT) == QStringLiteral("遥调"), "4 → 遥调");
    CHECK(pointTypeName(PointType::Unknown) == QStringLiteral("未知(0)"), "0 → 未知(0) 兜底");
    CHECK(pointTypeName(99) == QStringLiteral("未知(99)"), "非法编号 → 未知(N) 兜底");

    // ---- 3. SCD 功能码 → 点类型 ----
    CHECK(pointTypeFromFc(QStringLiteral("ST")) == PointType::YX, "ST → 遥信");
    CHECK(pointTypeFromFc(QStringLiteral("MX")) == PointType::YC, "MX → 遥测");
    CHECK(pointTypeFromFc(QStringLiteral("CO")) == PointType::YK, "CO → 遥控");
    CHECK(pointTypeFromFc(QStringLiteral("SP")) == PointType::YT, "SP → 遥调");
    CHECK(pointTypeFromFc(QStringLiteral("BR")) == PointType::Unknown, "未知功能码 → Unknown");

    // ---- 4. 中文名 → 点类型 ----
    CHECK(pointTypeFromName(QStringLiteral("遥信")) == PointType::YX, "遥信 → 1");
    CHECK(pointTypeFromName(QStringLiteral("遥测")) == PointType::YC, "遥测 → 2");
    CHECK(pointTypeFromName(QStringLiteral("遥控")) == PointType::YK, "遥控 → 3");
    CHECK(pointTypeFromName(QStringLiteral("遥调")) == PointType::YT, "遥调 → 4");
    CHECK(pointTypeFromName(QStringLiteral("错误")) == PointType::Unknown, "未知名称 → Unknown");

    // ---- 5. 编号 ↔ 中文名往返 ----
    for (int t = PointType::YX; t <= PointType::YT; ++t) {
        const QString name = pointTypeName(t);
        const int back = pointTypeFromName(name);
        CHECK(back == t, QString("往返一致: %1 <-> %2").arg(t).arg(name).toUtf8().constData());
    }

    // ---- 6. 104 IOA 段偏移归一化（总召数据匹配关键）----
    CHECK(normalize104Ioa(PointType::YX, 5) == 5,           "遥信 IOA 无偏移（0x0001 段）");
    CHECK(normalize104Ioa(PointType::YC, 5) == 0x4005,      "遥测旧数据序号 → 加 0x4000");
    CHECK(normalize104Ioa(PointType::YC, 0x4005) == 0x4005, "遥测新数据含偏移保持不变");
    CHECK(normalize104Ioa(PointType::YC, 1) == 0x4001,      "遥测序号 1 → 0x4001");
    CHECK(normalize104Ioa(PointType::YC, 0) == 0,           "IOA=0 不动");
    CHECK(normalize104Ioa(PointType::YK, 5) == 5,           "遥控暂不换算（起始位置各工程不同）");
    CHECK(normalize104Ioa(PointType::Unknown, 0x4005) == 0x4005, "未知类型不动");

    std::printf("\n%s (%d 项失败)\n",
                g_failures == 0 ? "ALL PASS" : "HAS FAILURES", g_failures);
    return g_failures == 0 ? 0 : 1;
}
