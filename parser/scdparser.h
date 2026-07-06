#pragma once

#include <QString>
#include <QVector>
#include <QMap>
#include <QVariant>
#include <QDateTime>
#include <QtXml/QDomDocument>

struct SubstationInfo {
    QString name;        // 站标识（系统内部用）
    QString desc;        // 显示名称
    QString type;        // 类型（可选）
    QString fullName;    // Header.Text
};

struct AccessPointInfo {
    QString name;
    QString ip;
    QString subnet;
    QString gateway;
};

struct Point
{
    QString iedName;     // IED名称
    QString ldInst;      // LDevice实例名

    QString lnClass;     // 
    QString lnInst;      // LN实例名
    QString doName;      // 数据对象名
    QString daName;      // 数据属性名
    QString prefix;

    QString fc;          // 功能约束 ST/MX/CO/SP
    QString reference;   // 完整61850引用路径

    QString desc;        // 描述
    QString cdc;         // CDC类型（可选）

    // 辅助函数：获取四遥类型
    // QString pointType() const {
    //     if (fc == "ST") return "YX";   // 遥信
    //     if (fc == "MX") return "YC";   // 遥测
    //     if (fc == "CO") return "YK";   // 遥控
    //     if (fc == "SP") return "YT";   // 定值
    //     return "UNKNOWN";
    // }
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

enum class PointType
{
    Unknown,
    YX,   // 遥信
    YC,   // 遥测
    YK    // 遥控
};

struct PointRow
{
    PointDef def;
    PointRuntime rt;
    PointType type = PointType::Unknown;

    bool commOk = true;     // IED 通信状态（非 61850 原生）
};


class ScdParser
{
struct ScdValidationItem {
    enum Severity { Info, Warning, Error };
    Severity severity;
    QString message;
};

class ScdParser
{
public:
    ScdParser();
    ~ScdParser();

    static bool isValidFile(const QString& filePath);
    bool parse(const QString& filePath);

    QVector<SubstationInfo> getSubstations() const { return m_substations; }
    const QVector<IEDInfo>& getIED() const { return m_ieds; }

    // 详细校验：parse 后调用，返回所有发现的问题（含 Info/Warning/Error）
    QVector<ScdValidationItem> validate() const;

private:
    void parseSubStation();
    void parseIED();
    void parsePoint();
    void parseCommunication();

private:
    QDomDocument m_doc;
    QVector<SubstationInfo> m_substations;
    QVector<IEDInfo> m_ieds;
    QMap<QString, QDomElement> m_iedElements;   // IED name → DOM element（O(1)查找）
};
