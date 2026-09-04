#pragma once

#include <QObject>
#include <QString>
#include <memory>

#include "projectdata/import/rcdpointtablepreview.h"
#include "projectdata/import/projectmanager.h"

class QSqlDatabase;

/// RCD 点表导入工作线程（参照 ExcelImportWorker 模式）
///
/// 解析 RCD + 写库 + 重建映射全部在工作线程执行，主线程事件循环保持空闲，
/// 避免大 RCD 文件导入期间界面卡顿。工作线程内使用独立 SQLite 连接写库，
/// 不触碰主线程的 project_conn 连接。
class RcdImportWorker : public QObject
{
    Q_OBJECT
public:
    /// @param projectDir 工程目录（project.db 所在目录）
    /// @param projectId  当前工程 ID
    /// @param filePath   工程目录中的稳定 RCD 快照
    RcdImportWorker(const QString &projectDir, int projectId, const QString &filePath,
                    int yxOffset = 0, int ycOffset = 0,
                    int ykOffset = 0, int ytOffset = 0,
                    const ProjectFileRegistration &fileRegistration = {});
    /// 复用稳定快照的导入前预览结果。
    RcdImportWorker(const QString &projectDir, int projectId, const QString &filePath,
                    int yxOffset, int ycOffset, int ykOffset, int ytOffset,
                    std::shared_ptr<const RcdPointTableData> parsedPointTable,
                    const ProjectFileRegistration &fileRegistration = {});

signals:
    /// 阶段文本（用于更新进度框标签）
    void progressText(const QString &text);
    /// 进度（done/total；total<=0 表示不定长阶段）
    void progress(int done, int total);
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
    int m_ytOffset = 0;
    std::shared_ptr<const RcdPointTableData> m_parsedPointTable;
    ProjectFileRegistration m_fileRegistration;
};
