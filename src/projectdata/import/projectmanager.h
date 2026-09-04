#pragma once

#include <QString>
#include <QStringList>
#include <QDir>

/// 已复制到工程目录、但尚未写入 project_file 的稳定文件快照。
/// project_file 登记必须与对应业务数据在同一数据库事务中完成。
struct ProjectFileRegistration
{
    int fileType = 0;
    QString version;
    QString fileName;
    QString filePath;
    qint64 fileSize = 0;
    QString md5;
    bool needsRegistration = false;

    bool isValid() const { return fileType > 0 && !filePath.isEmpty(); }
};

/**
 * @brief 工程目录与文件管理器
 *
 * 管理工程目录结构，提供文件导入复制、MD5、版本管理等工具方法。
 * 数据库操作使用 DBManager::instance() 单例。
 *
 * 目录结构：
 *   <projectDir>/
 *     project.db
 *     files/scd/N/
 *     files/rcd/N/
 *     files/cime/N/
 *     files/point/N/
 *     files/alarm/
 *     report/
 *     export/
 *     logs/
 *     temp/
 */
class ProjectManager
{
public:
    static ProjectManager& instance();

    /// 设置当前工程目录
    void setProjectDir(const QString &dir) { m_projectDir = dir; }

    /// 当前工程根目录
    QString projectDir() const { return m_projectDir; }

    /// 工程名称（目录名）
    QString projectName() const;

    /// 是否有打开的工程
    bool hasProject() const { return !m_projectDir.isEmpty(); }

    // ---- 目录工具 ----

    /// 获取子目录绝对路径（如 getSubDir("files/scd")）
    QString getSubDir(const QString &subPath) const;

    /// 确保子目录存在，返回绝对路径
    QString ensureSubDir(const QString &subPath);

    /// 创建新工程目录结构（不创建 project.db）
    /// @return 根目录绝对路径，失败返回空字符串
    QString createProjectDirs(const QString &parentDir, const QString &projectName);

    // ---- 导入文件管理 ----

    /// 导入文件到工程目录：复制 + MD5 + 写入 project_file 表
    /// @param srcPath    源文件路径
    /// @param fileType   文件类型枚举
    /// @param outDestPath 可选输出参数，返回复制后的文件绝对路径
    /// @return project_file 记录的 id，失败返回 -1
    int importFile(const QString &srcPath, int fileType,
                   QString *outDestPath = nullptr);

    /// 先复制出稳定快照但不登记数据库；调用方在业务事务成功前负责清理。
    bool stageFile(const QString &srcPath, int fileType,
                   ProjectFileRegistration *registration);
    /// 删除尚未提交的稳定快照，并尽量清理空版本目录。
    static bool discardStagedFile(const ProjectFileRegistration &registration);

    /// 获取导入文件在工程中的目标路径（不实际复制）
    QString getDestPath(const QString &srcPath, int fileType) const;

    // ---- 文件类型常量 ----
    enum FileType {
        FT_SCD   = 1,
        FT_RCD   = 2,
        FT_CIME  = 3,
        FT_POINT = 4,
        FT_ALARM = 5,
    };

    static QString fileTypeName(int fileType);

private:
    ProjectManager() = default;
    ~ProjectManager() = default;
    ProjectManager(const ProjectManager&) = delete;
    ProjectManager& operator=(const ProjectManager&) = delete;

    /// 计算文件 MD5
    static QString calculateMd5(const QString &filePath);

    QString m_projectDir;
};
