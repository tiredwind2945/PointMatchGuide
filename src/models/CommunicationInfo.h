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

// 一个 ConnectedAP 条目：IED 接入点 + 其通信地址
struct ConnectedAPInfo
{
    QString iedName;
    QString apName;

    AddressInfo address;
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
