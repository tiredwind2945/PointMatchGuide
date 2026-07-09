#pragma once

#include <QString>
#include <QVector>
#include <QVariant>
#include <QSqlDatabase>

struct UserInfo {
    int id = 0;
    QString username;
    QString password;  // 明文存储，demo 用途
    QString role;
};

// 工程表结构（对应 project 表）
struct ProjectInfo {
    int id = 0;
    QString name;           // 工程名称
    QString stationName;    // 变电站名称
    QString voltageLevel;   // 电压等级
    QString description;    // 工程描述
    QString version;        // 工程版本
    QString createTime;     // 创建时间
};

// 通信配置结构（对应 communication_config 表）
struct CommConfig {
    int projectId = 0;

    // A网口（模拟调度主站 IEC104）
    QString masterLocalIp;
    int     masterLocalPort = 0;
    QString masterRemoteIp;
    int     masterRemotePort = 0;

    // B网口（模拟保护测控 61850）
    QString deviceLocalIp;
    int     deviceLocalPort = 0;
    QString deviceRemoteIp;
    int     deviceRemotePort = 0;

    // C网口（监控后台）
    QString monitorIp;
};

class DBManager
{
public:
    static DBManager& instance();

    bool init(const QString &dbPath);
    void close();

    bool login(const QString &username, const QString &password, UserInfo *out = nullptr);
    bool addUser(const QString &username, const QString &password, const QString &role);
    bool deleteUser(int userId);
    QVector<UserInfo> getAllUsers();

    void setCurrentUser(int userId) { m_currentUserId = userId; }
    int  currentUserId() const { return m_currentUserId; }

    // ---- project / communication_config 表操作 ----
    int  saveProject(const ProjectInfo &proj);              // INSERT OR UPDATE，返回 project_id
    bool saveCommConfig(const CommConfig &cfg);             // INSERT OR REPLACE
    ProjectInfo loadProject(int id);                        // 按 ID 查询
    ProjectInfo loadProjectByStation(const QString &name);  // 按站名查询
    CommConfig  loadCommConfig(int projectId);
    QVector<ProjectInfo> getAllProjects();                  // 获取全部工程列表
    bool deleteProject(int projectId);                      // 删除工程

    // ---- project_file 表操作 ----
    QString getNextFileVersion(int projectId, int fileType);
    int  saveProjectFile(int projectId, int fileType,
                         const QString &version,
                         const QString &fileName,
                         const QString &filePath,
                         qint64 fileSize = 0,
                         const QString &md5 = QString());
    bool setProjectFileCurrent(int projectId, int fileType,
                               int fileId);
    QVector<QVariantMap> getProjectFiles(int projectId,
                                          int fileType = 0);

    // ---- ied 表操作 ----
    int  saveIED(int projectId, const QString &name,
                 const QString &manufacturer, const QString &description,
                 const QString &accessPoint, const QString &ip);
    bool hasProjectIEDs(int projectId);  // 检查工程是否已有 IED 数据
    void deleteProjectIEDs(int projectId);  // 删除工程的所有 IED/point 数据

    // ---- point 表操作 ----
    bool savePoint(int projectId, int iedId,
                   const QString &name, const QString &description,
                   int pointType, const QString &fc,
                   const QString &ldInst, const QString &lnClass,
                   const QString &lnInst, const QString &doName,
                   const QString &daName, const QString &reference);

    // ---- 查询方法 ----
    /// 加载工程下所有 IED
    QVector<QVariantMap> loadIeds(int projectId);
    /// 加载指定 IED 的所有点
    QVector<QVariantMap> loadPointsByIed(int iedId);
    /// 加载工程下所有点
    QVector<QVariantMap> loadPointsByProject(int projectId);

    // ---- 点表更新方法 ----
    /// 按 reference 更新 Point 的 ioa（RCD 点号）
    bool updatePointIoa(int projectId, const QString &reference, int ioa);
    /// 按 reference 更新 Point 的 master_name（主站点号/名称）
    bool updatePointMasterName(int projectId, const QString &reference,
                               const QString &masterName);

    DBManager() = default;
    explicit DBManager(const QString &dbPath) { init(dbPath); }
    ~DBManager();
    DBManager(const DBManager&) = delete;
    DBManager& operator=(const DBManager&) = delete;

private:
    void createTables();
    void seedSampleUsers();

    QSqlDatabase m_db;
    bool m_initialized = false;
    int  m_currentUserId = 0;
};
