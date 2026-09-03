#pragma once

#include <QString>

/// 配置库中的用户记录。
struct UserInfo
{
    int id = 0;
    QString username;
    QString password;
    QString role;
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
