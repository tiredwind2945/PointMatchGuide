#include "scdparser.h"

#include <QFile>
#include <QXmlStreamReader>
#include <QtXml/QDomDocument>
#include <QDebug>
#include <QSet>
#include <QPair>

ScdParser::ScdParser()
{
}

ScdParser::~ScdParser()
{
}

bool ScdParser::isValidFile(const QString &filePath)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return false;

    QXmlStreamReader reader(&file);
    while (!reader.atEnd() && !reader.hasError()) {
        QXmlStreamReader::TokenType token = reader.readNext();
        if (token == QXmlStreamReader::StartElement) {
            if (reader.name().toString().compare("SCL", Qt::CaseInsensitive) == 0) {
                return true;
            } else {
                return false;
            }
        }
    }
    return false;
}

bool ScdParser::parse(const QString &filePath)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return false;

    QString errorMsg;
    int errorLine = 0, errorColumn = 0;

    if (!m_doc.setContent(&file, &errorMsg, &errorLine, &errorColumn)) {
        qCritical() << "XML parse error:" << errorMsg
                    << "line:" << errorLine
                    << "column:" << errorColumn;
        return false;
    }

    file.close();

    // 验证根元素
    QDomElement root = m_doc.documentElement();
    if (root.tagName() != "SCL") {
        qCritical() << "Root element is not SCL:" << root.tagName();
        return false;
    }

    parseSubStation();
    parseIED();
    parseCommunication();
    parsePoint();

    return true;
}

void ScdParser::parseSubStation()
{
    m_substations.clear();

    QDomElement root = m_doc.documentElement();
    if (root.tagName() != "SCL")
        return;

    // ===== 1. 解析 Header.Text（站全名备用）=====
    QString headerText;
    QDomElement headerElem = root.firstChildElement("Header");
    if (!headerElem.isNull())
    {
        QDomElement textElem = headerElem.firstChildElement("Text");
        if (!textElem.isNull())
            headerText = textElem.text().trimmed();
    }

    // ===== 2. 解析 Substation（只解析根下直接子节点）=====
    QDomNode node = root.firstChild();
    while (!node.isNull()) {
        QDomElement elem = node.toElement();
        if (!elem.isNull() && elem.tagName() == "Substation") {
            SubstationInfo sub;

            sub.name = elem.attribute("name").trimmed();
            sub.desc = elem.attribute("desc").trimmed();
            sub.type = elem.attribute("type").trimmed();
            sub.fullName = headerText;

            // 工程容错处理
            if (sub.name.isEmpty())
                sub.name = headerText.isEmpty() ? "UNKNOWN_STATION" : headerText;

            if (sub.desc.isEmpty())
                sub.desc = sub.name;

            m_substations.append(sub);
        }

        node = node.nextSibling();
    }

    // ===== 3. 如果没有 Substation 节点（IED-only工程）=====
    if (m_substations.isEmpty())
    {
        SubstationInfo sub;
        sub.name = headerText.isEmpty() ? "UNKNOWN_STATION" : headerText;
        sub.desc = sub.name;
        sub.type = "";
        sub.fullName = headerText;

        m_substations.append(sub);
    }
}

void ScdParser::parseIED()
{
    m_ieds.clear();
    m_iedElements.clear();

    QDomNodeList iedNodes = m_doc.elementsByTagName("IED");
    for (int i = 0; i < iedNodes.count(); ++i) {
        QDomElement iedElem = iedNodes.at(i).toElement();
        QString name = iedElem.attribute("name");
        m_iedElements.insert(name, iedElem);

        IEDInfo ied;
        ied.name = name;
        ied.manufacturer = iedElem.attribute("manufacturer");
        ied.desc = iedElem.attribute("desc");

        QDomNodeList apNodes = iedElem.elementsByTagName("AccessPoint");
        for (int j = 0; j < apNodes.count(); ++j) {
            QDomElement apElem = apNodes.at(j).toElement();
            AccessPointInfo ap;
            ap.name = apElem.attribute("name");
            ied.accessPoints.append(ap);
        }

        m_ieds.append(ied);
    }
}

void ScdParser::parsePoint()
{
    for (IEDInfo &ied : m_ieds)
    {
        QSet<QString> seenReferences;

        // O(1) 通过 m_iedElements 直接找到 DOM 元素
        QDomElement iedElem = m_iedElements.value(ied.name);
        if (iedElem.isNull())
            continue;

        // 辅助 lambda: 从 FCDA 元素解析一个 Point
        auto parseFcda = [&](const QDomElement &fcdaElem) {
            Point point;
            point.iedName = ied.name;
            point.ldInst  = fcdaElem.attribute("ldInst");
            point.lnClass = fcdaElem.attribute("lnClass");
            point.lnInst  = fcdaElem.attribute("lnInst");
            point.doName  = fcdaElem.attribute("doName");
            point.daName  = fcdaElem.attribute("daName");
            point.prefix  = fcdaElem.attribute("prefix");
            point.fc      = fcdaElem.attribute("fc");
            point.desc    = fcdaElem.attribute("desc");
            point.cdc     = fcdaElem.attribute("cdc");

            // 生成完整 reference
            QString da = point.daName;
            if (da.isEmpty())
                da = (point.fc == "ST" || point.fc == "MX") ? "stVal" : "";

            point.reference =
                  point.iedName
                + point.ldInst + "/"
                + point.prefix
                + point.lnClass + point.lnInst
                + "$" + point.fc
                + "$" + point.doName
                + "$" + da;

            if (!seenReferences.contains(point.reference))
            {
                seenReferences.insert(point.reference);
                ied.points.append(point);
            }
        };

        // 辅助 lambda: 从 ExtRef 元素解析一个 Point
        auto parseExtRef = [&](const QDomElement &extRef) {
            // ExtRef 表示本 IED 从外部 IED 引用的点
            Point point;
            point.iedName = extRef.attribute("iedName");      // 源 IED
            point.ldInst  = extRef.attribute("ldInst");
            point.lnClass = extRef.attribute("lnClass");
            point.lnInst  = extRef.attribute("lnInst");
            point.doName  = extRef.attribute("doName");
            point.daName  = extRef.attribute("daName");
            point.prefix  = extRef.attribute("prefix");
            point.fc      = "";
            point.desc    = extRef.attribute("desc");

            QString da = point.daName;
            if (da.isEmpty())
                da = ((point.fc.isEmpty() || point.fc == "ST") ? "stVal" : "");

            point.reference =
                  point.iedName
                + point.ldInst + "/"
                + point.prefix
                + point.lnClass + point.lnInst
                + "$" + point.fc
                + "$" + point.doName
                + "$" + da;

            if (!seenReferences.contains(point.reference))
            {
                seenReferences.insert(point.reference);
                ied.points.append(point);
            }
        };

        QDomNodeList apNodes = iedElem.elementsByTagName("AccessPoint");
        for (int j = 0; j < apNodes.count(); ++j)
        {
            QDomElement apElem = apNodes.at(j).toElement();
            QDomElement serverElem = apElem.firstChildElement("Server");
            if (serverElem.isNull())
                continue;

            QDomNodeList ldNodes = serverElem.elementsByTagName("LDevice");
            for (int k = 0; k < ldNodes.count(); ++k)
            {
                QDomElement ldElem = ldNodes.at(k).toElement();
                QString ldInst = ldElem.attribute("inst");

                // 收集 LN 和 LN0（仅直接子节点，避免递归误抓）
                QList<QDomElement> lnList;
                QDomNode lnChild = ldElem.firstChild();
                while (!lnChild.isNull()) {
                    QDomElement e = lnChild.toElement();
                    if (!e.isNull() && (e.tagName() == "LN" || e.tagName() == "LN0"))
                        lnList.append(e);
                    lnChild = lnChild.nextSibling();
                }

                for (const QDomElement &lnElem : lnList)
                {
                    // --- 1. DataSet -> FCDA ---
                    QDomNodeList dsNodes = lnElem.elementsByTagName("DataSet");
                    for (int d = 0; d < dsNodes.count(); ++d) {
                        QDomElement dsElem = dsNodes.at(d).toElement();
                        QDomNodeList fcdaNodes = dsElem.elementsByTagName("FCDA");
                        for (int f = 0; f < fcdaNodes.count(); ++f)
                            parseFcda(fcdaNodes.at(f).toElement());
                    }

                    // --- 2. ReportControl -> TrgOps -> FCDA ---
                    QDomNodeList rcNodes = lnElem.elementsByTagName("ReportControl");
                    for (int r = 0; r < rcNodes.count(); ++r) {
                        QDomElement rcElem = rcNodes.at(r).toElement();
                        QDomElement trgOps = rcElem.firstChildElement("TrgOps");
                        if (trgOps.isNull()) continue;
                        QDomNodeList fcdaNodes = trgOps.elementsByTagName("FCDA");
                        for (int f = 0; f < fcdaNodes.count(); ++f)
                            parseFcda(fcdaNodes.at(f).toElement());
                    }

                    // --- 3. GSEControl -> FCDA ---
                    QDomNodeList gseNodes = lnElem.elementsByTagName("GSEControl");
                    for (int g = 0; g < gseNodes.count(); ++g) {
                        QDomElement gseElem = gseNodes.at(g).toElement();
                        QDomNodeList fcdaNodes = gseElem.elementsByTagName("FCDA");
                        for (int f = 0; f < fcdaNodes.count(); ++f)
                            parseFcda(fcdaNodes.at(f).toElement());
                    }

                    // --- 4. Inputs -> ExtRef（跨 IED 引用点）---
                    QDomElement inputs = lnElem.firstChildElement("Inputs");
                    if (!inputs.isNull()) {
                        QDomNodeList extRefNodes = inputs.elementsByTagName("ExtRef");
                        for (int x = 0; x < extRefNodes.count(); ++x)
                            parseExtRef(extRefNodes.at(x).toElement());
                    }
                }
            }
        }
    }
}

void ScdParser::parseCommunication()
{
    // 建立 AccessPoint 快速索引: (iedName, apName) → AccessPointInfo*
    QMap<QPair<QString,QString>, AccessPointInfo*> apIndex;
    for (IEDInfo &ied : m_ieds) {
        for (AccessPointInfo &ap : ied.accessPoints) {
            apIndex.insert({ied.name, ap.name}, &ap);
        }
    }

    QDomNodeList capNodes = m_doc.elementsByTagName("ConnectedAP");
    for (int i = 0; i < capNodes.count(); ++i) {
        QDomElement cap = capNodes.at(i).toElement();

        QString iedName = cap.attribute("iedName");
        QString apName  = cap.attribute("apName");

        AccessPointInfo *ap = apIndex.value({iedName, apName});
        if (!ap)
            continue;

        QDomElement addr = cap.firstChildElement("Address");
        if (addr.isNull())
            continue;

        QDomNodeList pList = addr.elementsByTagName("P");
        for (int k = 0; k < pList.count(); ++k) {
            QDomElement p = pList.at(k).toElement();
            QString type = p.attribute("type");
            if (type == "IP")         ap->ip = p.text();
            else if (type == "IP-SUBNET")  ap->subnet = p.text();
            else if (type == "IP-GATEWAY") ap->gateway = p.text();
        }
    }
}

