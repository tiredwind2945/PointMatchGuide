#pragma once

#include <QString>
#include <QStringList>

/// IEC 61850 服务端单侧网络输入。
struct Iec61850NetworkSettings
{
    QString netcard;
    QString ip;
    QString mask;
    QString gateway;
};

/// 无 UI、无系统调用的 IEC 61850 网络输入校验。
class Iec61850NetworkValidation
{
public:
    /// 完整十进制 IPv4 语法；不限制地址用途，允许回环地址。
    static QString validateIpv4Address(const QString &ip, const QString &label,
                                       bool required = true);
    /// 连续且非零的四段十进制子网掩码，允许 /32。
    static QString validateSubnetMask(const QString &mask, const QString &label);
    /// 完整十进制单播 IPv4。104 本地联调可显式允许回环。
    static QString validateClientAddress(const QString &ip, const QString &label,
                                         bool required = false, bool allowLoopback = false);
    static bool isSubnetBroadcast(const QString &ip, const QString &localIp,
                                  const QString &mask);
    /// 校验两个接收方地址及重复地址，供页面保存和路由应用共用。
    static QString validateClientReceivers(const QString &remoteIp, const QString &backendIp,
                                           bool required = false);

    /// 成功返回空字符串，失败返回可直接展示的中文原因。
    static QString validate(const Iec61850NetworkSettings &settings);

    /// 增量网络应用可能把本机 IP 添加为辅助地址；启动要求地址存在，不要求它是首个地址。
    static QString validateBoundServiceAddresses(const QString &localIp,
        const QStringList &iedIps, const QStringList &actualIps);

    /// 校验 A/B 双网不能复用同一网卡或同一地址。
    static QString validateDualNetwork(const Iec61850NetworkSettings &networkA,
                                       const Iec61850NetworkSettings &networkB);

    /// 判断 IPv4 地址是否属于指定掩码形成的同一网段。
    static bool isSameSubnet(const QString &leftIp, const QString &rightIp,
                             const QString &mask);
};
