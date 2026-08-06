#pragma once

#include <QSqlDatabase>
#include <QString>
#include <QVector>
#include <QVariantMap>

/// 工程库存储（project.db）：工程元数据与工程文件
///
/// 负责 project / project_file 两张表以及工程库连接的打开/关闭。
class ProjectStore
{
public:
    ProjectStore() = default;

    void setDatabase(const QSqlDatabase &db) { m_db = db; }

    /// 创建 project / project_file 表（含外键开关）
    void createTables();

    /// 确保工程记录存在，返回工程 ID（不存在则插入）
    int ensureProject(const QString &name, const QString &desc = QString());

    // ---- 工程文件 ----
    QString getNextFileVersion(int fileType);
    int saveProjectFile(int fileType, const QString &version,
                        const QString &fileName, const QString &filePath,
                        qint64 fileSize = 0, const QString &md5 = QString());
    bool setProjectFileCurrent(int fileType, int fileId);
    QVector<QVariantMap> getProjectFiles(int fileType = 0);

private:
    QSqlDatabase m_db;
};
