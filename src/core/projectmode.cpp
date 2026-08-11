#include "projectmode.h"

namespace ProjectMode {

QString displayName(const QString &mode)
{
    if (mode == QLatin1String(kMasterSim))
        return QStringLiteral("模拟主站对点");
    if (mode == QLatin1String(kFormal))
        return QStringLiteral("主厂站自动对点");
    return QStringLiteral("站内远动校核");
}

QString description(const QString &mode)
{
    if (mode == QLatin1String(kMasterSim))
        return QStringLiteral("调度数据网未连通时，模拟主站配合继保仪实发，"
                              "提前验收厂站侧远动机（隐藏后台验证）。");
    if (mode == QLatin1String(kFormal))
        return QStringLiteral("调度数据网已连通，配合主站自动对点模块"
                              "下发任务进行正式闭环验收。");
    return QStringLiteral("单机闭环：模拟装置+模拟主站，全链路自动对点，"
                          "并与监控后台告警文件交叉验证（默认）。");
}

QString defaultMode()
{
    return QLatin1String(kStation);
}

}  // namespace ProjectMode
