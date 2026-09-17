#pragma once

#include <QString>
#include <QStringList>
#include <QVector>
#include <QSqlDatabase>
#include <functional>

#include "store/configuration/configurationtypes.h"
#include "store/metadata/metadatatypes.h"
#include "store/pointdata/pointdatarecords.h"
#include "pointmatch/stationremotecheck/core/backendverificationtypes.h"
#include "store/configuration/channelconfigstore.h"
#include "store/configuration/pointmatchconfigstore.h"
#include "store/configuration/pointtableimportconfigstore.h"
#include "store/metadata/configstore.h"
#include "store/metadata/projectstore.h"
#include "store/pointdata/iedstore.h"
#include "store/pointdata/mappingstore.h"
#include "store/pointdata/pointtablestore.h"
#include "pointmatch/masterstationpointmatch/store/masterstationpointmatchstore.h"
#include "pointmatch/stationremotecheck/store/backendverificationstore.h"
#include "pointmatch/sequenceforwarding/store/sequenceforwardingstore.h"

/// 数据库管理器（门面）
///
/// 职责收敛为：配置库/工程库连接的生命周期管理、当前用户与工程状态，
/// 以及把具体 SQL 按表族委托给各 Store：
///   ConfigStore（用户/最近工程）、ProjectStore（工程/工程文件）、
///   ChannelConfigStore（通道/协议配置）、IedStore（IED/SCD 点）、
///   PointTableStore（RCD/主站点/CIME）、MappingStore（点映射/自动映射）。
class DBManager
{
public:
    enum class UserPermission
    {
        Operate,
        ManageUsers,
        SignReport
    };

    static DBManager& instance();

    // ---- 配置库 ----
    bool initConfig(const QString &dbPath);
    /// 应在 QApplication 析构前调用；先释放 Store 句柄，再移除命名连接。
    void closeConfig();
    /// 当前登录身份；未登录时返回空值，不再使用隐式 operator 身份。
    QString currentUsername() const { return m_currentUser.username; }
    QString currentUserRole() const { return m_currentUser.role; }
    bool login(const QString &username, const QString &password, UserInfo *out = nullptr);
    bool reauthenticateCurrentUser(const QString &password);
    bool changeCurrentPassword(const QString &newPassword);
    bool canCurrentUser(UserPermission permission) const;
    bool addUser(const QString &username, const QString &password, const QString &role);
    bool deleteUser(int userId);
    QVector<UserInfo> getAllUsers();
    bool recordSecurityAudit(const QString &action, const QString &target,
                             const QString &details, const QString &result);
    QVector<SecurityAuditEntry> getSecurityAudit(int limit = 200);
    int  currentUserId() const { return m_currentUser.id; }
    int  addRecentProject(const QString &name, const QString &path,
                          const QString &stationName = QString());
    QVector<RecentProject> getRecentProjects();
    bool removeRecentProject(const QString &path);
    /// 更新最近工程记录的名称与变电站（路径不变，不刷新打开时间）
    bool updateRecentProject(const QString &path, const QString &name,
                             const QString &stationName = QString());

    // ---- 工程库 ----
    bool openProject(const QString &projectDir);
    /// 调用前结束所有查询/任务并释放外部 projectDb() 副本；允许重复调用。
    void closeProject();
    bool isProjectOpen() const { return m_projectOpen; }
    QString currentProjectDir() const { return m_projectDir; }
    int  currentProjectId() const { return m_currentProjectId; }
    int  ensureProject(const QString &name, const QString &desc = QString(),
                       const QString &mode = QString());
    QString projectMode() const;
    PointTableImportConfig loadPointTableImportConfig(int projectId, int fileType) const;
    bool savePointTableImportConfig(int projectId, const PointTableImportConfig &config);

    // ---- IEC104 客户端配置 ----
    bool saveIec104Config(int projectId, const Iec104Config &cfg);
    Iec104Config loadIec104Config(int projectId);

    QSqlDatabase projectDb() const { return m_projectDb; }
    // ---- IEC61850 协议配置 ----
    bool saveProtocol61850Config(int projectId, const Protocol61850Config &cfg);
    Protocol61850Config loadProtocol61850Config(int projectId);

    QString getNextFileVersion(int fileType);
    int  saveProjectFile(int fileType, const QString &version,
                         const QString &fileName, const QString &filePath,
                         qint64 fileSize = 0, const QString &md5 = QString());
    /// 替换型写入：先删同类型旧记录再插入，避免重复导入 UNIQUE 冲突
    int  replaceProjectFile(int fileType, const QString &version,
                            const QString &fileName, const QString &filePath,
                            qint64 fileSize = 0, const QString &md5 = QString());
    bool setProjectFileCurrent(int fileType, int fileId);
    /// 按 file_type + file_path 删除工程文件记录（用于导入失败时撤销本次登记）
    bool deleteProjectFile(int fileType, const QString &filePath);
    QVector<QVariantMap> getProjectFiles(int fileType = 0);

    /// 回填 SCD 文件版本信息（Edition/Header 版本/生成工具），按 file_path 定位
    bool updateProjectFileScdVersion(const QString &filePath,
                                     const QString &edition,
                                     const QString &scdVersion,
                                     const QString &revision,
                                     const QString &toolId);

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
    QVector<QVariantMap> loadPointsByIed(int iedId);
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
                       int orderIndex, int pointNo, int pointType,
                       const QString &name, const QString &description,
                       const QString &alias, const QString &reference,
                       int negative, bool timeTag,
                       const QString &privateInfo, const QStringList &mergedErrors = {});
    QVector<RcdPointRecord> loadRcdPoints(int projectId);
    QVector<RcdPointRecord> loadAllRcdPoints();
    RcdPointRecord loadRcdPointByPointNo(int projectId, int pointNo);
    int  saveRcdMergedMember(int projectId, int rcdPointId, int sequenceNo,
                             const QString &reference, bool selected,
                             const QString &description = {}, const QString &alias = {});
    QVector<RcdMergedMemberRecord> loadRcdMergedMembers(int projectId);
    bool selectRcdMergedMember(int projectId, int rcdPointId, int memberId);
    void deleteRcdPoints(int projectId);

    // ---- Master Point ----
    int  saveMasterPoint(int projectId,
                          int masterPointNo, const QString &name,
                          const QString &description, int pointType,
                          int ioa, int asdu, double ratio = 1.0);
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
    void deleteCimeRecords();
    bool replaceCimeRecords(const QVector<CimeRecord> &records, QString *error = nullptr);
    QMap<QString, qint64> importedPointCounts(int fileType) const;

    // ---- Point Mapping ----
    int  savePointMapping(int projectId,
                           int scdPointId, int rcdPointId,
                           int masterPointId, int cimeRecordId,
                           double similarity, const QString &mappingStatus);
    QVector<PointMappingRecord> loadPointMappings(int projectId);
    /// 加载以主站点表为基准的主厂站页面只读点表。
    QVector<MasterStationPointRecord> loadMasterStationPointTable(int projectId);
    /// 工程是否已有映射记录（打开工程时判断是否需要重建映射）
    bool hasPointMappings(int projectId);
    /// 更新一条映射的主站/RCD/SCD 关联（传 0/负值表示解除对应关联）
    bool updateMappingLinks(int mappingId, int scdPointId, int rcdPointId, int masterPointId);
    /// 更新映射状态（AUTO / MANUAL / UNMAPPED）
    bool updateMappingStatus(int mappingId, const QString &status);
    /// 设置"人工确认已匹配"标记（一致性校验页专用，与映射管理 MANUAL 状态解耦）
    bool setMappingManualConfirmed(int mappingId, bool confirmed,
                                   const QString &operatorName);
    bool updateMappingCheckStatus(int mappingId, const QString &status);
    bool updateMappingNotes(int mappingId, const QString &notes);
    /// 写回对点测试结果（状态/发送值/接收值/误差/时间）
    bool updateMappingTestResult(int mappingId, const QString &status,
                                 const QString &sent, const QString &recv, double error,
                                 const QString &reason = QString(),
                                 const PointAcceptanceMetadata &metadata = {});
    /// 删除单条映射
    bool deletePointMapping(int mappingId);
    void deletePointMappings(int projectId);

    // ---- 自动对点参数 ----
    PointMatchConfig loadPointMatchConfig(int projectId);
    bool savePointMatchConfig(int projectId, const PointMatchConfig &cfg);

    /// 清空当前工程的所有导入数据（IED、SCD点、RCD点、主站点、映射）
    void clearAllProjectData();

    // ---- 自动映射 ----
    /// 根据 reference 匹配 RCD → SCD，生成 point_mapping
    int buildRcdToScdMapping(int projectId);
    /// 重载：接受预加载数据，避免重复查询
    int buildRcdToScdMapping(int projectId,
                             const QVector<ScdPointRecord> &scdPoints,
                             const QVector<RcdPointRecord> &rcdPoints,
                             const std::function<void(int, int)> &progress = {});
    /// 根据点类型与类型内点号匹配 Master → RCD，生成 point_mapping
    int buildMasterToRcdMapping(int projectId);
    /// 重载：接受预加载数据，避免重复查询
    int buildMasterToRcdMapping(int projectId,
                                const QVector<MasterPointRecord> &masterPoints,
                                const QVector<RcdPointRecord> &rcdPoints,
                                const std::function<void(int, int)> &progress = {});
    // ---- 主厂站自动对点运行记录 ----
    int beginMasterStationPointMatchRun(int projectId);
    bool finishMasterStationPointMatchRun(int runId, const QString &state);
    bool saveMasterStationPointMatchResult(int runId, int projectId,
                                    const MasterStationPointMatchResult &result);
    MasterStationPointMatchRunRecord loadLatestMasterStationPointMatchRun(int projectId);
    QVector<MasterStationPointMatchResult> loadLatestMasterStationPointMatchResults(int projectId);

    // ---- 顺序转发参数与运行记录 ----
    SequenceForwardingConfig loadSequenceForwardingConfig(int projectId);
    bool saveSequenceForwardingConfig(int projectId, const SequenceForwardingConfig &config);
    int beginSequenceForwardingRun(int projectId, int pointType, int totalCount,
                                   const SequenceForwardingConfig &config,
                                   const QString &operatorName);
    int beginSequenceForwardingRunWithSnapshot(
        int projectId, int pointType, const QVector<SequenceForwardingItem> &items,
        const SequenceForwardingConfig &config, const QString &operatorName);
    bool finishSequenceForwardingRun(int runId, const QString &state, int processedCount,
                                     int succeededCount, int failedCount);
    bool discardEmptySequenceForwardingRun(int runId);
    bool saveSequenceForwardingResult(const SequenceForwardingResultRecord &result);
    bool markSequenceForwardingPointStarted(int runId, int queueIndex);
    bool saveSequenceForwardingAttempt(const SequenceForwardingAttemptRecord &attempt);
    QVector<SequenceForwardingAttemptRecord> loadSequenceForwardingAttempts(int runId);
    QHash<int, SequenceForwardingAcceptanceProgress> loadSequenceForwardingAcceptanceProgress(
        int projectId);
    SequenceForwardingRunRecord loadLatestSequenceForwardingRun(int projectId);
    QVector<SequenceForwardingRunRecord> loadSequenceForwardingRuns(int projectId, int limit = 100);
    QVector<SequenceForwardingRunRecord> loadLatestSequenceForwardingRuns(int projectId);
    QVector<SequenceForwardingResultRecord> loadSequenceForwardingResults(int runId);
    bool recoverInterruptedSequenceForwardingRuns(int projectId);

    // ---- 站内后台验证运行记录 ----
    int beginBackendVerificationRun(int projectId);
    bool finishBackendVerificationRun(int runId);
    bool appendBackendMasterEvent(int runId, const MasterStationYxEvent &event);
    bool replaceBackendHistoryEvents(int runId,
                                     const QVector<BackendHistoryEventRecord> &events,
                                     const QString &sourceFile);
    bool replaceBackendVerificationResults(int runId,
                                           const QVector<BackendVerifyResult> &results);
    int latestBackendVerificationRunId(int projectId);
    QString backendVerificationSourceFile(int runId);
    QVector<MasterStationYxEvent> loadBackendMasterEvents(int runId);
    QVector<BackendHistoryEventRecord> loadBackendHistoryEvents(int runId);
    QVector<BackendVerifyResult> loadBackendVerificationResults(int runId);

private:
    DBManager();
    ~DBManager();
    DBManager(const DBManager&) = delete;
    DBManager& operator=(const DBManager&) = delete;

    QSqlDatabase m_configDb;
    QSqlDatabase m_projectDb;
    QString m_configDbPath;
    QString m_projectDir;
    bool m_configOpen = false;
    bool m_projectOpen = false;
    UserInfo m_currentUser;
    int  m_currentProjectId = 0;

    // ---- 按表族拆分的存储（声明顺序即构造顺序）----
    ConfigStore m_configStore;
    ProjectStore m_projectStore;
    ChannelConfigStore m_channelStore;
    IedStore m_iedStore;
    PointTableStore m_pointStore;
    MappingStore m_mappingStore;   // 依赖 m_iedStore（构造时注入）
    PointMatchConfigStore m_pointMatchConfigStore;
    PointTableImportConfigStore m_pointTableImportConfigStore;
    MasterStationPointMatchStore m_masterStationPointMatchStore;
    BackendVerificationStore m_backendVerificationStore;
    SequenceForwardingStore m_sequenceForwardingStore;
};
