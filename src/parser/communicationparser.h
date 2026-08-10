#pragma once

#include <QDomElement>
#include "communicationinfo.h"

// 底层 XML 解析模块：仅负责解析 <Communication> 网络通信配置。
// 不解析 IED/LN/DO/DA、不解析点表、不含业务逻辑（如 A/B 网判定），
// 由上层模块消费 CommunicationInfo 做业务处理。
class CommunicationParser
{
public:
    // 解析整个 Communication 节点；节点不存在时返回 false
    bool parse(const QDomElement &communicationElement);

    // 获取解析结果
    const CommunicationInfo &communication() const;

    // 清空解析结果
    void clear();

private:
    // 解析一个 <SubNetwork>，结果追加到 m_info.subnetworks
    bool parseSubNetwork(const QDomElement &subElement);
    // 解析一个 <ConnectedAP>，结果追加到 subInfo.connectedAPs
    bool parseConnectedAP(const QDomElement &capElement, SubNetworkInfo &subInfo);
    // 解析 <Address> 下的 <P> 节点（IP/子网/网关/MAC）
    void parseAddress(const QDomElement &addrElement, AddressInfo &addrInfo);
    // 解析 <ConnectedAP> 下的 <GSE> 节点（GOOSE 通信参数，追加到 capInfo.gses）
    void parseGse(const QDomElement &gseElement, ConnectedAPInfo &capInfo);
    // 解析 <GSE>/<Address> 下的 <P> 节点（MAC/APPID/VLAN-ID/VLAN-PRIORITY）
    void parseGseAddress(const QDomElement &addrElement, GseInfo &gseInfo);
    // 解析 <MinTime>/<MaxTime> 元素（按 unit 换算为毫秒）
    static quint32 parseTimeMillis(const QDomElement &timeElement);

private:
    CommunicationInfo m_info;
};
