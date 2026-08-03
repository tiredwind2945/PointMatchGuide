#pragma once

#include <QString>
#include <QList>

// 单个 ConnectedAP 的通信地址（IP 可能为空，如 GOOSE/SV 仅配置 MAC）
struct AddressInfo
{
    QString ip;
    QString subnet;
    QString gateway;
    QString mac;
};

// GOOSE 通信参数（<ConnectedAP>/<GSE> 节点，字段来自其 <Address>/<P> 与 MinTime/MaxTime）
struct GseInfo
{
    QString ldInst;        // GSE 所在 LDevice 实例
    QString cbName;        // 关联的 GSEControl 控制块名
    QString mac;           // GOOSE 组播 MAC（如 01-0C-CD-01-00-01）
    QString appId;         // APPID（十六进制字符串，如 0001）
    quint16 vlanId = 0;           // VLAN-ID（0 表示不带 VLAN 标签）
    quint8  vlanPriority = 0;     // VLAN-PRIORITY（0-7）
    quint32 minTime = 0;          // MinTime（毫秒，0 表示未配置）
    quint32 maxTime = 0;          // MaxTime（毫秒，心跳间隔，0 表示未配置）
};

// 一个 ConnectedAP 条目：IED 接入点 + 其通信地址
struct ConnectedAPInfo
{
    QString iedName;
    QString apName;

    AddressInfo address;

    // 该接入点下的 GOOSE 通信配置（一个接入点可配置多个 GSE 控制块）
    QList<GseInfo> gses;
};

// 一个 SubNetwork 下的所有 ConnectedAP（type 允许为空）
struct SubNetworkInfo
{
    QString name;
    QString type;

    QList<ConnectedAPInfo> connectedAPs;
};

// <Communication> 节点的解析结果（保持 XML 原始结构，同一 IED 不去重）
struct CommunicationInfo
{
    QList<SubNetworkInfo> subnetworks;
};
