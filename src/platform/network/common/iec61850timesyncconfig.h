#pragma once

#include <QJsonObject>
#include <QString>

struct ReceiverNetworkPlan;

/// IEC 61850 服务启动前的一次性 SNTP 系统校时配置。
struct Iec61850TimeSyncConfig
{
    bool enabled = false;
    QString serverIp;
    QString interfaceName;
};

namespace Iec61850TimeSyncConfigPolicy {

/// 返回数据库使用的稳定模式名，避免各页面散落字符串判断。
QString modeName(bool enabled);
bool isEnabledMode(const QString &mode);

/// 校验编辑器可独立判断的字段；网段、地址冲突在加入网络方案时校验。
QString validateInput(const Iec61850TimeSyncConfig &config, bool directLink,
                      const QString &carrierInterface);

/// 将对时装置加入既有接收方方案；同 IP、同网卡时复用已有对端和路由。
/// 从所选网络腿、直连接收方网卡或系统已配置的独立网卡解析 SNTP 源 IPv4；不修改系统配置。
QString sourceAddress(const Iec61850TimeSyncConfig &config, const ReceiverNetworkPlan &plan);
QString appendToPlan(const Iec61850TimeSyncConfig &config,
                     ReceiverNetworkPlan *plan);

/// 校验提权请求中的对时配置与已经编码的网络方案完全一致。
QString validatePlanMembership(const Iec61850TimeSyncConfig &config,
                               const ReceiverNetworkPlan &plan);

/// 提权辅助进程使用的受控 JSON 编解码，不接受额外命令或平台参数。
QJsonObject encode(const Iec61850TimeSyncConfig &config);
bool decode(const QJsonObject &object, Iec61850TimeSyncConfig *config);

} // namespace Iec61850TimeSyncConfigPolicy
