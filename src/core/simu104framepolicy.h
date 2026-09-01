#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>

/// 根据 IEC 60870-5-104 APDU 控制域与 ASDU 类型标识返回页面功能分类。
/// 总召窗口内的数据帧统一归入“总召”，便于现场一次导出完整召唤过程。
inline QString simu104FrameFunction(const QByteArray &raw, bool generalInterrogationActive)
{
    if (raw.size() < 6 || static_cast<quint8>(raw.at(0)) != 0x68)
        return QStringLiteral("104通信");

    const quint8 control = static_cast<quint8>(raw.at(2));
    if ((control & 0x03u) == 0x03u) {
        if (control == 0x43u || control == 0x83u)
            return QStringLiteral("测试帧");
        return QStringLiteral("链路管理");
    }
    if ((control & 0x01u) != 0u)
        return QStringLiteral("链路管理");
    if (raw.size() < 7)
        return QStringLiteral("104通信");

    const quint8 type = static_cast<quint8>(raw.at(6));
    if (type == 100u || type == 101u || generalInterrogationActive)
        return QStringLiteral("总召");
    if ((type >= 1u && type <= 8u) || type == 20u || (type >= 30u && type <= 33u))
        return QStringLiteral("遥信");
    if ((type >= 9u && type <= 14u) || type == 21u || (type >= 34u && type <= 36u))
        return QStringLiteral("遥测");
    if (type >= 45u && type <= 51u)
        return QStringLiteral("遥控/遥调");
    if (type == 70u)
        return QStringLiteral("初始化");
    if (type == 103u)
        return QStringLiteral("对时");
    if (type == 104u || type == 107u)
        return QStringLiteral("测试帧");
    if (type == 105u)
        return QStringLiteral("链路管理");
    return QStringLiteral("104通信");
}

inline QStringList simu104FrameFunctionFilters()
{
    return {QStringLiteral("总召"), QStringLiteral("遥信"), QStringLiteral("遥测"),
            QStringLiteral("遥控/遥调"), QStringLiteral("对时"), QStringLiteral("初始化"),
            QStringLiteral("链路管理"), QStringLiteral("测试帧"), QStringLiteral("104通信")};
}

/// 服务端收到总召激活请求后，后续应答数据应统一归入总召分类。
inline bool simu104StartsGeneralInterrogation(const QByteArray &raw)
{
    return raw.size() > 8 && static_cast<quint8>(raw.at(0)) == 0x68
        && static_cast<quint8>(raw.at(6)) == 100u
        && (static_cast<quint8>(raw.at(8)) & 0x3fu) == 6u;
}

/// 服务端发出总召激活终止后结束总召分类窗口。
inline bool simu104FinishesGeneralInterrogation(const QByteArray &raw)
{
    return raw.size() > 8 && static_cast<quint8>(raw.at(0)) == 0x68
        && static_cast<quint8>(raw.at(6)) == 100u
        && (static_cast<quint8>(raw.at(8)) & 0x3fu) == 10u;
}
