#pragma once

#include <QString>

/// 运行平台的网络配置能力描述；发行版细节不向 UI 扩散。
struct NetworkPlatformInfo
{
    QString id;
    QString versionId;
    QString name;
    bool staticConfigurationSupported = false;
};

/// 单张网卡的静态 IPv4 配置请求。
struct NetworkConfigurationRequest
{
    QString interfaceName;
    QString ip;
    QString netmask;
    QString gateway;
};

/// 平台网络执行结果；失败必须携带可展示的诊断信息。
struct NetworkConfigurationResult
{
    bool success = false;
    QString error;
};

namespace NetworkConfigurationExecutor {

/// 与操作系统无关的输入校验，执行器和测试共用。
QString validate(const NetworkConfigurationRequest &request);

/// 返回当前运行平台及其静态配置支持状态。
NetworkPlatformInfo currentPlatform();

/// 同步应用静态网络配置；只能在管理员助手或已提权进程中调用。
NetworkConfigurationResult applyStatic(const NetworkConfigurationRequest &request);

} // namespace NetworkConfigurationExecutor
