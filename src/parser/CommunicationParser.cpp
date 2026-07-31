#include "CommunicationParser.h"

bool CommunicationParser::parse(const QDomElement &communicationElement)
{
    clear();

    // Communication 节点不存在 → 返回 false
    if (communicationElement.isNull())
        return false;

    // 遍历所有 <SubNetwork>
    QDomElement sub = communicationElement.firstChildElement("SubNetwork");
    while (!sub.isNull()) {
        if (!parseSubNetwork(sub))
            return false;
        sub = sub.nextSiblingElement("SubNetwork");
    }
    return true;
}

const CommunicationInfo &CommunicationParser::communication() const
{
    return m_info;
}

void CommunicationParser::clear()
{
    m_info = CommunicationInfo();
}

bool CommunicationParser::parseSubNetwork(const QDomElement &subElement)
{
    SubNetworkInfo subInfo;
    subInfo.name = subElement.attribute("name");
    subInfo.type = subElement.attribute("type");   // type 不是必须属性，允许为空

    QDomElement cap = subElement.firstChildElement("ConnectedAP");
    while (!cap.isNull()) {
        if (!parseConnectedAP(cap, subInfo))
            return false;
        cap = cap.nextSiblingElement("ConnectedAP");
    }

    m_info.subnetworks.append(subInfo);
    return true;
}

bool CommunicationParser::parseConnectedAP(const QDomElement &capElement, SubNetworkInfo &subInfo)
{
    ConnectedAPInfo capInfo;
    capInfo.iedName = capElement.attribute("iedName");
    capInfo.apName  = capElement.attribute("apName");

    // Address 节点可能不存在，允许
    QDomElement addr = capElement.firstChildElement("Address");
    if (!addr.isNull())
        parseAddress(addr, capInfo.address);

    subInfo.connectedAPs.append(capInfo);
    return true;
}

void CommunicationParser::parseAddress(const QDomElement &addrElement, AddressInfo &addrInfo)
{
    QDomNodeList pList = addrElement.elementsByTagName("P");
    for (int i = 0; i < pList.count(); ++i) {
        QDomElement p = pList.at(i).toElement();
        const QString type = p.attribute("type");
        if (type == "IP")               addrInfo.ip = p.text();
        else if (type == "IP-SUBNET")   addrInfo.subnet = p.text();
        else if (type == "IP-GATEWAY")  addrInfo.gateway = p.text();
        else if (type == "MAC-Address") addrInfo.mac = p.text();
        // 其它 type 忽略，不报错
    }
}
