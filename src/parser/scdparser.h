#pragma once

#include <QMap>
#include <QString>
#include <QVector>
#include <QtXml/QDomDocument>

#include <powercomm/data/model/scdmodel.h>

#include "communicationinfo.h"

/// 产品侧 SCD 解析器；解析结果统一使用 PowerCommCore 公共值对象。
class ScdParser
{
public:
    ScdParser();
    ~ScdParser();

    static bool isValidFile(const QString &filePath);
    bool parse(const QString &filePath);

    /// 轻量提取 SCD 的 DOI 描述（键 = "LD/LN.DO"，剥 IED 前缀）。
    static QMap<QString, QString> extractDoiDescs(const QString &filePath);

    QVector<SubstationInfo> getSubstations() const { return m_substations; }
    const QVector<IEDInfo> &getIED() const { return m_ieds; }
    const QVector<GseControl> &gseControls() const { return m_gseControls; }
    const CommunicationInfo &communication() const { return m_communication; }
    QVector<ScdValidationItem> validate() const;
    const ScdVersionInfo &scdVersionInfo() const { return m_versionInfo; }

private:
    void parseSubStation();
    void parseIED();
    void parsePoint();
    void parseCommunication();
    void parseVersionInfo();

    QDomDocument m_doc;
    QVector<SubstationInfo> m_substations;
    QVector<IEDInfo> m_ieds;
    QVector<GseControl> m_gseControls;
    CommunicationInfo m_communication;
    QMap<QString, QDomElement> m_iedElements;
    QMap<QString, QString> m_doiDescs;
    ScdVersionInfo m_versionInfo;
};
