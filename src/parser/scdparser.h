#pragma once

#include <QString>
#include <QVector>
#include <QMap>
#include <QVariant>
#include <QDateTime>
#include <QtXml/QDomDocument>
#include "CommunicationInfo.h"

struct SubstationInfo {
    QString name;        // 站标识（系统内部用）
    QString desc;        // 显示名称
    QString type;        // 类型（可选）
    QString fullName;    // Header.Text
};

struct AccessPointInfo {
    QString name;
    // A 网（<Communication> 中第 1 个含 IP 的 MMS 类 <SubNetwork>）
    QString ip;
    QString subnet;
    QString gateway;
    // B 网（第 2 个含 IP 的 MMS 类 <SubNetwork>，双网冗余时存在）
    QString ipB;
    QString subnetB;
    QString gatewayB;
};

struct Point
{
    QString iedName;     // IED名称
    QString ldInst;      // LDevice实例名

    QString lnClass;     // 逻辑节点类名，决定这个逻辑节点的功能类型（如 XCBR、MMXU、CSWI 等）
    QString lnInst;      // LN实例名
    QString doName;      // 数据对象名
    QString daName;      // 数据属性名
    QString prefix;

    QString fc;          // 功能约束 ST/MX/CO/SP
    QString reference;   // 完整61850引用路径

    QString desc;        // 描述
    QString cdc;         // CDC类型（可选）
};

struct IEDInfo {
    QString name;
    QString manufacturer;
    QString desc;
    QVector<AccessPointInfo> accessPoints;
    QVector<Point> points;  // 新增：该IED的所有点位
};

// 静态点位定义
struct PointDef {
    QString ied;        // IED 名称
    QString ref;        // LN.DO.DA
    QString desc;       // 描述
    QString cdc;        // CDC 类型（SPS / MV / SPC ...）

    QString key() const // 全局唯一 key
    {
        return ied + "/" + ref;
    }
};

// 运行态点值
struct PointRuntime
{
    QVariant value;         // 当前值（bool / int / double）
    quint8 quality = 0;     // IEC61850 Quality（原始位）
    QDateTime timestamp;    // 时标

    bool valid = false;     // 是否有过有效值
};

// 运行时整行点记录（含定义与运行值；当前无使用方，保留供后续扩展）
struct PointRow
{
    PointDef def;
    PointRuntime rt;
    int type = 0;       // 点类型（取值见 dbtypes.h 的 PointType 常量：0未知 1遥信 2遥测 3遥控 4遥调）

    bool commOk = true;     // IED 通信状态（非 61850 原生）
};


struct ScdValidationItem {
    enum Severity { Info, Warning, Error };
    Severity severity;
    QString message;
};

// SCD 版本/谱系信息（parse 后有效）
// 版本信息可能出现在两处：SCL 根元素属性（version/revision/release + 命名空间）
// 与 <Header> 属性。国内厂家（南瑞/国电南自等）常只填其一，甚至出现
// 「2003 命名空间 + 根 version=\"2007\"」的混合标记，故保留原始字段，
// 由 validate() 依据命名空间推导 Edition 并做一致性判定。
struct ScdVersionInfo {
    QString namespaceUri;   // SCL 根命名空间（判定 Edition 的依据）
    QString edition;        // 推导结论：Edition 1 / Edition 2 / 未知
    QString rootVersion;    // SCL 根元素 version 属性
    QString rootRevision;   // SCL 根元素 revision 属性
    QString rootRelease;    // SCL 根元素 release 属性
    QString headerVersion;  // Header.version
    QString headerRevision; // Header.revision
    QString headerRelease;  // Header.release
    QString toolId;         // Header.toolID（SCD 生成工具）
    QString historyItem;    // Header.History.Hitem 修订记录（可选）
};

// GOOSE 控制块（GSEControl）信息：用于仿真发布 GOOSE 报文
struct GseControl
{
    QString iedName;       // 发布 IED（GSEControl 所在 IED）
    QString ldInst;        // LDevice 实例
    QString cbName;        // GSEControl name（GOOSE 控制块名）
    QString datSet;        // 关联 DataSet 名
    QString appID;         // GSEControl 的 appID 属性
    quint32 confRev = 1;   // 版本号
    QStringList refs;      // DataSet 内 FCDA 的完整 61850 引用（与模型 reference 同格式）
};

Q_DECLARE_METATYPE(QVector<IEDInfo>)
Q_DECLARE_METATYPE(QVector<ScdValidationItem>)
Q_DECLARE_METATYPE(ScdVersionInfo)

class ScdParser
{
public:
    ScdParser();
    ~ScdParser();

    static bool isValidFile(const QString& filePath);
    bool parse(const QString& filePath);

    /// 轻量提取 SCD 的 DOI 描述（键 = "LD/LN.DO"，剥 IED 前缀，与客户端
    /// parse_cid_from_file 的 desc_map 键格式一致）：只遍历 DOI 取 desc 属性
    /// （无则回退 dU 的 Val），不构建任何模型对象，供点表名称列使用
    static QMap<QString, QString> extractDoiDescs(const QString &filePath);

    QVector<SubstationInfo> getSubstations() const { return m_substations; }
    const QVector<IEDInfo>& getIED() const { return m_ieds; }

    /// GOOSE 控制块信息（parse 后有效，用于 GOOSE 仿真发布）
    const QVector<GseControl> &gseControls() const { return m_gseControls; }

    /// <Communication> 解析结果（含 GOOSE/GSE 通信参数，parse 后有效）
    const CommunicationInfo &communication() const { return m_communication; }

    // 详细校验：parse 后调用，返回所有发现的问题（含 Info/Warning/Error）
    QVector<ScdValidationItem> validate() const;

    /// SCD 版本/谱系信息（parse 后有效，供校验与写库回填）
    const ScdVersionInfo &scdVersionInfo() const { return m_versionInfo; }

private:
    void parseSubStation();
    void parseIED();
    void parsePoint();
    void parseCommunication();
    /// 提取版本信息：命名空间/Edition/SCL 根属性/<Header> 属性
    void parseVersionInfo();

private:
    QDomDocument m_doc;
    QVector<SubstationInfo> m_substations;
    QVector<IEDInfo> m_ieds;
    QVector<GseControl> m_gseControls;
    CommunicationInfo m_communication;
    QMap<QString, QDomElement> m_iedElements;   // IED name → DOM element（O(1)查找）

    // 本次解析文件的 DOI 描述（键 = "LD/LN.DO"，剥 IED 前缀，与 extractDoiDescs /
    // 客户端 parse_cid_from_file 一致）：parsePoint 用它兜底点 desc，保证导入
    // 写入数据库的描述与「重新加载SCD」后显示的名称一致
    QMap<QString, QString> m_doiDescs;

    // SCD 版本/谱系信息（parseVersionInfo 填充）
    ScdVersionInfo m_versionInfo;
};
