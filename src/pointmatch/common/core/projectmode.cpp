#include "projectmode.h"

namespace ProjectMode {

QString displayName(const QString &mode)
{
    if (mode == QLatin1String(kMasterStationSimulation))
        return QStringLiteral("主站模拟预验收");
    if (mode == QLatin1String(kMasterStationPointMatch))
        return QStringLiteral("主厂站自动对点");
    if (mode == QLatin1String(kSequenceForwarding))
        return QStringLiteral("顺序转发模式");
    return QStringLiteral("站内远动校核");
}

QString description(const QString &mode)
{
    if (mode == QLatin1String(kMasterStationSimulation))
        return QStringLiteral("主站模拟预验收架构：在调度数据网未连通之前，由厂站自动化联调仪"
                              "以模拟主站方式工作，在验收监控后台的同时，站内人员通过"
                              "继保仪加量实发点位，提前完成对厂站侧远动机的验收核对。");
    if (mode == QLatin1String(kMasterStationPointMatch))
        return QStringLiteral("主厂站自动对点架构：本工具接收主站侧发送的 104 点位数据，"
                              "依据主站点表、RCD 与 SCD 的映射关系更新 IEC 61850 模型，"
                              "并将数据发送给通信网关机或远动机。主站任务创建、画面识别"
                              "和结果判定由另一套主站程序负责。");
    if (mode == QLatin1String(kSequenceForwarding))
        return QStringLiteral("顺序转发模式：以 RCD 中遥信或遥测各自的顺序为基准，"
                              "通过 RCD 与 SCD 映射定位 IEC 61850 数据对象，由本工具"
                              "逐点更新模拟 IED 数据，供通信网关机或远动机采集转发。"
                              "每次只执行当前遥信或遥测页面的任务，不包含 IEC 104 闭环验收。");
    return QStringLiteral("站内单机闭环架构：模拟保护测控装置同时连接远动机与监控后台，"
                          "并模拟调度主站形成闭环。导入SCD、主站点表与远动RCD文件后，"
                          "以默认200ms间隔（可设置）逐点向网关机与监控后台发送一次遥信变位；网关机转发至模拟主站，"
                          "监控后台生成遥信日志，最终以主站点表名称为依据，将模拟主站"
                          "实际收到的遥信与后台日志逐条比对，"
                          "完成远动转发信息的动态校核（默认）。");
}

QString defaultMode()
{
    return QLatin1String(kStationRemoteCheck);
}

bool isValid(const QString &mode)
{
    return mode == QLatin1String(kStationRemoteCheck)
        || mode == QLatin1String(kMasterStationSimulation)
        || mode == QLatin1String(kMasterStationPointMatch)
        || mode == QLatin1String(kSequenceForwarding);
}

QString normalize(const QString &mode)
{
    return isValid(mode) ? mode : defaultMode();
}

UiPolicy uiPolicy(const QString &mode)
{
    const QString normalized = normalize(mode);
    if (normalized == QLatin1String(kMasterStationSimulation)) {
        // 现场由继保仪或真实装置发点，本工具仅承担模拟主站和记录。
        return {true, false, false, false, true, false, false, false, false, 4, false};
    }
    if (normalized == QLatin1String(kMasterStationPointMatch)) {
        // 主厂站自动对点隐藏人工 104 模拟页，使用独立的 104 接收转 61850 工作台。
        return {false, true, false, false, true, true, false, true, false, 1};
    }
    if (normalized == QLatin1String(kSequenceForwarding)) {
        // 顺序转发只模拟 IEC 61850 上行数据，不建立本工具主动连接后台的通道。
        return {false, true, false, false, false, true, false, false, true, 0};
    }
    return {true, true, true, true, true, true, true, false, false, 4};
}

}  // namespace ProjectMode
