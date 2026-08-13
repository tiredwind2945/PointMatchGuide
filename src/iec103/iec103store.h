#pragma once

#include <QSqlDatabase>
#include <QVector>

#include "iec103point.h"

// ====================================================================
// IEC103 点表存储（project.db 的 iec103_point 表）
//
// 表结构：
//   id, device_id, fun, inf, name, type, unit, scale, remark
//   UNIQUE(device_id, fun, inf)
// 与 database/init_database.sql 保持同步。
// ====================================================================

/// IEC103 点表存储
class Iec103Store
{
public:
    Iec103Store() = default;

    void setDatabase(const QSqlDatabase &db) { m_db = db; }

    /// 创建 iec103_point 表（幂等）
    void createTables();

    /// 插入或更新一条点（UNIQUE(device_id,fun,inf) 冲突时覆盖），返回 id
    int savePoint(const Iec103Point &point);
    /// 批量写入（单事务提交，失败回滚），返回成功条数
    int savePoints(const QVector<Iec103Point> &points);

    /// 加载点表（deviceId>0 时按设备过滤，否则加载全部）
    QVector<Iec103Point> loadPoints(int deviceId = 0) const;
    /// 删除指定设备的全部点（deviceId 必须 > 0，防止误传 0 清空整表）
    bool deletePoints(int deviceId);
    /// 显式清空整表（与 deletePoints 区分，调用方需明确意图）
    bool deleteAllPoints();
    /// 删除单条点
    bool deletePoint(int id);
    /// 点表条目数
    int pointCount(int deviceId = 0) const;

private:
    QSqlDatabase m_db;
};
