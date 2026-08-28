#pragma once

#include <QString>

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
    /// 成功返回空字符串，失败返回可直接展示的中文原因。
    static QString validate(const Iec61850NetworkSettings &settings);

    /// 校验 A/B 双网不能复用同一网卡或同一地址。
    static QString validateDualNetwork(const Iec61850NetworkSettings &networkA,
                                       const Iec61850NetworkSettings &networkB);

    /// 判断 IPv4 地址是否属于指定掩码形成的同一网段。
    static bool isSameSubnet(const QString &leftIp, const QString &rightIp,
                             const QString &mask);
};
