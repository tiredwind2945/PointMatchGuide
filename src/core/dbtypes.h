#pragma once

#include <QString>
#include <QStringList>
#include <QVector>
#include <QVariant>
#include <QDateTime>

// ====================================================================
// 数据库数据结构定义（config.db 与 project.db 共用）
// 供 DBManager 门面及各 Store 使用，避免循环包含。
// ====================================================================

// ====================================================================
// 点类型常量与辅助（全工程统一来源，消除 1/2/3/4 魔法值）
// ====================================================================
namespace PointType {
constexpr int Unknown = 0;  // 未知
constexpr int YX      = 1;  // 遥信
constexpr int YC      = 2;  // 遥测
constexpr int YK      = 3;  // 遥控
constexpr int YT      = 4;  // 遥调
}

/// 站内后台验证的一条模拟主站实收遥信，同时保留源端时标与本地到达时刻。
struct MasterStationYxEvent
{
    quint32 ioa = 0;
    bool value = false;
    quint8 quality = 0;
    QDateTime sourceTime;
    QDateTime receivedTime;
};

/// 持久化后的监控后台遥信日志行。
struct BackendHistoryEventRecord
{
    int seq = 0;
    QString level;
    QDateTime time;
    QString station;
    QString bay;
    QString device;
    QString object;
    QString action;
};

/// 模拟主站遥信与后台日志的一对一验证结果。
struct BackendVerifyResult
{
    int mappingId = 0;
    int masterEventIndex = -1;
    int backendEventIndex = -1;
    QString name;
    int ioa = 0;
    QString sent;
    QDateTime sourceTime;
    QDateTime receivedTime;
    QDateTime backendTime;
    QString backendStation;
    QString backendBay;
    QString backendDevice;
    QString backendObject;
    QString backendAction;
    QString status;
    QString note;
};

/// 点类型编号 → 中文名（未知类型返回 "未知(N)"）
inline QString pointTypeName(int type)
{
    switch (type) {
    case PointType::YX: return QStringLiteral("遥信");
    case PointType::YC: return QStringLiteral("遥测");
    case PointType::YK: return QStringLiteral("遥控");
    case PointType::YT: return QStringLiteral("遥调");
    default: return QStringLiteral("未知(%1)").arg(type);
    }
}

/// SCD FC 功能码 → 点类型（ST=遥信 MX=遥测 CO=遥控 SP=遥调）
inline int pointTypeFromFc(const QString &fc)
{
    if (fc == QStringLiteral("ST")) return PointType::YX;
    if (fc == QStringLiteral("MX")) return PointType::YC;
    if (fc == QStringLiteral("CO")) return PointType::YK;
    if (fc == QStringLiteral("SP")) return PointType::YT;
    return PointType::Unknown;
}

/// 点类型中文名 → 点类型（未知返回 0）
inline int pointTypeFromName(const QString &name)
{
    if (name == QStringLiteral("遥信")) return PointType::YX;
    if (name == QStringLiteral("遥测")) return PointType::YC;
    if (name == QStringLiteral("遥控")) return PointType::YK;
    if (name == QStringLiteral("遥调")) return PointType::YT;
    return PointType::Unknown;
}

/// 点表 IOA 归一化为 104 线上信息体地址（与调度主站/远动装置点表一致）：
/// 遥信段 0x0001 起（IOA=序号）；遥测段 0x4001 起（IOA=序号+0x4000）。
/// 兼容旧数据：遥测 IOA < 0x4000（Excel 序号，未含段偏移）时自动加 0x4000；
/// 新导入数据已含偏移则保持不变。遥控/遥调段各工程起始位置不同，不做换算。
/// 在模型/映射读取边界统一调用，保证显示、对点判定、发送全部使用同一套线上地址。
inline int normalize104Ioa(int pointType, int ioa)
{
    if (pointType == PointType::YC && ioa > 0 && ioa < 0x4000)
        return ioa + 0x4000;
    return ioa;
}

struct UserInfo {
    int id = 0;
    QString username;
    QString password;
    QString role;
};

struct RecentProject {
    int id = 0;
    QString name;
    QString path;
    QString stationName;
    QString lastOpenTime;
};

/// SCD 点表
struct ScdPointRecord {
    int id = 0;
    int projectId = 0;
    int iedId = 0;
    QString name;
    QString description;
    int pointType = 0;       // 取值见 PointType 常量（1遥信 2遥测 3遥控 4遥调）
    QString fc;
    QString ldInst;
    QString lnClass;
    QString lnInst;
    QString doName;
    QString daName;
    QString reference;
    QString iedName;
    QString remark;
};

/// RCD 点表
struct RcdPointRecord {
    int id = 0;
    int projectId = 0;
    int orderIndex = 0;     // 同一点类型内的 RCD 转发顺序（从 1 开始）
    int pointNo = 0;
    int pointType = 0;       // 取值见 PointType 常量（1遥信 2遥测 3遥控 4遥调）
    QString name;
    QString description;
    QString alias;
    QString reference;
    int negative = 0;
    bool timeTag = false;
    QString privateInfo;
    QString remark;
    /// 合成遥信/遥测递归展开后的叶子子信号，按公式出现顺序保存。
    QStringList mergedReferences;
    QStringList mergedErrors; // 导入时保留公式静态错误，禁止部分展开被误判为通过。
    /// 顺序转发页面当前选中的子信号；普通点为空。
    QString selectedMergedReference;
};

/// 合成 RCD 信号的一个可选叶子子信号。
struct RcdMergedMemberRecord {
    int id = 0;
    int projectId = 0;
    int rcdPointId = 0;
    int sequenceNo = 0;
    QString reference;
    bool selected = false;
    QString description;            // RCD 合并计算参与量 des，不是 SCD 描述或合成父点描述
    QString alias;                  // RCD 参与量别名（如 OP1），描述缺失时用于识别
};

/// 主站点表
struct MasterPointRecord {
    int id = 0;
    int projectId = 0;
    int masterPointNo = 0;
    QString name;
    QString description;
    int pointType = 0;       // 取值见 PointType 常量（1遥信 2遥测 3遥控 4遥调）
    int ioa = 0;
    int asdu = 0;
    double ratio = 1.0;      // 二次变比（遥测换算用，如 160）
    QString remark;
};

/// CIME 记录
struct CimeRecord {
    int id = 0;
    QString cimeType;
    QString mrid;
    QString name;
    QString pathName;
    QString substationId;
    QString voltageLevelId;
    QString bayId;
    double pMeasure = 0.0;
    double qMeasure = 0.0;
    double iMeasure = 0.0;
    QString fileMd5;
    QString updatedAt;
};

/// 每工程唯一的 IEC 104 客户端配置。
struct Iec104Config {
    QString netcard;
    QString ip;
    QString mask;
    QString gateway;
    QString remoteIp;
    int remotePort = 2404;
    int timeout = 3000;      // 命令确认超时（毫秒）
    int asdu = 1;            // 公共地址（ASDU）
    int scoFormat = 0;       // 遥控/遥调命令字（SCO/SEP）格式：0=国标标准（S/E=bit0）
                             // 1=南网扩展（SCO bit0=SCS 合/分、bit7=S/E；SEP S/E=bit7）
};

/// IEC61850 协议配置
struct Protocol61850Config {
    int projectId = 0;
    QString version = "Edition 1";
    int mmsPort = 102;
    QString timeSync = "本地时钟";
    QString sntpServer;      // 启用 SNTP 时的站内对时装置 IPv4
    QString sntpInterface;   // 多网卡直连时到达对时装置的网卡
    bool gooseEnabled = false;
    bool svEnabled = false;
    QString scdFile;
    QString subnet;
    QString netcard;         // A 网网卡
    QString netType = "A";   // 当前配置的 A/B 网：A 或 B
    bool dualNetworkEnabled = false; // true 时 A/B 两套网络同时用于 MMS 服务
    // A 网本机配置
    QString localIp;
    QString localMask;
    QString localGateway;
    // B 网网卡与本机配置（双网冗余时存在）
    QString netcardB;
    QString localIpB;
    QString localMaskB;
    QString localGatewayB;
    QStringList selectedIeds;
    /// 可选的入站 MMS Client 身份标识；两个 Client 共用服务端模型，但使用独立 RCB。
    QString remoteDeviceClientIp;
    QString monitoringBackendClientIp;
    /// 同网段双直连时两端各自对应的本机物理网卡；不属于 IEC 61850 A/B 双网配置。
    QString remoteDeviceInterface;
    QString monitoringBackendInterface;
    /// 接收方列表及接入方式方案；不代表 Linux 系统网络已经应用。
    QString receiverNetworkJson;
};

/// 点映射
struct PointMappingRecord {
    int id = 0;
    int projectId = 0;
    int scdPointId = 0;
    int rcdPointId = 0;
    int masterPointId = 0;
    int cimeRecordId = 0;
    double similarity = 0.0;
    QString mappingStatus;   // AUTO / MANUAL / UNMAPPED
    bool manualConfirmed = false;   // 一致性校验页"人工确认已匹配"（独立于映射管理 MANUAL）
    QString operatorName;
    QString updatedAt;
    QString checkStatus;     // UNTESTED / PASS / FAIL
    QString lastTestTime;
    QString testValueSent;
    QString testValueRecv;
    double testError = 0.0;
    QString testReason;
    QString notes;

    // 关联的展示信息（查询时 JOIN 填充）
    QString scdReference;
    QString scdPointName;
    int     scdPointType = 0;
    QString rcdPointName;
    int     rcdPointNo = 0;
    int     rcdPointType = 0;
    QString masterPointName;
    int     masterPointNo = 0;
    int     masterPointType = 0;   // 取值见 PointType 常量（用于类型筛选）
    int     masterIoa = 0;         // 主站 IOA（104 对点接收匹配用）
    int     masterAsdu = 0;        // 主站公共地址（必须与当前 104 通道一致）
    double  masterRatio = 1.0;     // 主站遥测变比（对点换算用）
    QString rcdReference;          // RCD 引用（展示/校验用）
    QString iedName;
};

/// 自动对点执行参数（每工程一行，存 point_match_config 表）
struct PointMatchConfig {
    double ycErrorThresholdPct = 0.5;   // 遥测误差阈值（%）
    int    timeToleranceSec = 2;        // 收发时标允差（秒）
    bool   requireQualityGood = true;   // 接收值品质必须 GOOD
    int    timeoutMs = 5000;            // 单点等待超时（毫秒）
    int    retryCount = 1;              // 失败重试次数
    int    sendIntervalMs = 200;         // 相邻点发送间隔（毫秒）
};

/// 工程点表导入偏移参数；按文件类型分别保存，避免主站点表与 RCD 相互覆盖。
struct PointTableImportConfig {
    int fileType = 0;
    int yxOffset = 0;
    int ycOffset = 0;
    int ykOffset = 0;
    int ytOffset = 0;
};

/// 主厂站自动对点页面只读记录。
/// 以主站点表为基准，即使没有 point_mapping 记录也必须返回该主站点。
struct MasterStationPointRecord {
    int masterPointId = 0;
    int masterPointNo = 0;
    QString masterPointName;
    int masterPointType = 0;
    int masterIoa = 0;
    int masterAsdu = 0;
    double masterRatio = 1.0;

    int mappingId = 0;
    int mappingCount = 0;
    QString mappingStatus;
    int rcdPointId = 0;
    QString rcdPointName;
    QString rcdReference;
    int rcdPointType = 0;
    int scdPointId = 0;
    QString scdPointName;
    int scdPointType = 0;
    QString scdReference;
    QString iedName;
};
