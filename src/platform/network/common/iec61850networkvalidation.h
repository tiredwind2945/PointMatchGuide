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
    /// Client 源地址使用完整十进制 IPv4；空值是否允许由调用方的路由模式决定。
    static QString validateClientAddress(const QString &ip, const QString &label,
                                         bool required = false);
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
