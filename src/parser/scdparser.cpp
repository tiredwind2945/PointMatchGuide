#include "scdparser.h"

#include "communicationparser.h"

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

QMap<QString, QString> ScdParser::extractDoiDescs(const QString &filePath)
{
    // 轻量提取：只遍历 IED/LDevice/LN/DOI 收集描述（desc 属性，无则回退 dU Val）。
    // 按行文本扫描（SCD 每行一个标签）：QXmlStreamReader 逐 token 解析 21MB
    // SCD 在 UI 线程太慢会卡死界面；QDomDocument 内存膨胀到 GB 级会 OOM。
    // 键 = "LD/LN.DO"（LD 名剥 IED 前缀），与客户端 parse_cid_from_file 一致。
    QMap<QString, QString> out;
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly))
        return out;

    // 行内属性提取：<DOI desc="检修状态" name="Ind1"> → attr 的值
    auto attr = [](const QString &line, const QString &name) -> QString {
        const QString pattern = name + "=\"";
        const int pos = line.indexOf(pattern);
        if (pos < 0)
            return QString();
        const int start = pos + pattern.size();
        const int end = line.indexOf('"', start);
        if (end < 0)
            return QString();
        return line.mid(start, end - start);
    };
    auto insertDoi = [&out](const QString &iedName, const QString &ldInst,
                            const QString &lnName, const QString &doName,
                            const QString &desc) {
        QString ldName = iedName + ldInst;       // LD 全名（IED+LDInst）
        if (iedName.size() > 0 && ldName.startsWith(iedName))
            ldName = ldName.mid(iedName.size()); // 剥 IED 前缀
        const QString key = ldName + "/" + lnName + "." + doName;
        if (!out.contains(key))
            out.insert(key, desc);
    };

    QString iedName, ldInst, lnName;
    QString pendingDoi;      // 无 desc 属性的 DOI 名（等待 dU 的 Val）
    bool inDaiDU = false;

    QTextStream in(&file);
    in.setCodec("UTF-8");
    QString line;
    while (in.readLineInto(&line)) {
        const QString t = line.trimmed();
        if (t.startsWith("<IED ")) {
            iedName = attr(t, "name");
        } else if (t.startsWith("<LDevice")) {
            ldInst = attr(t, "inst");
        } else if (t.startsWith("<LN ") || t.startsWith("<LN0")) {
            // 排除 <LNodeType：以 "<LN " 开头的是 LN 元素，<LN0 单独判断
            lnName = attr(t, "prefix") + attr(t, "lnClass") + attr(t, "inst");
        } else if (t.startsWith("<DOI")) {
            const QString doName = attr(t, "name");
            const QString desc = attr(t, "desc");
            pendingDoi.clear();
            inDaiDU = false;
            if (!doName.isEmpty()) {
                if (!desc.isEmpty()) {
                    insertDoi(iedName, ldInst, lnName, doName, desc);
                } else {
                    pendingDoi = doName;         // desc 属性为空，等 dU
                }
            }
        } else if (!pendingDoi.isEmpty() && t.startsWith("<DAI")) {
            inDaiDU = (attr(t, "name") == "dU");
        } else if (!pendingDoi.isEmpty() && inDaiDU && t.startsWith("<Val")) {
            const int gt = t.indexOf('>');
            const int lt = t.lastIndexOf('<');
            if (gt >= 0 && lt > gt) {
                const QString v = t.mid(gt + 1, lt - gt - 1).trimmed();
                if (!v.isEmpty())
                    insertDoi(iedName, ldInst, lnName, pendingDoi, v);
            }
            pendingDoi.clear();
            inDaiDU = false;
        }
    }
    return out;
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

    // 统一用 extractDoiDescs 提取 DOI 描述（与「重新加载SCD」同源），
    // parsePoint 兜底点 desc 时使用，保证导入与重新加载后名称列一致
    m_doiDescs = extractDoiDescs(filePath);

    // 版本信息（命名空间/Edition/SCL 根属性/<Header> 属性），供校验与写库回填
    parseVersionInfo();

    parseSubStation();
    parseIED();
    parseCommunication();
    m_gseControls.clear();
    parsePoint();

    return true;
}

void ScdParser::parseVersionInfo()
{
    // 版本信息来源有两处：SCL 根元素属性（version/revision/release + 命名空间）
    // 与 <Header> 属性。原始字段全部保存，Edition 以命名空间为准推导，
    // 一致性判定（如 2003 命名空间却标 version="2007"）由 validate() 负责。
    m_versionInfo = ScdVersionInfo();

    QDomElement root = m_doc.documentElement();
    if (root.isNull() || root.tagName() != "SCL")
        return;

    // 注意：parse() 使用 setContent 时未开启 namespaceProcessing（默认 false），
    // 此时 namespaceURI() 恒为空，无法据此判定 Edition；但 xmlns 声明在
    // 非命名空间处理模式下仍作为普通属性保留，故直接从属性取值。
    // 容错：若根元素用了命名空间前缀（<scl:SCL xmlns:scl="...">），
    // 则按前缀匹配对应的 xmlns:prefix 声明。
    QString ns = root.attribute("xmlns");
    if (ns.isEmpty()) {
        const QString tag = root.tagName();
        const int colon = tag.indexOf(':');
        const QString prefix = colon >= 0 ? tag.left(colon) : QString();
        const QString want = prefix.isEmpty()
                ? QStringLiteral("xmlns")
                : QStringLiteral("xmlns:") + prefix;
        QDomNamedNodeMap attrs = root.attributes();
        for (int i = 0; i < attrs.count(); ++i) {
            const QDomAttr a = attrs.item(i).toAttr();
            if (a.name() == want) {
                ns = a.value();
                break;
            }
        }
    }
    m_versionInfo.namespaceUri = ns;

    m_versionInfo.rootVersion   = root.attribute("version");
    m_versionInfo.rootRevision  = root.attribute("revision");
    m_versionInfo.rootRelease   = root.attribute("release");

    QDomElement header = root.firstChildElement("Header");
    if (!header.isNull()) {
        m_versionInfo.headerVersion  = header.attribute("version");
        m_versionInfo.headerRevision = header.attribute("revision");
        m_versionInfo.headerRelease  = header.attribute("release");
        m_versionInfo.toolId         = header.attribute("toolID");
        // 修订历史（Hitem）：部分厂家（如南瑞）维护于 Header.History 下，一并记录
        QDomElement history = header.firstChildElement("History");
        if (!history.isNull()) {
            QDomElement hitem = history.firstChildElement("Hitem");
            if (!hitem.isNull())
                m_versionInfo.historyItem = hitem.text().trimmed();
        }
    }

    // 推导 Edition：以命名空间为准（2003/SCL = Edition 1，2007/SCL = Edition 2）
    if (m_versionInfo.namespaceUri.contains("2007/SCL"))
        m_versionInfo.edition = "Edition 2";
    else if (m_versionInfo.namespaceUri.contains("2003/SCL"))
        m_versionInfo.edition = "Edition 1";
    else
        m_versionInfo.edition = "未知";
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

        // 辅助 lambda: 从 FCDA 元素生成完整 61850 引用（与模型 reference 格式一致）
        // 注意：MX（遥测/模拟量）的值叶子是 mag.f（MV 类型），不是 stVal；
        // FCDA 的 doName/daName 可能使用 "DO.SDO" 写法，统一转成 P6 模型的 "$" 层级。
        auto fcdaRefOf = [](const QDomElement &fcdaElem, const QString &iedName) {
            const QString ldInst  = fcdaElem.attribute("ldInst");
            const QString prefix  = fcdaElem.attribute("prefix");
            const QString lnClass = fcdaElem.attribute("lnClass");
            const QString lnInst  = fcdaElem.attribute("lnInst");
            const QString fc      = fcdaElem.attribute("fc");
            QString doName = fcdaElem.attribute("doName");
            doName.replace('.', '$');
            QString da = fcdaElem.attribute("daName");
            if (!da.isEmpty()) {
                da.replace('.', '$');
            } else if (fc == "MX") {
                da = "mag$f";   // 模拟量（MV）值叶子：mag.f
            } else if (fc == "ST") {
                da = "stVal";
            }
            return iedName + ldInst + "/"
                 + prefix + lnClass + lnInst
                 + "$" + fc + "$" + doName + "$" + da;
        };

        // 辅助 lambda: 从 FCDA 元素解析一个 Point
        // FCDA 通常无 desc 属性，点名称回退到对应 DOI 的中文描述（与客户端一致）
        auto doiDescOf = [&](const Point &pt) {
            // 与模型 applyDoiDescs / 客户端 parse_cid_from_file 同键格式：
            // 剥 IED 前缀后的 "LD/LN.DO"（DO 取顶级名，如 PPV.phsAB → PPV）
            const QString topDo = pt.doName.section('.', 0, 0);
            if (topDo.isEmpty())
                return QString();
            QString ldName = pt.iedName + pt.ldInst;
            if (!pt.iedName.isEmpty() && ldName.startsWith(pt.iedName))
                ldName = ldName.mid(pt.iedName.size());
            return m_doiDescs.value(ldName + "/" + pt.prefix + pt.lnClass + pt.lnInst + "." + topDo);
        };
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
            if (point.desc.isEmpty())
                point.desc = doiDescOf(point);
            point.cdc     = fcdaElem.attribute("cdc");

            point.reference = fcdaRefOf(fcdaElem, ied.name);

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
            if (point.desc.isEmpty())
                point.desc = doiDescOf(point);

            QString da = point.daName;
            da.replace('.', '$');   // 与 P6 模型 "$" 层级一致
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
                    // 同时建立 DataSet 名 → FCDA 映射，供 GSEControl 关联（GOOSE 仿真用）
                    QMap<QString, QDomNodeList> dsFcdas;
                    QDomNodeList dsNodes = lnElem.elementsByTagName("DataSet");
                    for (int d = 0; d < dsNodes.count(); ++d) {
                        QDomElement dsElem = dsNodes.at(d).toElement();
                        QDomNodeList fcdaNodes = dsElem.elementsByTagName("FCDA");
                        dsFcdas.insert(dsElem.attribute("name"), fcdaNodes);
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

                    // --- 3. GSEControl：收集控制块配置及其 DataSet 关联引用（GOOSE 仿真）---
                    QDomNodeList gseNodes = lnElem.elementsByTagName("GSEControl");
                    for (int g = 0; g < gseNodes.count(); ++g) {
                        QDomElement gseElem = gseNodes.at(g).toElement();
                        const QString cbName = gseElem.attribute("name");
                        if (cbName.isEmpty())
                            continue;
                        GseControl gc;
                        gc.iedName  = ied.name;
                        gc.ldInst   = ldInst;
                        gc.cbName   = cbName;
                        gc.datSet   = gseElem.attribute("datSet");
                        gc.appID    = gseElem.attribute("appID");
                        gc.confRev  = gseElem.attribute("confRev").toUInt();
                        if (gc.confRev == 0)
                            gc.confRev = 1;

                        const QDomNodeList fcdaNodes = dsFcdas.value(gc.datSet);
                        for (int f = 0; f < fcdaNodes.count(); ++f)
                            gc.refs.append(fcdaRefOf(fcdaNodes.at(f).toElement(), ied.name));

                        m_gseControls.append(gc);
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

QVector<ScdValidationItem> ScdParser::validate() const
{
    QVector<ScdValidationItem> items;
    auto add = [&](ScdValidationItem::Severity s, const QString &msg) {
        items.append({s, msg});
    };

    // 1. Header
    QDomElement root = m_doc.documentElement();
    QDomElement header = root.firstChildElement("Header");
    if (header.isNull()) {
        add(ScdValidationItem::Warning, "SCD 文件缺少 <Header> 元素，文件可能不完整");
    } else {
        QString hdrVer = header.attribute("version");
        QString hdrRev = header.attribute("revision");
        QString hdrRel = header.attribute("release");
        QString hdrTool = header.attribute("toolID");
        add(ScdValidationItem::Info,
            QString("Header: version=%1, revision=%2, release=%3, tool=%4")
                .arg(hdrVer.isEmpty() ? "?" : hdrVer,
                     hdrRev.isEmpty() ? "?" : hdrRev,
                     hdrRel.isEmpty() ? "?" : hdrRel,
                     hdrTool.isEmpty() ? "?" : hdrTool));
    }

    // 1.5 版本/谱系校验
    const ScdVersionInfo &ver = m_versionInfo;
    add(ScdValidationItem::Info,
        QString("SCL 版本: %1（命名空间 %2）")
            .arg(ver.edition.isEmpty() ? "未知" : ver.edition,
                 ver.namespaceUri.isEmpty() ? "?" : ver.namespaceUri));
    if (!ver.rootVersion.isEmpty()) {
        add(ScdValidationItem::Info,
            QString("SCL 根元素: version=%1, revision=%2, release=%3")
                .arg(ver.rootVersion.isEmpty() ? "?" : ver.rootVersion,
                     ver.rootRevision.isEmpty() ? "?" : ver.rootRevision,
                     ver.rootRelease.isEmpty() ? "?" : ver.rootRelease));
    }
    // 2003 命名空间却标记 version="2007"：国内厂家（南瑞/国电南自等）常见
    // 混合标记，实际结构仍为 Edition 1
    if (ver.namespaceUri.contains("2003/SCL") && ver.rootVersion == "2007") {
        add(ScdValidationItem::Warning,
            "SCL 命名空间为 2003 但根元素 version=\"2007\"，属厂商混合标记"
            "（伪 Edition 2），按 Edition 1 结构解析");
    }
    if (ver.namespaceUri.isEmpty()) {
        add(ScdValidationItem::Warning, "SCL 根元素缺少命名空间，无法判定 Edition");
    }
    if (ver.headerVersion.isEmpty()) {
        add(ScdValidationItem::Warning, "Header 缺少 version 属性");
    }
    if (!ver.toolId.isEmpty()) {
        add(ScdValidationItem::Info, QString("SCD 生成工具: %1").arg(ver.toolId));
    }
    if (!ver.historyItem.isEmpty()) {
        add(ScdValidationItem::Info, QString("SCD 修订记录: %1").arg(ver.historyItem));
    }

    // 2. Substation
    if (m_substations.isEmpty()) {
        add(ScdValidationItem::Warning, "未找到 <Substation> 节点（IED-only 工程可忽略）");
    } else {
        add(ScdValidationItem::Info,
            QString("共 %1 个厂站").arg(m_substations.size()));
        for (const auto &sub : m_substations) {
            if (sub.name.isEmpty() || sub.name == "UNKNOWN_STATION")
                add(ScdValidationItem::Warning, "厂站名称为空，使用 Header.Text 作为默认名称");
        }
    }

    // 3. IED
    if (m_ieds.isEmpty()) {
        add(ScdValidationItem::Error, "SCD 文件中未找到任何 <IED>，无法导入");
        return items;
    }
    add(ScdValidationItem::Info, QString("共 %1 个 IED").arg(m_ieds.size()));

    int iedWithoutAp = 0, iedWithoutPoint = 0, iedTotal = 0;
    for (const auto &ied : m_ieds) {
        iedTotal++;
        if (ied.name.isEmpty()) {
            add(ScdValidationItem::Error, "存在名称为空的 IED");
            continue;
        }
        if (ied.accessPoints.isEmpty()) {
            iedWithoutAp++;
            add(ScdValidationItem::Warning,
                QString("IED \"%1\" 没有 <AccessPoint>，无法连接").arg(ied.name));
        } else {
            int apWithIp = 0;
            for (const auto &ap : ied.accessPoints) {
                if (!ap.ip.isEmpty()) apWithIp++;
            }
            if (apWithIp == 0 && !ied.accessPoints.isEmpty()) {
                add(ScdValidationItem::Warning,
                    QString("IED \"%1\" 的 AccessPoint 均未配置 IP 地址，请检查通信配置")
                        .arg(ied.name));
            }
        }
        if (ied.points.isEmpty()) {
            iedWithoutPoint++;
            add(ScdValidationItem::Warning,
                QString("IED \"%1\" 未解析出任何点位（无 DataSet/FCDA 或未选中）")
                    .arg(ied.name));
        } else {
            int yx = 0, yc = 0, other = 0;
            for (const auto &pt : ied.points) {
                if (pt.fc == "ST") yx++;
                else if (pt.fc == "MX") yc++;
                else other++;
            }
            add(ScdValidationItem::Info,
                QString("IED \"%1\": %2 个点（遥信 %3, 遥测 %4, 其他 %5）")
                    .arg(ied.name).arg(ied.points.size()).arg(yx).arg(yc).arg(other));
        }
    }

    if (iedWithoutAp > 0) {
        add(ScdValidationItem::Warning,
            QString("%1/%2 个 IED 没有 AccessPoint").arg(iedWithoutAp).arg(iedTotal));
    }

    // 4. Communication
    QDomNodeList capNodes = m_doc.elementsByTagName("ConnectedAP");
    if (capNodes.isEmpty()) {
        add(ScdValidationItem::Warning, "未找到 <Communication>/<ConnectedAP>，通信配置可能缺失");
    } else {
        add(ScdValidationItem::Info,
            QString("共 %1 个 ConnectedAP 条目").arg(capNodes.size()));
    }

    // 5. DataTypeTemplates
    QDomNodeList lnodeTypes = m_doc.elementsByTagName("LNodeType");
    QDomNodeList doTypes = m_doc.elementsByTagName("DOType");
    QDomNodeList daTypes = m_doc.elementsByTagName("DAType");
    add(ScdValidationItem::Info,
        QString("数据类型模板: %1 LNodeType, %2 DOType, %3 DAType")
            .arg(lnodeTypes.size()).arg(doTypes.size()).arg(daTypes.size()));

    if (lnodeTypes.isEmpty() && doTypes.isEmpty()) {
        add(ScdValidationItem::Warning, "缺少 <DataTypeTemplates>，点类型可能无法解析");
    }

    return items;
}

void ScdParser::parseCommunication()
{
    // 用独立底层模块 CommunicationParser 解析 <Communication>（不含业务逻辑）
    QDomElement comm = m_doc.documentElement().firstChildElement("Communication");
    CommunicationParser commParser;
    if (!commParser.parse(comm))
        return;
    m_communication = commParser.communication();

    // 建立 AccessPoint 快速索引: (iedName, apName) → AccessPointInfo*
    QMap<QPair<QString,QString>, AccessPointInfo*> apIndex;
    for (IEDInfo &ied : m_ieds) {
        for (AccessPointInfo &ap : ied.accessPoints) {
            apIndex.insert({ied.name, ap.name}, &ap);
        }
    }

    // 业务规则：只有“MMS 类且含 IP”的 <SubNetwork> 才参与 A/B 判定，
    // 第 1 个此类子网为 A 网，第 2 个为 B 网；GOOSE/SMV 等子网一律不参与计数
    const auto &subnetworks = commParser.communication().subnetworks;
    int abIndex = 0;   // 参与 A/B 判定的子网计数
    for (const auto &subInfo : subnetworks) {
        // 非 MMS 类型（GOOSE/SMV 等）不参与 A/B 判定
        if (!subInfo.type.contains("MMS", Qt::CaseInsensitive))
            continue;

        // 子网内没有任何 IP（纯 GOOSE/SV 组播）时不参与计数
        bool hasIp = false;
        for (const auto &capInfo : subInfo.connectedAPs) {
            if (!capInfo.address.ip.isEmpty()) { hasIp = true; break; }
        }
        if (!hasIp)
            continue;

        if (abIndex >= 2)
            break;

        const bool isB = (abIndex == 1);
        for (const auto &capInfo : subInfo.connectedAPs) {
            AccessPointInfo *ap = apIndex.value({capInfo.iedName, capInfo.apName});
            if (!ap)
                continue;

            const AddressInfo &addr = capInfo.address;
            if (isB) {
                ap->ipB       = addr.ip;
                ap->subnetB   = addr.subnet;
                ap->gatewayB  = addr.gateway;
            } else {
                ap->ip        = addr.ip;
                ap->subnet    = addr.subnet;
                ap->gateway   = addr.gateway;
            }
        }
        ++abIndex;
    }
}

