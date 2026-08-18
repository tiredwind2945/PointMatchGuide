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
        return QStringLiteral("正式联调架构：本工具仅作为厂站端执行器，负责静态校核、"
                              "接收外部主站程序的任务、模拟间隔层装置报文并反馈执行状态。"
                              "任务创建、画面识别、自动间隔切换和主站结果判定均由另一套"
                              "主站程序负责。");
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

bool isValid(const QString &mode)
{
    return mode == QLatin1String(kStation)
        || mode == QLatin1String(kMasterSim)
        || mode == QLatin1String(kFormal);
}

QString normalize(const QString &mode)
{
    return isValid(mode) ? mode : defaultMode();
}

UiPolicy uiPolicy(const QString &mode)
{
    const QString normalized = normalize(mode);
    if (normalized == QLatin1String(kMasterSim)) {
        // 现场由继保仪或真实装置发点，本工具仅承担模拟主站和记录。
        return {true, false, false, false, true, false, false, false};
    }
    if (normalized == QLatin1String(kFormal)) {
        // 正式模式不在本工具内模拟主站，也不执行主站侧结果判定。
        return {false, true, false, false, false, true, false, true};
    }
    return {true, true, true, true, true, true, true, false};
}

}  // namespace ProjectMode
