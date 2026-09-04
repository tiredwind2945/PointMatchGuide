#pragma once

#include <QObject>
#include <QString>
#include <QVector>

#include "integration/powercomm/dataparsers.h"
#include "projectdata/import/projectmanager.h"

class QSqlDatabase;

/// SCD 解析结果写库工作线程（参照 ExcelImportWorker 模式）
///
/// 将用户在 IED 选择界面选中的 IED 及其点位写入数据库，并在写库后重建
/// RCD→SCD→主站映射。全部在工作线程执行，主线程只负责 IED 选择弹窗
/// 与界面刷新，避免大 SCD 写库期间界面卡顿。
/// 工作线程内使用独立 SQLite 连接写库，不触碰主线程的 project_conn 连接。
class ScdWriteWorker : public QObject
{
    Q_OBJECT
public:
    /// @param projectDir 工程目录（project.db 所在目录）
    /// @param projectId  当前工程 ID
    /// @param ieds       用户选中的 IED 完整数据（含点位）
    ScdWriteWorker(const QString &projectDir, int projectId, const QVector<IEDInfo> &ieds,
                   const ProjectFileRegistration &fileRegistration = {},
                   const QString &edition = {}, const QString &headerVersion = {},
                   const QString &headerRevision = {}, const QString &toolId = {});

signals:
    /// 阶段文本（用于更新进度框标签）
    void progressText(const QString &text);
    /// 进度（done/total；total<=0 表示不定长阶段）
    void progress(int done, int total);
    /// 写库结束（ok 为 true 表示写库成功；saved 为写入的 IED 数）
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
    QVector<IEDInfo> m_ieds;
    ProjectFileRegistration m_fileRegistration;
    QString m_edition;
    QString m_headerVersion;
    QString m_headerRevision;
    QString m_toolId;
    QString m_connName;
};
