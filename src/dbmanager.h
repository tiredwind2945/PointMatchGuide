#pragma once

#include <QString>
#include <QVector>
#include <QVariant>
#include <QSqlDatabase>

struct UserInfo {
    int id = 0;
    QString username;
    QString password;
    QString role;
};

struct RecentProject {
    int id = 0;
    QString name;
    QString path;
    QString stationName;
    QString lastOpenTime;
};


struct CommConfig {
    QString masterLocalIp;
    int     masterLocalPort = 0;
    QString masterRemoteIp;
    int     masterRemotePort = 0;
    QString deviceLocalIp;
    int     deviceLocalPort = 0;
    QString deviceRemoteIp;
    int     deviceRemotePort = 0;
    QString monitorIp;
};

class DBManager
{
public:
    static DBManager& instance();

    bool initConfig(const QString &dbPath);
    void closeConfig();

    bool login(const QString &username, const QString &password, UserInfo *out = nullptr);
    bool addUser(const QString &username, const QString &password, const QString &role);
    bool deleteUser(int userId);
    QVector<UserInfo> getAllUsers();
    void setCurrentUser(int userId) { m_currentUserId = userId; }
    int  currentUserId() const { return m_currentUserId; }

    int  addRecentProject(const QString &name, const QString &path,
                          const QString &stationName = QString());
    QVector<RecentProject> getRecentProjects();
    bool removeRecentProject(const QString &path);

    bool openProject(const QString &projectDir);
    void closeProject();
    bool isProjectOpen() const { return m_projectOpen; }
    QString currentProjectDir() const { return m_projectDir; }

    bool saveCommConfig(const CommConfig &cfg);
    CommConfig loadCommConfig();

    QString getNextFileVersion(int fileType);
    int  saveProjectFile(int fileType, const QString &version,
                         const QString &fileName, const QString &filePath,
                         qint64 fileSize = 0, const QString &md5 = QString());
    bool setProjectFileCurrent(int fileType, int fileId);
    QVector<QVariantMap> getProjectFiles(int fileType = 0);

    int  saveIED(const QString &name, const QString &manufacturer,
                 const QString &description, const QString &accessPoint,
                 const QString &ip);
    bool hasIEDs();
    void deleteAllIEDs();

    bool savePoint(int iedId, const QString &name, const QString &description,
                   int pointType, const QString &fc,
                   const QString &ldInst, const QString &lnClass,
                   const QString &lnInst, const QString &doName,
                   const QString &daName, const QString &reference,
                   const QString &iedName = QString());

    QVector<QVariantMap> loadIeds();
    QVector<QVariantMap> loadPointsByIed(int iedId);
    QVector<QVariantMap> loadAllPoints();

    bool updatePointIoa(const QString &reference, int ioa,
                         const QString &rcdName = QString());
    bool updatePointIoaByPrefix(const QString &refPrefix, int ioa);
    bool updatePointMasterInfo(const QString &reference, int masterPointNo,
                                const QString &masterPointName);
    bool updatePointMasterInfoByIoa(int ioa, int masterPointNo,
                                     const QString &masterPointName);
    bool upsertMasterPoint(int masterPointNo, const QString &masterPointName);

private:
    DBManager() = default;
    ~DBManager();
    DBManager(const DBManager&) = delete;
    DBManager& operator=(const DBManager&) = delete;

    void createConfigTables();
    void createProjectTables();
    void seedSampleUsers();

    QSqlDatabase m_configDb;
    QSqlDatabase m_projectDb;
    QString m_configDbPath;
    QString m_projectDir;
    bool m_configOpen = false;
    bool m_projectOpen = false;
    int  m_currentUserId = 0;
};
