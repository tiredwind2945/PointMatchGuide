#pragma once

#include <QSqlDatabase>
#include <QString>
#include <QStringList>
#include <QVector>
#include "store/metadata/metadatatypes.h"

/// 配置库存储（config.db）：用户与最近工程
///
/// 只负责 users / recent_projects 两张表的建表与增删改查，
/// 数据库连接句柄由调用方注入，每个线程使用独立连接。
class ConfigStore
{
public:
    ConfigStore() = default;

    void setDatabase(const QSqlDatabase &db) { m_db = db; }

    /// 创建 users / security_audit_log / recent_projects 表
    void createTables();

    /// 首次启动写入唯一初始管理员；首次登录必须修改初始密码。
    void seedInitialAdministrator();

    bool login(const QString &username, const QString &password, UserInfo *out = nullptr);
    bool verifyUserPassword(int userId, const QString &password);
    bool changePassword(int userId, const QString &newPassword);
    bool addUser(const QString &username, const QString &password, const QString &role);
    bool deleteUser(int userId);
    QVector<UserInfo> getAllUsers();
    bool appendSecurityAudit(const SecurityAuditEntry &entry);
    QVector<SecurityAuditEntry> getSecurityAudit(int limit = 200);

    /// 按路径新增或刷新最近工程；刷新后该工程位于最近工程列表首位。
    int addRecentProject(const QString &name, const QString &path,
                         const QString &stationName = QString());
    QVector<RecentProject> getRecentProjects(QString *error = nullptr);
    bool removeRecentProject(const QString &path);
    /// 更新最近工程记录的名称与变电站（路径不变，不刷新打开时间）
    bool updateRecentProject(const QString &path, const QString &name,
                             const QString &stationName = QString());

private:
    QSqlDatabase m_db;
};
