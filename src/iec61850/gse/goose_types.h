#pragma once

#include <QString>
#include <QVector>
#include <QVariant>

/// GOOSE 相关纯数据结构（协议层，不依赖 Qt Widget）

/// GOOSE 发布通道：由 SCD 的 GSEControl + Communication/GSE 合并而来
struct GooseChannel
{
    QString iedName;          // 发布 IED
    QString ldInst;           // LDevice 实例
    QString cbName;           // GOOSE 控制块名
    QString gocbRef;          // 控制块完整引用（IED/LD/LLN0$GO$CB）
    QString datSet;           // DataSet 名
    QString goID;             // 应用标识字符串（通常 = appID 属性）
    QString appId;            // 2 字节 APPID（十六进制字符串，如 "0001"）
    quint32 confRev = 1;      // 配置版本
    quint16 vlanId = 0;       // VLAN-ID（0 表示无 VLAN 标签）
    quint8  vlanPriority = 0; // VLAN 优先级（0-7）
    QString multicastMac;     // 组播 MAC（如 01-0C-CD-01-00-01）
    QStringList refs;         // DataSet 内 FCDA 完整引用（与模型 reference 同格式）
    quint32 minTime = 0;      // 最小重发间隔（毫秒）
    quint32 maxTime = 0;      // 最大重发间隔/心跳（毫秒，0 用默认 1000）
};

/// GOOSE 报文（IEC 61850-8-1 IECGoosePdu 各字段）
struct GoosePdu
{
    QString gocbRef;                 // 控制块引用
    quint32 timeAllowedToLive = 0;   // 生存时间（毫秒）
    QString datSet;                  // DataSet 名
    QString goID;                    // 应用标识
    quint64 timestampMs = 0;         // 时间戳（1970 纪元毫秒，编码为 8 字节）
    quint32 stNum = 0;               // 状态序号（变位 +1）
    quint32 sqNum = 0;               // 顺序序号（每次发送 +1）
    bool test = false;               // 测试标志
    quint32 confRev = 0;             // 配置版本
    bool ndsCom = false;             // 数据集未被应用确认标志
    quint32 numDatSetEntries = 0;    // 数据集条目数
    QVector<QVariant> allData;       // 数据集值（与 DataSet FCDA 顺序一一对应）
};
