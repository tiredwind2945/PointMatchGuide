#pragma once

#include <QString>
#include <QStringList>
#include <QVector>
#include <QVariant>
#include <QSqlDatabase>

// ====================================================================
// 数据结构定义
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
    int timeout = 3000;
    int asdu = 1;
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
    bool gooseEnabled = true;
    bool svEnabled = true;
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
    QString iedName;
};

// ====================================================================
// DBManager
// ====================================================================

class DBManager
{
public:
    static DBManager& instance();

    // ---- 配置库 ----
    bool initConfig(const QString &dbPath);
    void closeConfig();
    bool login(const QString &username, const QString &password, UserInfo *out = nullptr);
    bool addUser(const QString &username, const QString &password, const QString &role);
    bool deleteUser(int userId);
    QVector<UserInfo> getAllUsers();
    void setCurrentUser(int userId) { m_currentUserId = userId; }
    int  currentUserId() const { return m_currentUserId; }
    int  addRecentProject(const QString &name, const QString &path,
                          const QString &stationName = QString());
    QVector<RecentProject> getRecentProjects();
    bool removeRecentProject(const QString &path);

    // ---- 工程库 ----
    bool openProject(const QString &projectDir);
    void closeProject();
    bool isProjectOpen() const { return m_projectOpen; }
    QString currentProjectDir() const { return m_projectDir; }
    int  currentProjectId() const { return m_currentProjectId; }
    int  ensureProject(const QString &name, const QString &desc = QString());

    // ---- IEC104 通道配置 ----
    bool saveChannel104Config(int projectId, int channelNo, const Channel104Config &cfg);
    Channel104Config loadChannel104Config(int projectId, int channelNo);

    // ---- 后台通道配置 ----
    bool saveChannelBackendConfig(int projectId, int channelNo, const ChannelBackendConfig &cfg);
    bool saveChannel61850Config(int projectId, int channelNo, const Channel61850Config &cfg);
    QSqlDatabase projectDb() const { return m_projectDb; }
    Channel61850Config loadChannel61850Config(int projectId, int channelNo);
    ChannelBackendConfig loadChannelBackendConfig(int projectId, int channelNo);

    // ---- IEC61850 协议配置 ----
    bool saveProtocol61850Config(int projectId, const Protocol61850Config &cfg);
    Protocol61850Config loadProtocol61850Config(int projectId);
    

    QString getNextFileVersion(int fileType);
    int  saveProjectFile(int fileType, const QString &version,
                         const QString &fileName, const QString &filePath,
                         qint64 fileSize = 0, const QString &md5 = QString());
    bool setProjectFileCurrent(int fileType, int fileId);
    QVector<QVariantMap> getProjectFiles(int fileType = 0);

    // ---- IED ----
    int  saveIED(const QString &name, const QString &manufacturer,
                 const QString &description, const QString &accessPoint,
                 const QString &ip, const QString &subnet = {},
                 const QString &gateway = {},
                 const QString &ipB = {}, const QString &subnetB = {},
                 const QString &gatewayB = {});
    bool hasIEDs();
    void deleteAllIEDs();
    bool swapIedAbIp();
    QVector<QVariantMap> loadIeds();
    QVector<QVariantMap> loadPointsByIed(int iedId);  // 保留：兼容 IED 树展示
    QVector<QVariantMap> loadAllPoints();

    // ---- SCD Point ----
    int  saveScdPoint(int projectId, int iedId,
                       const QString &name, const QString &description,
                       int pointType, const QString &fc,
                       const QString &ldInst, const QString &lnClass,
                       const QString &lnInst, const QString &doName,
                       const QString &daName, const QString &reference,
                       const QString &iedName = QString());
    QVector<ScdPointRecord> loadScdPoints(int projectId);
    QVector<ScdPointRecord> loadAllScdPoints();
    QVector<ScdPointRecord> loadScdPointsByIed(int projectId, int iedId);
    ScdPointRecord loadScdPointByRef(int projectId, const QString &reference);
    QVector<ScdPointRecord> loadScdPointsByRefPrefix(int projectId, const QString &refPrefix);
    void deleteScdPoints(int projectId);

    // ---- RCD Point ----
    int  saveRcdPoint(int projectId,
                       int pointNo, int pointType,
                       const QString &name, const QString &description,
                       const QString &alias, const QString &reference,
                       int negative, bool timeTag,
                       const QString &privateInfo);
    QVector<RcdPointRecord> loadRcdPoints(int projectId);
    QVector<RcdPointRecord> loadAllRcdPoints();
    RcdPointRecord loadRcdPointByPointNo(int projectId, int pointNo);
    void deleteRcdPoints(int projectId);

    // ---- Master Point ----
    int  saveMasterPoint(int projectId,
                          int masterPointNo, const QString &name,
                          const QString &description, int pointType,
                          int ioa, int asdu);
    QVector<MasterPointRecord> loadMasterPoints(int projectId);
    QVector<MasterPointRecord> loadAllMasterPoints();
    MasterPointRecord loadMasterPointByIoa(int projectId, int ioa);
    void deleteMasterPoints(int projectId);

    // ---- CIME ----
    int  saveCimeRecord(const QString &cimeType, const QString &mrid,
                         const QString &name, const QString &pathName,
                         const QString &substationId, const QString &voltageLevelId,
                         const QString &bayId, const QString &fileMd5);
    QVector<CimeRecord> loadCimeRecords(const QString &fileMd5 = QString());

    // ---- Point Mapping ----
    int  savePointMapping(int projectId,
                           int scdPointId, int rcdPointId,
                           int masterPointId, int cimeRecordId,
                           double similarity, const QString &mappingStatus);
    QVector<PointMappingRecord> loadPointMappings(int projectId);
    bool updateMappingCheckStatus(int mappingId, const QString &status);
    bool updateMappingNotes(int mappingId, const QString &notes);
    void deletePointMappings(int projectId);

    /// 清空当前工程的所有导入数据（IED、SCD点、RCD点、主站点、映射）
    void clearAllProjectData();

    // ---- 自动映射 ----
    /// 根据 reference 匹配 RCD → SCD，生成 point_mapping
    int buildRcdToScdMapping(int projectId);
    /// 重载：接受预加载数据，避免重复查询
    int buildRcdToScdMapping(int projectId,
                             const QVector<ScdPointRecord> &scdPoints,
                             const QVector<RcdPointRecord> &rcdPoints);
    /// 根据 IOA 匹配 Master → RCD，生成 point_mapping
    int buildMasterToRcdMapping(int projectId);
    /// 重载：接受预加载数据，避免重复查询
    int buildMasterToRcdMapping(int projectId,
                                const QVector<MasterPointRecord> &masterPoints,
                                const QVector<RcdPointRecord> &rcdPoints);

private:
    DBManager() = default;
    ~DBManager();
    DBManager(const DBManager&) = delete;
    DBManager& operator=(const DBManager&) = delete;

    void createConfigTables();
    void createProjectTables();
    void seedSampleUsers();

    /// 归一化 RCD 引用格式 → SCD 引用格式
    QString normalizeRcdRef(const QString &ref) const;
    /// 提取 LIKE 前缀
    QString extractLikePrefix(const QString &ref) const;

    QSqlDatabase m_configDb;
    QSqlDatabase m_projectDb;
    QString m_configDbPath;
    QString m_projectDir;
    bool m_configOpen = false;
    bool m_projectOpen = false;
    int  m_currentUserId = 0;
    int  m_currentProjectId = 0;
};
