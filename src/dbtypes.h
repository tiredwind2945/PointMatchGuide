#pragma once

#include <QString>
#include <QStringList>
#include <QVector>
#include <QVariant>

// ====================================================================
// 数据库数据结构定义（config.db 与 project.db 共用）
// 供 DBManager 门面及各 Store 使用，避免循环包含。
// ====================================================================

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
    int pointType = 0;       // 0=未知 1=遥信 2=遥测 3=遥控 4=遥调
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
    int pointNo = 0;
    int pointType = 0;       // 1=遥信 2=遥测
    QString name;
    QString description;
    QString alias;
    QString reference;
    int negative = 0;
    bool timeTag = false;
    QString privateInfo;
    QString remark;
};

/// 主站点表
struct MasterPointRecord {
    int id = 0;
    int projectId = 0;
    int masterPointNo = 0;
    QString name;
    QString description;
    int pointType = 0;       // 1=遥信 2=遥测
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

/// IEC104 通道配置
struct Channel104Config {
    int channelNo = 1;
    QString netcard;
    QString ip;
    QString mask;
    QString gateway;
    QString remoteIp;
    int remotePort = 2404;
    int timeout = 3000;      // 命令确认超时（毫秒）
    int asdu = 1;            // 公共地址（ASDU）
    int scoFormat = 0;       // 遥控/遥调命令字（SCO/SEP）格式：0=国标标准 1=南网扩展
};

/// 后台通道配置（IEC61850 MMS）
struct Channel61850Config {
    int channelNo = 1;
    QString localIp;
    QString localMask;
    QString localGateway;
    QString remoteIp;
    int remotePort = 102;
    int timeoutMs = 5000;
};

struct ChannelBackendConfig {
    int channelNo = 1;
    QString netcard;
    QString ip;
    QString mask;
    QString gateway;
    QString remoteIp;
    int remotePort = 102;
    int timeout = 10;
};

/// IEC61850 协议配置
struct Protocol61850Config {
    int projectId = 0;
    QString version = "Edition 2";
    int mmsPort = 102;
    QString timeSync = "本地时钟";
    bool gooseEnabled = false;
    bool svEnabled = false;
    QString scdFile;
    QString subnet;
    QString netcard;         // A 网网卡
    QString netType = "A";   // 当前配置的 A/B 网：A 或 B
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
    QString notes;

    // 关联的展示信息（查询时 JOIN 填充）
    QString scdReference;
    QString scdPointName;
    int     scdPointType = 0;
    QString rcdPointName;
    int     rcdPointNo = 0;
    QString masterPointName;
    int     masterPointNo = 0;
    int     masterPointType = 0;   // 1=遥信 2=遥测（用于类型筛选）
    int     masterIoa = 0;         // 主站 IOA（104 对点接收匹配用）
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
};
