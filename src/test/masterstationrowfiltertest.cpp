#include "pointmatch/masterstationpointmatch/core/masterstationrowfilter.h"

#include <QCoreApplication>
#include <QDebug>

namespace {

bool check(bool condition, const char *message)
{
    if (!condition) qCritical() << message;
    return condition;
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    Q_UNUSED(app);

    using namespace MasterStationRowFilter;

    // ---- 类型筛选：正常输入 ----
    if (!check(typeMatches(TypeAll, QStringLiteral("遥信")), "type All must accept YX")) return 1;
    if (!check(typeMatches(TypeAll, QString()), "type All must accept empty text")) return 1;
    if (!check(typeMatches(TypeYX, QStringLiteral("遥信")), "type YX must accept 遥信")) return 1;
    if (!check(typeMatches(TypeYC, QStringLiteral("遥测")), "type YC must accept 遥测")) return 1;
    if (!check(typeMatches(TypeYK, QStringLiteral("遥控")), "type YK must accept 遥控")) return 1;
    if (!check(typeMatches(TypeYT, QStringLiteral("遥调")), "type YT must accept 遥调")) return 1;
    // ---- 类型筛选：边界与异常输入 ----
    if (!check(!typeMatches(TypeYX, QStringLiteral("遥测")), "type YX must reject 遥测")) return 1;
    if (!check(!typeMatches(TypeYC, QStringLiteral("遥信")), "type YC must reject 遥信")) return 1;
    if (!check(!typeMatches(TypeYX, QString()), "type YX must reject empty text")) return 1;
    // 遥控/遥调行不得混入遥信/遥测筛选结果
    if (!check(!typeMatches(TypeYX, QStringLiteral("遥控"))
                   && !typeMatches(TypeYC, QStringLiteral("遥控")),
               "type YX/YC must reject 遥控")) return 1;
    if (!check(typeMatches(99, QStringLiteral("遥信")), "unknown type index falls back to All")) return 1;

    // ---- 状态筛选：正常输入（每种状态在自身筛选下可见）----
    const struct { int index; QString text; } kStatuses[] = {
        {StatusUpdated, QStringLiteral("模型已更新")},
        {StatusPaused, QStringLiteral("暂停期间收到")},
        {StatusAbnormal, QStringLiteral("未映射")},
        {StatusAbnormal, QStringLiteral("映射歧义")},
        {StatusAbnormal, QStringLiteral("数据无效")},
        {StatusAbnormal, QStringLiteral("发送失败")},
        {StatusAbnormal, QStringLiteral("不可转发")},
    };
    for (const auto &s : kStatuses) {
        if (!check(statusMatches(s.index, s.text), "status must match its own filter")) return 1;
    }

    // ---- 状态筛选：口径排除项 ----
    // 待接收/模型已更新/暂停期间收到不属于“异常”
    if (!check(!statusMatches(StatusAbnormal, QStringLiteral("待接收")),
               "待接收 is not abnormal")) return 1;
    if (!check(!statusMatches(StatusAbnormal, QStringLiteral("模型已更新")),
               "模型已更新 is not abnormal")) return 1;
    if (!check(!statusMatches(StatusAbnormal, QStringLiteral("暂停期间收到")),
               "暂停期间收到 is not abnormal")) return 1;
    if (!check(!statusMatches(StatusAbnormal, QString()),
               "empty status (pre-filled wait row) is not abnormal")) return 1;
    // 模型已更新筛选只显示自身
    if (!check(!statusMatches(StatusUpdated, QStringLiteral("待接收")),
               "更新筛选必须排除待接收行")) return 1;
    if (!check(!statusMatches(StatusUpdated, QStringLiteral("未映射")),
               "更新筛选必须排除异常行")) return 1;
    // 暂停筛选只显示自身
    if (!check(!statusMatches(StatusPaused, QStringLiteral("模型已更新")),
               "暂停筛选必须排除已更新行")) return 1;
    // 全部筛选显示一切（含空状态）
    if (!check(statusMatches(StatusAll, QString()), "status All must accept empty text")) return 1;
    if (!check(statusMatches(StatusAll, QStringLiteral("任意新状态")),
               "status All must accept unknown text")) return 1;

    // ---- 组合筛选：类型与状态同时生效 ----
    if (!check(rowMatches(TypeYX, StatusUpdated, QStringLiteral("遥信"),
                          QStringLiteral("模型已更新")),
               "combined filter accepts matching row")) return 1;
    if (!check(!rowMatches(TypeYX, StatusUpdated, QStringLiteral("遥测"),
                           QStringLiteral("模型已更新")),
               "combined filter rejects wrong type")) return 1;
    if (!check(!rowMatches(TypeYX, StatusUpdated, QStringLiteral("遥信"),
                           QStringLiteral("未映射")),
               "combined filter rejects wrong status")) return 1;
    return 0;
}
