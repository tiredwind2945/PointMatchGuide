#pragma once

#include <QSqlDatabase>
#include <QMap>
#include <QString>
#include <QVector>
#include <QMap>
#include "projectdata/pointtypes.h"
#include "store/pointdata/pointdatarecords.h"

/// RCD / 主站点 / CIME 点存储（project.db）：包含合成 RCD 子信号关系。
class PointTableStore
{
public:
    PointTableStore() = default;

    void setDatabase(const QSqlDatabase &db) { m_db = db; }

    /// 创建 rcd_point / master_point / cime_records 表（含索引）
    void createTables();

    /// 校验 RCD 导入所需的当前表结构；只诊断，不修改旧库。
    bool validateRcdSchema(QString *error = nullptr) const;

    // 与点表替换共用调用方事务；失败由调用方回滚。
    bool replaceRcdExpressions(int projectId, const QMap<QString, QString>& expressions, QString* error);
    QMap<QString, QString> loadRcdExpressions(int projectId, QString* error);

    // ---- RCD Point ----
    int saveRcdPoint(int projectId,
                     int orderIndex, int pointNo, int pointType,
                     const QString &name, const QString &description,
                     const QString &alias, const QString &reference,
                     int negative, bool timeTag,
                     const QString &privateInfo, const QStringList &mergedErrors = {},
                     QString *error = nullptr);
    QVector<RcdPointRecord> loadRcdPoints(int projectId);
    QVector<RcdPointRecord> loadAllRcdPoints(QString *error = nullptr);
    RcdPointRecord loadRcdPointByPointNo(int projectId, int pointNo);
    int saveRcdMergedMember(int projectId, int rcdPointId, int sequenceNo,
                           const QString &reference, bool selected,
                           const QString &description = {}, const QString &alias = {},
                           QString *error = nullptr);
    QVector<RcdMergedMemberRecord> loadRcdMergedMembers(int projectId, QString *error = nullptr);
    bool selectRcdMergedMember(int projectId, int rcdPointId, int memberId);
    bool deleteRcdPoints(int projectId, QString *error = nullptr);

    // ---- Master Point ----
    int saveMasterPoint(int projectId,
                        int masterPointNo, const QString &name,
                        const QString &description, int pointType,
                        int ioa, int asdu, double ratio = 1.0);
    QVector<MasterPointRecord> loadMasterPoints(int projectId);
    QVector<MasterPointRecord> loadAllMasterPoints(QString *error = nullptr);
    MasterPointRecord loadMasterPointByIoa(int projectId, int ioa);
    void deleteMasterPoints(int projectId);

    // ---- CIME ----
    int saveCimeRecord(const QString &cimeType, const QString &mrid,
                       const QString &name, const QString &pathName,
                       const QString &substationId, const QString &voltageLevelId,
                       const QString &bayId, const QString &fileMd5);
    QVector<CimeRecord> loadCimeRecords(const QString &fileMd5 = QString());
    void deleteCimeRecords();

    /// 原子替换 CIME，任一记录失败均回滚，保留上一次成功导入的数据。
    bool replaceCimeRecords(const QVector<CimeRecord> &records, QString *error = nullptr);
    /// 按文件类型统计点数，不加载完整点表；类型编码同 project_file。
    QMap<QString, qint64> importedPointCounts(int fileType, QString *error = nullptr) const;

    /// 清空本表族数据（rcd_point + master_point + cime_records）
    void clearAll();

private:
    QSqlDatabase m_db;
};
