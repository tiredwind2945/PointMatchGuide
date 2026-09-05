#pragma once

#include <QObject>
#include <QString>
#include <QList>
#include <memory>
#include "integration/powercomm/dataparsers.h"
#include "projectdata/import/projectmanager.h"

class QSqlDatabase;
class PointTableStore;
class MappingStore;
class IedStore;

/// 主站点表导入工作线程（参照 ScdWorker 模式）
///
/// 解析 Excel + 写库 + 重建映射全部在工作线程执行，主线程事件循环保持空闲，
/// 避免大表导入期间界面卡顿。工作线程内使用独立 SQLite 连接写库，
/// 不触碰主线程的 project_conn 连接。
class ExcelImportWorker : public QObject
{
    Q_OBJECT
public:
    /// @param projectDir 工程目录（project.db 所在目录）
    /// @param projectId  当前工程 ID
    /// @param filePath   已复制到工程目录的主站点表路径
    /// @param yxOffset   遥信点号偏移量
    /// @param ycOffset   遥测点号偏移量
    /// @param ykOffset   遥控点号偏移量
    ExcelImportWorker(const QString &projectDir, int projectId, const QString &filePath,
                     int yxOffset = 0, int ycOffset = 0, int ykOffset = 0);
    /// 复用导入前预览的解析结果，避免再次读取同一份 Excel 工作簿。
    ExcelImportWorker(const QString &projectDir, int projectId, const QString &filePath,
                     int yxOffset, int ycOffset, int ykOffset,
                     std::shared_ptr<const XlsxPointTable> parsedPointTable,
                     const ProjectFileRegistration &fileRegistration = {});
    ExcelImportWorker(const QString &projectDir, int projectId, const QString &filePath,
                      int yxOffset, int ycOffset, int ykOffset,
                      const ProjectFileRegistration &fileRegistration);

signals:
    /// 阶段文本（用于更新进度框标签）
    void progressText(const QString &text);
    /// 导入结束（ok 为 true 表示解析+写库成功；saved 为写入的点数）
    void finished(bool ok, const QString &error, int saved);

public slots:
    void process();

private:
    /// 打开独立 SQLite 连接（按实例唯一连接名，避免与主线程连接冲突）
    bool openConnection(QSqlDatabase &db, QString *error) const;
    /// 关闭并移除本实例的连接
    void closeConnection();

    QString m_projectDir;
    int m_projectId;
    QString m_filePath;
    QString m_connName;
    int m_yxOffset = 0;
    int m_ycOffset = 0;
    int m_ykOffset = 0;
    std::shared_ptr<const XlsxPointTable> m_parsedPointTable;
    ProjectFileRegistration m_fileRegistration;
};
