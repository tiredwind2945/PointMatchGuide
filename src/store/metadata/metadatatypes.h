#pragma once

#include <QString>

/// 配置库中的用户记录。
struct UserInfo
{
    int id = 0;
    QString username;
    QString role;
    bool enabled = true;
    bool mustChangePassword = false;
};

/// 配置库中的安全审计记录。
struct SecurityAuditEntry
{
    int id = 0;
    int userId = 0;
    QString username;
    QString action;
    QString target;
    QString details;
    QString result;
    QString createdAt;
};

/// 配置库中的最近工程记录。
struct RecentProject
{
    int id = 0;
    QString name;
    QString path;
    QString stationName;
    QString lastOpenTime;
};
