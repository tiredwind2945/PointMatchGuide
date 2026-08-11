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
        return QStringLiteral("预验收架构：在调度数据网未连通之前，由厂站自动化联调仪"
                              "以模拟主站方式工作，在验收监控后台的同时，站内人员通过"
                              "继保仪加量实发点位，提前完成对厂站侧远动机的验收核对。");
    if (mode == QLatin1String(kFormal))
        return QStringLiteral("正式闭环架构：主站自动对点模块支持任务创建下发、画面智能"
                              "识别、自动间隔切换、结果比对与报告管理；厂站自动化联调仪"
                              "支持SCD/RCD文件解析、104规约解析、站内报文模拟上送与静态"
                              "校验。两侧经调度数据网交互，完成主子站信息闭环验证。");
    return QStringLiteral("站内单机闭环架构：模拟保护测控装置同时连接远动机与监控后台，"
                          "并模拟调度主站形成闭环。导入SCD、主站点表与远动RCD文件后，"
                          "以200ms间隔向网关机与监控后台发送遥信；网关机转发至模拟主站，"
                          "监控后台生成遥信日志，最终以主站点表为基准逐点比对，"
                          "完成远动转发信息的动态校核（默认）。");
}

QString defaultMode()
{
    return QLatin1String(kStation);
}

}  // namespace ProjectMode
