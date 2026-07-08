#pragma once

#include <QString>
#include <QVector>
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
    QString voltageLevel;   // 电压等级（SCD 中无此字段，留待手动填写）
    QString manufacturer;   // 厂商（从各 IED 的 manufacturer 合并去重）
    QString description;    // 工程描述（取自 Substation.desc）
    QString scdPath;        // SCD 文件路径
    QString rcdPath;        // RCD 文件路径
    QString cimePath;       // CIME 文件路径
    QString excelPath;      // 主站点表路径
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
    bool updateProjectScdPath(int projectId, const QString &scdPath);
    bool updateProjectRcdPath(int projectId, const QString &rcdPath);
    bool updateProjectCimePath(int projectId, const QString &cimePath);
    bool updateProjectExcelPath(int projectId, const QString &excelPath);
    bool saveCommConfig(const CommConfig &cfg);             // INSERT OR REPLACE
    ProjectInfo loadProject(int id);                        // 按 ID 查询
    ProjectInfo loadProjectByStation(const QString &name);  // 按站名查询
    CommConfig  loadCommConfig(int projectId);
    QVector<ProjectInfo> getAllProjects();                  // 获取全部工程列表
    bool deleteProject(int projectId);                      // 删除工程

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

private:
    DBManager() = default;
    ~DBManager();
    DBManager(const DBManager&) = delete;
    DBManager& operator=(const DBManager&) = delete;

    void createTables();
    void seedSampleUsers();

    QSqlDatabase m_db;
    bool m_initialized = false;
    int  m_currentUserId = 0;
};
