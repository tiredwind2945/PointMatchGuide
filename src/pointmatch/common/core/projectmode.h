#pragma once

#include <QString>

/// 厂站端对点工作模式（按《主厂站自动化信息智能对点解决方案》划分）
///
/// 模式作为工程属性同时保存于工程配置与工程库。界面层通过 UiPolicy
/// 统一读取能力开关，避免在各页面散布字符串判断。
namespace ProjectMode {

/// 主窗口中由模式决定的厂站端能力集合。
struct UiPolicy
{
    bool simulator104 = false;       ///< 本工具作为 104 模拟主站
    bool simulator61850 = false;     ///< 本工具模拟间隔层装置
    bool localPointMatch = false;    ///< 使用本机 104+61850 闭环自动对点
    bool backendVerification = false;///< 导入并核对监控后台日志
    bool channel104 = false;
    bool channel61850 = false;
    bool channelBackend = false;
    bool masterStationPointMatch = false;   ///< 接收 104 点位并映射转发到 IEC 61850
    bool sequenceForwarding = false;        ///< 按 RCD 类型内顺序转发遥信或遥测
    int max104Channels = 0;                 ///< 本模式最多可配置和连接的 104 对端数
    bool creationRequiresScd = true;        ///< 新建工程是否必须导入 SCD 并选择 IED
};

/// 站内远动校核（默认）：单机闭环全功能（主站模拟、装置模拟、自动对点、后台验证）
constexpr const char *kStationRemoteCheck = "station_remote_check";
/// 主站模拟预验收：本工具模拟主站，接收真实装置或继保仪发送的点位。
constexpr const char *kMasterStationSimulation = "master_station_simulation";
/// 主厂站自动对点：厂站侧接收主站 104 初始化及逐点数据，并映射更新 61850 模型。
constexpr const char *kMasterStationPointMatch = "master_station_point_match";
/// 顺序转发：按 RCD 遥信或遥测的类型内顺序更新 IEC 61850 模型。
constexpr const char *kSequenceForwarding = "sequence_forwarding";

/// 模式显示名（界面展示用）
QString displayName(const QString &mode);
/// 模式说明（下拉 tooltip / 选择对话框说明）
QString description(const QString &mode);
/// 默认模式（站内远动校核）
QString defaultMode();
/// 判断是否为已支持的模式标识
bool isValid(const QString &mode);
/// 将未知或空模式归一化为默认模式
QString normalize(const QString &mode);
/// 返回指定模式在本厂站端程序中的能力策略
UiPolicy uiPolicy(const QString &mode);

}  // namespace ProjectMode
