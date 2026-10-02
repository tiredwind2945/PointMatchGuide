#include "store/facade/dbmanager.h"

#include "projectdata/mapping/mappingrebuild.h"
#include "pointmatch/masterstationsimulation/store/preacceptancestore.h"

#include <QSqlQuery>
#include <QSqlError>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QCoreApplication>
#include <QDateTime>
#include <QSet>

namespace {

bool hasCurrentUserSchema(const QSqlDatabase &database)
{
    QSqlQuery schema(database);
    if (!schema.exec(QStringLiteral("PRAGMA table_info(users)")))
        return false;

    QSet<QString> columns;
    while (schema.next())
        columns.insert(schema.value(1).toString());

    const QSet<QString> requiredColumns{
        QStringLiteral("id"),
        QStringLiteral("username"),
        QStringLiteral("password_hash"),
        QStringLiteral("role"),
        QStringLiteral("enable"),
        QStringLiteral("must_change_password"),
        QStringLiteral("last_login_time"),
        QStringLiteral("created_at")};
    for (const QString &requiredColumn : requiredColumns) {
        if (!columns.contains(requiredColumn))
            return false;
    }
    return true;
}

} // namespace

// ====================================================================
// 生命周期
// ====================================================================

DBManager& DBManager::instance()
{
    static DBManager inst;
    return inst;
}

DBManager::DBManager()
{
}

DBManager::~DBManager()
{
    closeConfig();
    closeProject();
}

bool DBManager::replaceCimeRecords(const QVector<CimeRecord> &records, QString *error)
{
    return m_pointStore.replaceCimeRecords(records, error);
}

QMap<QString, qint64> DBManager::importedPointCounts(int fileType) const
{
    return m_projectOpen ? m_pointStore.importedPointCounts(fileType) : QMap<QString, qint64>();
}

// ====================================================================
// 配置库（config.db）
// ====================================================================

bool DBManager::initConfig(const QString &dbPath)
{
    if (m_configOpen)
        return true;

    m_configDbPath = dbPath;
    m_configDb = QSqlDatabase::addDatabase("QSQLITE", "config_conn");
    m_configDb.setDatabaseName(dbPath);

    if (!m_configDb.open()) {
        qCritical() << "Failed to open config database:" << m_configDb.lastError().text();
        return false;
    }

    {
        QSqlQuery q(m_configDb);
        q.exec("PRAGMA foreign_keys = ON");
    }

    qDebug() << "Config database opened:" << dbPath;
    m_configStore.setDatabase(m_configDb);
    m_configStore.createTables();

    // 早期版本使用明文 password 字段，CREATE TABLE IF NOT EXISTS 不会把旧表
    // 变为当前安全结构。配置库不做历史迁移：关闭连接并删除旧库，然后用当前
    // Schema 重建，确保首次启动始终能够得到 admin 管理员。
    if (!hasCurrentUserSchema(m_configDb)) {
        m_configStore.setDatabase(QSqlDatabase());
        m_configDb.close();
        if (!QFile::remove(dbPath)) {
            qCritical() << "Failed to remove incompatible config database:" << dbPath;
            return false;
        }
        QFile::remove(dbPath + QStringLiteral("-wal"));
        QFile::remove(dbPath + QStringLiteral("-shm"));
        qWarning() << "Incompatible config database removed and will be recreated:" << dbPath;

        if (!m_configDb.open()) {
            qCritical() << "Failed to recreate config database:"
                        << m_configDb.lastError().text();
            return false;
        }
        QSqlQuery pragma(m_configDb);
        pragma.exec(QStringLiteral("PRAGMA foreign_keys = ON"));
        m_configStore.setDatabase(m_configDb);
        m_configStore.createTables();
        if (!hasCurrentUserSchema(m_configDb)) {
            qCritical() << "Recreated config database does not match current schema";
            return false;
        }
    }

    m_configStore.seedInitialAdministrator();
    m_configOpen = true;
#if !POINTMATCH_ENABLE_TEST_SECURITY
    // 本地身份只用于日常操作与报告署名，不冒充数据库中的已认证账号。
    m_currentUser = UserInfo();
    m_currentUser.username = QStringLiteral("本地操作员");
    m_currentUser.role = QStringLiteral("本地使用");
#endif
    return true;
}

void DBManager::closeConfig()
{
    // removeDatabase 前释放所有共享句柄；空句柄路径不再访问 Qt 全局连接表，
    // 使 main 已完成清理后的静态单例析构保持无操作。
    const QString connectionName = m_configDb.connectionName();
    m_configStore.setDatabase(QSqlDatabase());
    if (m_configDb.isValid())
        m_configDb.close();
    m_configDb = QSqlDatabase();
    m_configOpen = false;
    m_currentUser = UserInfo();
    if (!connectionName.isEmpty())
        QSqlDatabase::removeDatabase(connectionName);
}

bool DBManager::login(const QString &username, const QString &password, UserInfo *out)
{
    UserInfo user;
    const bool accepted = m_configStore.login(username, password, &user);
    SecurityAuditEntry audit;
    audit.userId = accepted ? user.id : 0;
    audit.username = username.trimmed();
    audit.action = QStringLiteral("LOGIN");
    audit.target = QStringLiteral("application");
    audit.result = accepted ? QStringLiteral("SUCCESS") : QStringLiteral("DENIED");
    m_configStore.appendSecurityAudit(audit);
    if (!accepted)
        return false;
    m_currentUser = user;
    if (out)
        *out = user;
    return true;
}

bool DBManager::reauthenticateCurrentUser(const QString &password)
{
    return m_currentUser.id > 0
        && m_configStore.verifyUserPassword(m_currentUser.id, password);
}

bool DBManager::changeCurrentPassword(const QString &newPassword)
{
    if (m_currentUser.id <= 0)
        return false;
    const bool changed = m_configStore.changePassword(m_currentUser.id, newPassword);
    recordSecurityAudit(QStringLiteral("CHANGE_PASSWORD"), m_currentUser.username,
                        QString(), changed ? QStringLiteral("SUCCESS")
                                           : QStringLiteral("FAILED"));
    if (changed)
        m_currentUser.mustChangePassword = false;
    return changed;
}

bool DBManager::canCurrentUser(UserPermission permission) const
{
#if !POINTMATCH_ENABLE_TEST_SECURITY
    if (permission == UserPermission::Operate || permission == UserPermission::SignReport)
        return m_configOpen;
#endif
    if (m_currentUser.id <= 0 || !m_currentUser.enabled)
        return false;
    if (permission == UserPermission::ManageUsers)
        return m_currentUser.role == QStringLiteral("管理员");
    if (permission == UserPermission::Operate || permission == UserPermission::SignReport)
        return m_currentUser.role == QStringLiteral("管理员")
            || m_currentUser.role == QStringLiteral("操作员");
    return false;
}

bool DBManager::addUser(const QString &username, const QString &password, const QString &role)
{
    if (!canCurrentUser(UserPermission::ManageUsers)) {
        recordSecurityAudit(QStringLiteral("ADD_USER"), username, role,
                            QStringLiteral("DENIED"));
        return false;
    }
    const bool added = m_configStore.addUser(username, password, role);
    recordSecurityAudit(QStringLiteral("ADD_USER"), username, role,
                        added ? QStringLiteral("SUCCESS") : QStringLiteral("FAILED"));
    return added;
}

bool DBManager::deleteUser(int userId)
{
    // 不允许删除当前登录用户（守卫逻辑保留在门面，Store 保持纯粹）
    if (!canCurrentUser(UserPermission::ManageUsers)) {
        recordSecurityAudit(QStringLiteral("DELETE_USER"), QString::number(userId),
                            QString(), QStringLiteral("DENIED"));
        return false;
    }
    if (userId == m_currentUser.id) {
        qWarning() << "Cannot delete current user:" << userId;
        return false;
    }
    const auto users = m_configStore.getAllUsers();
    int administratorCount = 0;
    bool targetIsAdministrator = false;
    for (const auto &user : users) {
        if (user.role == QLatin1String("管理员"))
            ++administratorCount;
        if (user.id == userId)
            targetIsAdministrator = user.role == QLatin1String("管理员");
    }
    if (targetIsAdministrator && administratorCount <= 1)
        return false;
    const bool deleted = m_configStore.deleteUser(userId);
    recordSecurityAudit(QStringLiteral("DELETE_USER"), QString::number(userId),
                        QString(), deleted ? QStringLiteral("SUCCESS")
                                           : QStringLiteral("FAILED"));
    return deleted;
}

QVector<UserInfo> DBManager::getAllUsers()
{
    return m_configStore.getAllUsers();
}

bool DBManager::recordSecurityAudit(const QString &action, const QString &target,
                                    const QString &details, const QString &result)
{
    SecurityAuditEntry entry;
    entry.userId = m_currentUser.id;
    entry.username = m_currentUser.username;
    entry.action = action;
    entry.target = target;
    entry.details = details;
    entry.result = result;
    return m_configStore.appendSecurityAudit(entry);
}

QVector<SecurityAuditEntry> DBManager::getSecurityAudit(int limit)
{
    return canCurrentUser(UserPermission::ManageUsers)
        ? m_configStore.getSecurityAudit(limit) : QVector<SecurityAuditEntry>();
}

int DBManager::addRecentProject(const QString &name, const QString &path,
                                const QString &stationName)
{
    return m_configStore.addRecentProject(name, path, stationName);
}

QVector<RecentProject> DBManager::getRecentProjects()
{
    return m_configStore.getRecentProjects();
}

bool DBManager::removeRecentProject(const QString &path)
{
    return m_configStore.removeRecentProject(path);
}

bool DBManager::updateRecentProject(const QString &path, const QString &name,
                                    const QString &stationName)
{
    return m_configStore.updateRecentProject(path, name, stationName);
}

// ====================================================================
// 工程库（project.db）
// ====================================================================

bool DBManager::openProject(const QString &projectDir)
{
    closeProject();

    m_projectDir = projectDir;
    QString dbPath = projectDir + "/project.db";

    if (!QFile::exists(dbPath)) {
        qCritical() << "project.db not found:" << dbPath;
        return false;
    }

    m_projectDb = QSqlDatabase::addDatabase("QSQLITE", "project_conn");
    m_projectDb.setDatabaseName(dbPath);

    if (!m_projectDb.open()) {
        qCritical() << "Failed to open project database:" << m_projectDb.lastError().text();
        m_projectDir.clear();
        return false;
    }

    {
        QSqlQuery q(m_projectDb);
        q.exec("PRAGMA foreign_keys = ON");
    }

    qDebug() << "Project database opened:" << dbPath;

    // 注入连接句柄，并按依赖顺序建表：工程 → IED/点表 → 映射 → 通道配置
    m_projectStore.setDatabase(m_projectDb);
    m_channelStore.setDatabase(m_projectDb);
    m_iedStore.setDatabase(m_projectDb);
    m_pointStore.setDatabase(m_projectDb);
    m_mappingStore.setDatabase(m_projectDb);
    m_masterStationPointMatchStore.setDatabase(m_projectDb);
    m_backendVerificationStore.setDatabase(m_projectDb);
    m_sequenceForwardingStore.setDatabase(m_projectDb);
    m_pointTableImportConfigStore.setDatabase(m_projectDb);

    m_projectStore.createTables();
    const bool preAcceptanceCreated = [this] {
        PreAcceptanceStore store;
        store.setDatabase(m_projectDb);
        return store.createTables();
    }();
    if (!preAcceptanceCreated) {
        qCritical() << "Failed to create preacceptance schema";
        closeProject();
        return false;
    }

    QString projectValidationError;
    if (!m_projectStore.validateSingleProject(&projectValidationError)) {
        qCritical() << "Invalid project database:" << projectValidationError;
        closeProject();
        return false;
    }

    m_iedStore.createTables();
    m_pointStore.createTables();
    m_mappingStore.createTables();
    m_masterStationPointMatchStore.createTables();
    m_backendVerificationStore.createTables();
    m_sequenceForwardingStore.createTables();
    m_channelStore.createTables();
    m_pointMatchConfigStore.setDatabase(m_projectDb);
    m_pointMatchConfigStore.createTables();
    m_pointTableImportConfigStore.createTables();

    m_projectOpen = true;
    return true;
}

void DBManager::closeProject()
{
    // 所有 Store 都持有 QSqlDatabase 的副本，必须先解除注入，再移除连接。
    const QString connectionName = m_projectDb.connectionName();
    const QSqlDatabase empty;
    m_projectStore.setDatabase(empty);
    m_channelStore.setDatabase(empty);
    m_iedStore.setDatabase(empty);
    m_pointStore.setDatabase(empty);
    m_mappingStore.setDatabase(empty);
    m_pointMatchConfigStore.setDatabase(empty);
    m_pointTableImportConfigStore.setDatabase(empty);
    m_masterStationPointMatchStore.setDatabase(empty);
    m_backendVerificationStore.setDatabase(empty);
    m_sequenceForwardingStore.setDatabase(empty);
    if (m_projectDb.isValid())
        m_projectDb.close();
    m_projectDb = QSqlDatabase();
    m_projectOpen = false;
    m_projectDir.clear();
    m_currentProjectId = 0;

    if (!connectionName.isEmpty())
        QSqlDatabase::removeDatabase(connectionName);
}

int DBManager::ensureProject(const QString &name, const QString &desc, const QString &mode)
{
    m_currentProjectId = m_projectStore.ensureProject(name, desc, mode);
    return m_currentProjectId;
}

PointTableImportConfig DBManager::loadPointTableImportConfig(int projectId, int fileType) const
{
    return m_pointTableImportConfigStore.load(projectId, fileType);
}

bool DBManager::savePointTableImportConfig(int projectId,
                                           const PointTableImportConfig &config)
{
    return m_pointTableImportConfigStore.save(projectId, config);
}

int DBManager::beginMasterStationPointMatchRun(int projectId)
{
    return m_masterStationPointMatchStore.beginRun(projectId);
}

bool DBManager::finishMasterStationPointMatchRun(int runId, const QString &state)
{
    return m_masterStationPointMatchStore.finishRun(runId, state);
}

bool DBManager::saveMasterStationPointMatchResult(int runId, int projectId,
                                           const MasterStationPointMatchResult &result)
{
    return m_masterStationPointMatchStore.saveResult(runId, projectId, result);
}

MasterStationPointMatchRunRecord DBManager::loadLatestMasterStationPointMatchRun(int projectId)
{
    return m_masterStationPointMatchStore.loadLatestRun(projectId);
}

QVector<MasterStationPointMatchResult> DBManager::loadLatestMasterStationPointMatchResults(int projectId)
{
    return m_masterStationPointMatchStore.loadLatestResults(projectId);
}

SequenceForwardingConfig DBManager::loadSequenceForwardingConfig(int projectId)
{
    return m_sequenceForwardingStore.loadConfig(projectId);
}

bool DBManager::saveSequenceForwardingConfig(int projectId,
                                             const SequenceForwardingConfig &config)
{
    return m_sequenceForwardingStore.saveConfig(projectId, config);
}

int DBManager::beginSequenceForwardingRun(int projectId, int pointType, int totalCount,
                                          const SequenceForwardingConfig &config,
                                          const QString &operatorName)
{
    return m_sequenceForwardingStore.beginRun(projectId, pointType, totalCount, config,
                                              operatorName);
}

int DBManager::beginSequenceForwardingRunWithSnapshot(
    int projectId, int pointType, const QVector<SequenceForwardingItem> &items,
    const SequenceForwardingConfig &config, const QString &operatorName)
{
    return m_sequenceForwardingStore.beginRunWithSnapshot(projectId, pointType, items,
                                                          config, operatorName);
}

bool DBManager::finishSequenceForwardingRun(int runId, const QString &state, int processedCount,
                                            int succeededCount, int failedCount)
{
    return m_sequenceForwardingStore.finishRun(runId, state, processedCount,
                                               succeededCount, failedCount);
}

bool DBManager::discardEmptySequenceForwardingRun(int runId)
{
    return m_sequenceForwardingStore.discardEmptyRun(runId);
}

bool DBManager::markSequenceForwardingPointStarted(int runId, int queueIndex)
{
    return m_sequenceForwardingStore.markPointStarted(runId, queueIndex);
}

bool DBManager::saveSequenceForwardingResult(const SequenceForwardingResultRecord &result)
{
    return m_sequenceForwardingStore.saveResult(result);
}

bool DBManager::saveSequenceForwardingAttempt(
    const SequenceForwardingAttemptRecord &attempt)
{
    return m_sequenceForwardingStore.saveAttempt(attempt);
}

QVector<SequenceForwardingAttemptRecord> DBManager::loadSequenceForwardingAttempts(int runId)
{
    return m_sequenceForwardingStore.loadAttempts(runId);
}

QHash<int, SequenceForwardingAcceptanceProgress>
DBManager::loadSequenceForwardingAcceptanceProgress(int projectId)
{
    return m_sequenceForwardingStore.loadAcceptanceProgress(projectId);
}

SequenceForwardingRunRecord DBManager::loadLatestSequenceForwardingRun(int projectId)
{
    return m_sequenceForwardingStore.loadLatestRun(projectId);
}

QVector<SequenceForwardingRunRecord> DBManager::loadSequenceForwardingRuns(int projectId, int limit)
{
    return m_sequenceForwardingStore.loadRuns(projectId, limit);
}

QVector<SequenceForwardingRunRecord> DBManager::loadLatestSequenceForwardingRuns(int projectId)
{
    return m_sequenceForwardingStore.loadLatestRuns(projectId);
}

QVector<SequenceForwardingResultRecord> DBManager::loadSequenceForwardingResults(int runId)
{
    return m_sequenceForwardingStore.loadResults(runId);
}

bool DBManager::recoverInterruptedSequenceForwardingRuns(int projectId)
{
    return m_sequenceForwardingStore.recoverInterruptedRuns(projectId);
}

int DBManager::beginBackendVerificationRun(int projectId)
{ return m_backendVerificationStore.beginRun(projectId); }
bool DBManager::finishBackendVerificationRun(int runId)
{ return m_backendVerificationStore.finishRun(runId); }
bool DBManager::appendBackendMasterEvent(int runId, const MasterStationYxEvent &event)
{ return m_backendVerificationStore.appendMasterEvent(runId, event); }
bool DBManager::replaceBackendHistoryEvents(
    int runId, const QVector<BackendHistoryEventRecord> &events, const QString &sourceFile)
{ return m_backendVerificationStore.replaceHistoryEvents(runId, events, sourceFile); }
bool DBManager::replaceBackendVerificationResults(
    int runId, const QVector<BackendVerifyResult> &results)
{ return m_backendVerificationStore.replaceResults(runId, results); }
int DBManager::latestBackendVerificationRunId(int projectId)
{ return m_backendVerificationStore.latestRunId(projectId); }
QString DBManager::backendVerificationSourceFile(int runId)
{ return m_backendVerificationStore.sourceFile(runId); }
QVector<MasterStationYxEvent> DBManager::loadBackendMasterEvents(int runId)
{ return m_backendVerificationStore.loadMasterEvents(runId); }
QVector<BackendHistoryEventRecord> DBManager::loadBackendHistoryEvents(int runId)
{ return m_backendVerificationStore.loadHistoryEvents(runId); }
QVector<BackendVerifyResult> DBManager::loadBackendVerificationResults(int runId)
{ return m_backendVerificationStore.loadResults(runId); }

QString DBManager::projectMode() const
{
    return m_projectStore.projectMode();
}

// ====================================================================
// 通道 / 协议配置
// ====================================================================

bool DBManager::saveIec104Config(int projectId, const Iec104Config &cfg)
{
    return m_channelStore.saveIec104Config(projectId, cfg);
}

Iec104Config DBManager::loadIec104Config(int projectId)
{
    return m_channelStore.loadIec104Config(projectId);
}

bool DBManager::saveProtocol61850Config(int projectId, const Protocol61850Config &cfg)
{
    return m_channelStore.saveProtocol61850Config(projectId, cfg);
}

Protocol61850Config DBManager::loadProtocol61850Config(int projectId)
{
    return m_channelStore.loadProtocol61850Config(projectId);
}

// ====================================================================
// 工程文件
// ====================================================================

QString DBManager::getNextFileVersion(int fileType)
{
    return m_projectStore.getNextFileVersion(fileType);
}

int DBManager::saveProjectFile(int fileType, const QString &version,
                               const QString &fileName, const QString &filePath,
                               qint64 fileSize, const QString &md5)
{
    return m_projectStore.saveProjectFile(fileType, version, fileName, filePath, fileSize, md5);
}

int DBManager::replaceProjectFile(int fileType, const QString &version,
                                  const QString &fileName, const QString &filePath,
                                  qint64 fileSize, const QString &md5)
{
    return m_projectStore.replaceProjectFile(fileType, version, fileName, filePath, fileSize, md5);
}

bool DBManager::updateProjectFileScdVersion(const QString &filePath,
                                            const QString &edition,
                                            const QString &scdVersion,
                                            const QString &revision,
                                            const QString &toolId)
{
    return m_projectStore.updateProjectFileScdVersion(filePath, edition, scdVersion, revision, toolId);
}

bool DBManager::setProjectFileCurrent(int fileType, int fileId)
{
    return m_projectStore.setProjectFileCurrent(fileType, fileId);
}

bool DBManager::deleteProjectFile(int fileType, const QString &filePath)
{
    return m_projectStore.deleteProjectFile(fileType, filePath);
}

QVector<QVariantMap> DBManager::getProjectFiles(int fileType)
{
    return m_projectStore.getProjectFiles(fileType);
}

// ====================================================================
// IED / SCD 点
// ====================================================================

int DBManager::saveIED(const QString &name, const QString &manufacturer,
                       const QString &description, const QString &accessPoint,
                       const QString &ip, const QString &subnet,
                       const QString &gateway, const QString &ipB,
                       const QString &subnetB, const QString &gatewayB)
{
    return m_iedStore.saveIED(name, manufacturer, description, accessPoint,
                              ip, subnet, gateway, ipB, subnetB, gatewayB);
}

bool DBManager::hasIEDs()
{
    return m_iedStore.hasIEDs();
}

void DBManager::deleteAllIEDs()
{
    m_iedStore.deleteAllIEDs();
}

bool DBManager::swapIedAbIp()
{
    return m_iedStore.swapIedAbIp();
}

QVector<QVariantMap> DBManager::loadIeds()
{
    return m_iedStore.loadIeds();
}

QVector<QVariantMap> DBManager::loadPointsByIed(int iedId)
{
    return m_iedStore.loadPointsByIed(iedId);
}

QVector<QVariantMap> DBManager::loadAllPoints()
{
    return m_iedStore.loadAllPoints();
}

int DBManager::saveScdPoint(int projectId, int iedId,
                            const QString &name, const QString &description,
                            int pointType, const QString &fc,
                            const QString &ldInst, const QString &lnClass,
                            const QString &lnInst, const QString &doName,
                            const QString &daName, const QString &reference,
                            const QString &iedName)
{
    return m_iedStore.saveScdPoint(projectId, iedId, name, description, pointType,
                                   fc, ldInst, lnClass, lnInst, doName, daName,
                                   reference, iedName);
}

QVector<ScdPointRecord> DBManager::loadScdPoints(int projectId)
{
    return m_iedStore.loadScdPoints(projectId);
}

QVector<ScdPointRecord> DBManager::loadAllScdPoints()
{
    return m_iedStore.loadAllScdPoints();
}

QVector<ScdPointRecord> DBManager::loadScdPointsByIed(int projectId, int iedId)
{
    return m_iedStore.loadScdPointsByIed(projectId, iedId);
}

ScdPointRecord DBManager::loadScdPointByRef(int projectId, const QString &reference)
{
    return m_iedStore.loadScdPointByRef(projectId, reference);
}

QVector<ScdPointRecord> DBManager::loadScdPointsByRefPrefix(int projectId, const QString &refPrefix)
{
    return m_iedStore.loadScdPointsByRefPrefix(projectId, refPrefix);
}

void DBManager::deleteScdPoints(int projectId)
{
    m_iedStore.deleteScdPoints(projectId);
}

// ====================================================================
// RCD / 主站点 / CIME 点
// ====================================================================

int DBManager::saveRcdPoint(int projectId,
                            int orderIndex, int pointNo, int pointType,
                            const QString &name, const QString &description,
                            const QString &alias, const QString &reference,
                            int negative, bool timeTag,
                            const QString &privateInfo, const QStringList &mergedErrors)
{
    return m_pointStore.saveRcdPoint(projectId, orderIndex, pointNo, pointType, name, description,
                                     alias, reference, negative, timeTag, privateInfo, mergedErrors);
}

QVector<RcdPointRecord> DBManager::loadRcdPoints(int projectId)
{
    return m_pointStore.loadRcdPoints(projectId);
}

QVector<RcdPointRecord> DBManager::loadAllRcdPoints()
{
    return m_pointStore.loadAllRcdPoints();
}

RcdPointRecord DBManager::loadRcdPointByPointNo(int projectId, int pointNo)
{
    return m_pointStore.loadRcdPointByPointNo(projectId, pointNo);
}

int DBManager::saveRcdMergedMember(int projectId, int rcdPointId, int sequenceNo,
                                    const QString &reference, bool selected,
                                    const QString &description, const QString &alias)
{
    return m_pointStore.saveRcdMergedMember(projectId, rcdPointId, sequenceNo,
                                          reference, selected, description, alias);
}

QVector<RcdMergedMemberRecord> DBManager::loadRcdMergedMembers(int projectId)
{
    return m_pointStore.loadRcdMergedMembers(projectId);
}

bool DBManager::selectRcdMergedMember(int projectId, int rcdPointId, int memberId)
{
    return m_pointStore.selectRcdMergedMember(projectId, rcdPointId, memberId);
}

void DBManager::deleteRcdPoints(int projectId)
{
    m_pointStore.deleteRcdPoints(projectId);
}

int DBManager::saveMasterPoint(int projectId,
                               int masterPointNo, const QString &name,
                               const QString &description, int pointType,
                               int ioa, int asdu, double ratio)
{
    return m_pointStore.saveMasterPoint(projectId, masterPointNo, name, description,
                                        pointType, ioa, asdu, ratio);
}

QVector<MasterPointRecord> DBManager::loadMasterPoints(int projectId)
{
    return m_pointStore.loadMasterPoints(projectId);
}

QVector<MasterPointRecord> DBManager::loadAllMasterPoints()
{
    return m_pointStore.loadAllMasterPoints();
}

MasterPointRecord DBManager::loadMasterPointByIoa(int projectId, int ioa)
{
    return m_pointStore.loadMasterPointByIoa(projectId, ioa);
}

void DBManager::deleteMasterPoints(int projectId)
{
    m_pointStore.deleteMasterPoints(projectId);
}

int DBManager::saveCimeRecord(const QString &cimeType, const QString &mrid,
                              const QString &name, const QString &pathName,
                              const QString &substationId, const QString &voltageLevelId,
                              const QString &bayId, const QString &fileMd5)
{
    return m_pointStore.saveCimeRecord(cimeType, mrid, name, pathName,
                                       substationId, voltageLevelId, bayId, fileMd5);
}

QVector<CimeRecord> DBManager::loadCimeRecords(const QString &fileMd5)
{
    return m_pointStore.loadCimeRecords(fileMd5);
}

void DBManager::deleteCimeRecords()
{
    m_pointStore.deleteCimeRecords();
}

// ====================================================================
// 点映射 / 自动映射
// ====================================================================

int DBManager::savePointMapping(int projectId,
                                int scdPointId, int rcdPointId,
                                int masterPointId, int cimeRecordId,
                                double similarity, const QString &mappingStatus)
{
    return m_mappingStore.savePointMapping(projectId, scdPointId, rcdPointId,
                                           masterPointId, cimeRecordId,
                                           similarity, mappingStatus);
}

QVector<PointMappingRecord> DBManager::loadPointMappings(int projectId)
{
    return m_mappingStore.loadPointMappings(projectId);
}

QVector<MasterStationPointRecord> DBManager::loadMasterStationPointTable(int projectId)
{
    return m_mappingStore.loadMasterStationPointTable(projectId);
}

bool DBManager::hasPointMappings(int projectId)
{
    return m_mappingStore.hasPointMappings(projectId);
}

bool DBManager::updateMappingLinks(int mappingId, int scdPointId, int rcdPointId, int masterPointId)
{
    return m_mappingStore.updateMappingLinks(mappingId, scdPointId, rcdPointId, masterPointId);
}

bool DBManager::updateMappingStatus(int mappingId, const QString &status)
{
    return m_mappingStore.updateMappingStatus(mappingId, status);
}

bool DBManager::setMappingManualConfirmed(int mappingId, bool confirmed,
                                          const QString &operatorName)
{
    return m_mappingStore.setMappingManualConfirmed(mappingId, confirmed, operatorName);
}

bool DBManager::updateMappingCheckStatus(int mappingId, const QString &status)
{
    return m_mappingStore.updateMappingCheckStatus(mappingId, status);
}

bool DBManager::updateMappingNotes(int mappingId, const QString &notes)
{
    return m_mappingStore.updateMappingNotes(mappingId, notes);
}

bool DBManager::updateMappingTestResult(int mappingId, const QString &status,
                                        const QString &sent, const QString &recv,
                                        double error, const QString &reason,
                                        const PointAcceptanceMetadata &metadata)
{
    PointAcceptanceMetadata completed = metadata;
    if (completed.acceptanceTime.isEmpty())
        completed.acceptanceTime = QDateTime::currentDateTime().toString(Qt::ISODateWithMs);
    if (completed.acceptorName.isEmpty())
        completed.acceptorName = currentUsername();
    return m_mappingStore.updateMappingTestResult(
        mappingId, status, sent, recv, error, reason, completed);
}

bool DBManager::deletePointMapping(int mappingId)
{
    return m_mappingStore.deletePointMapping(mappingId);
}

void DBManager::deletePointMappings(int projectId)
{
    m_mappingStore.deletePointMappings(projectId);
}

PointMatchConfig DBManager::loadPointMatchConfig(int projectId)
{
    return m_pointMatchConfigStore.load(projectId);
}

bool DBManager::savePointMatchConfig(int projectId, const PointMatchConfig &cfg)
{
    return m_pointMatchConfigStore.save(projectId, cfg);
}

/// 清空当前工程的所有导入数据（按外键约束顺序删除）
void DBManager::clearAllProjectData()
{
    m_mappingStore.clearAll();
    m_iedStore.clearAll();
    m_pointStore.clearAll();
    QSqlQuery q(m_projectDb);
    // 重置自增计数器
    q.exec("DELETE FROM sqlite_sequence");
}

int DBManager::buildRcdToScdMapping(int projectId)
{
    auto scdPoints = loadAllScdPoints();
    auto rcdPoints = loadAllRcdPoints();
    return buildRcdToScdMapping(projectId, scdPoints, rcdPoints);
}

int DBManager::buildRcdToScdMapping(int projectId,
                                    const QVector<ScdPointRecord> &scdPoints,
                                    const QVector<RcdPointRecord> &rcdPoints,
                                    const std::function<void(int, int)> &progress)
{
    return MappingRebuild::buildRcdToScdMapping(
        m_mappingStore, projectId, scdPoints, rcdPoints, progress);
}

int DBManager::buildMasterToRcdMapping(int projectId)
{
    auto masterPoints = loadMasterPoints(projectId);
    auto rcdPoints = loadAllRcdPoints();
    return buildMasterToRcdMapping(projectId, masterPoints, rcdPoints);
}

int DBManager::buildMasterToRcdMapping(int projectId,
                                       const QVector<MasterPointRecord> &masterPoints,
                                       const QVector<RcdPointRecord> &rcdPoints,
                                       const std::function<void(int, int)> &progress)
{
    return MappingRebuild::buildMasterToRcdMapping(
        m_mappingStore, projectId, masterPoints, rcdPoints, progress);
}
