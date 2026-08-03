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

    // GSE（GOOSE 控制块）通信配置：一个接入点可有多个
    QDomElement gse = capElement.firstChildElement("GSE");
    while (!gse.isNull()) {
        parseGse(gse, capInfo);
        gse = gse.nextSiblingElement("GSE");
    }

    subInfo.connectedAPs.append(capInfo);
    return true;
}

void CommunicationParser::parseGse(const QDomElement &gseElement, ConnectedAPInfo &capInfo)
{
    GseInfo gseInfo;
    gseInfo.ldInst = gseElement.attribute("ldInst");
    gseInfo.cbName = gseElement.attribute("cbName");

    // GSE/Address 下的 <P>：MAC-Address / APPID / VLAN-ID / VLAN-PRIORITY
    QDomElement addr = gseElement.firstChildElement("Address");
    if (!addr.isNull())
        parseGseAddress(addr, gseInfo);

    // APPID 可能配置在 ConnectedAP/Address 而非 GSE/Address（兼容）
    if (gseInfo.appId.isEmpty()) {
        QDomElement capAddr = gseElement.parentNode().toElement().firstChildElement("Address");
        QDomNodeList pList = capAddr.elementsByTagName("P");
        for (int i = 0; i < pList.count(); ++i) {
            QDomElement p = pList.at(i).toElement();
            if (p.attribute("type") == "APPID") {
                gseInfo.appId = p.text().trimmed();
                break;
            }
        }
    }

    gseInfo.minTime = parseTimeMillis(gseElement.firstChildElement("MinTime"));
    gseInfo.maxTime = parseTimeMillis(gseElement.firstChildElement("MaxTime"));

    capInfo.gses.append(gseInfo);
}

void CommunicationParser::parseGseAddress(const QDomElement &addrElement, GseInfo &gseInfo)
{
    QDomNodeList pList = addrElement.elementsByTagName("P");
    for (int i = 0; i < pList.count(); ++i) {
        QDomElement p = pList.at(i).toElement();
        const QString type = p.attribute("type");
        if (type == "MAC-Address") {
            gseInfo.mac = p.text().trimmed();
        } else if (type == "APPID") {
            gseInfo.appId = p.text().trimmed();
        } else if (type == "VLAN-ID") {
            gseInfo.vlanId = static_cast<quint16>(p.text().trimmed().toUShort(nullptr, 0));
        } else if (type == "VLAN-PRIORITY") {
            gseInfo.vlanPriority = static_cast<quint8>(p.text().trimmed().toUInt());
        }
        // 其它 type 忽略，不报错
    }
}

quint32 CommunicationParser::parseTimeMillis(const QDomElement &timeElement)
{
    if (timeElement.isNull())
        return 0;

    const qlonglong value = timeElement.text().trimmed().toLongLong();
    const QString unit = timeElement.attribute("unit").trimmed().toLower();
    if (unit == "m")
        return static_cast<quint32>(value * 60000);
    if (unit == "ms")
        return static_cast<quint32>(value);
    // 默认与 "s"：秒
    return static_cast<quint32>(value * 1000);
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
