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

    /// 校验一库一工程约束；空的新建库合法，多于一条工程记录时失败。
    bool validateSingleProject(QString *error = nullptr) const;

    /// 确保唯一工程记录存在，返回工程 ID（不存在则插入，多于一条时失败）
    int ensureProject(const QString &name, const QString &desc = QString(),
                      const QString &mode = QString());

    /// 读取工程默认对点模式；无记录时返回空字符串。
    QString projectMode() const;

    // ---- 工程文件 ----
    QString getNextFileVersion(int fileType);
    int saveProjectFile(int fileType, const QString &version,
                        const QString &fileName, const QString &filePath,
                        qint64 fileSize = 0, const QString &md5 = QString());
    /// 调用方已开启事务时使用；插入版本与 current 切换均检查结果。
    int saveProjectFileInTransaction(int fileType, const QString &version,
                                     const QString &fileName, const QString &filePath,
                                     qint64 fileSize = 0, const QString &md5 = QString());
    /// 替换型写入：先删除同类型旧记录再插入新记录，避免重复导入时
    /// UNIQUE(file_type, version) 冲突（适用于 SCD 这类固定单版本的导入）
    int replaceProjectFile(int fileType, const QString &version,
                           const QString &fileName, const QString &filePath,
                           qint64 fileSize = 0, const QString &md5 = QString());
    bool setProjectFileCurrent(int fileType, int fileId);
    /// 按 file_type + file_path 删除工程文件记录（用于导入失败时撤销本次登记）
    bool deleteProjectFile(int fileType, const QString &filePath);
    QVector<QVariantMap> getProjectFiles(int fileType = 0, QString *error = nullptr);

    /// Caller owns the staging project and transaction; only internal registered file paths may move.
    bool relocateProjectFiles(const QString &source, const QString &target, QString *error);

    /// 只读打开要求恰好一条工程记录，不补建或修改数据库。
    QVariantMap readProjectMetadata(QString *error = nullptr) const;

    /// 回填 SCD 文件版本信息（Edition/Header 版本/生成工具），按 file_path 定位 SCD 记录
    bool updateProjectFileScdVersion(const QString &filePath,
                                     const QString &edition,
                                     const QString &scdVersion,
                                     const QString &revision,
                                     const QString &toolId);

private:
    int projectRecordCount(QString *error = nullptr) const;

    QSqlDatabase m_db;
};
