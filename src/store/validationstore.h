#pragma once

#include <QSqlDatabase>
#include <QString>

/// 一条静态校验记录（文件校验 / 一致性校验）
struct ValidationRecord
{
    int id = 0;
    QString checkType;    // file / coherence
    int errCount = 0;
    int warnCount = 0;
    int infoCount = 0;
    int totalCount = 0;
    int passCount = 0;
    int failCount = 0;
    double rate = 0.0;
    QString createdAt;
};

/// 静态校验记录存储（project.db）：validation_record 表，供总览追溯最近校验
class ValidationStore
{
public:
    ValidationStore() = default;

    void setDatabase(const QSqlDatabase &db) { m_db = db; }

    /// 创建校验记录表
    void createTables();

    /// 写入一条校验记录，成功返回记录 id，失败返回 -1
    int saveRecord(int projectId, const ValidationRecord &rec);

    /// 取最近一条校验记录（不限类型）
    ValidationRecord loadLastRecord(int projectId);

    /// 按类型取最近一条校验记录（file / coherence）。
    ValidationRecord loadLastRecord(int projectId, const QString &checkType);

private:
    QSqlDatabase m_db;
};
