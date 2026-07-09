#pragma once

#include <QString>
#include <QStringList>
#include <QJsonArray>

/**
 * @brief 软件配置目录管理
 *
 * 路径：
 *   Windows: %APPDATA%/PointMatchTool/
 *   Linux:   ~/.config/PointMatchTool/
 *
 * 保存内容（与工程数据完全分离）：
 *   - config.ini
 *   - recent_projects.json
 *   - theme.json
 *   - 用户设置
 */
class AppConfig
{
public:
    static AppConfig& instance();

    /// 确保配置目录存在，返回是否成功
    bool init();

    /// 配置文件目录绝对路径（末尾带 '/'）
    QString configDir() const { return m_configDir; }

    /// 默认工程存储目录（configDir/projects/）
    QString defaultProjectsDir() const;

    // ---- 最近工程 ----
    QStringList recentProjects() const { return m_recentProjects; }
    void pushRecentProject(const QString &projectDir);
    void clearRecentProjects();

    // ---- config.ini 快捷读写 ----
    QString value(const QString &key, const QString &defaultValue = {}) const;
    void setValue(const QString &key, const QString &value);

private:
    AppConfig() = default;
    ~AppConfig() = default;
    AppConfig(const AppConfig&) = delete;
    AppConfig& operator=(const AppConfig&) = delete;

    void loadRecentProjects();
    void saveRecentProjects();

    QString m_configDir;
    QStringList m_recentProjects;
};
