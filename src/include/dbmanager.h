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

struct ImportedFiles {
    QString substationName;
    QString scdPath;
    QString cimePath;
    QString excelPath;
    QString rcdPath;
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

    bool saveImportedFiles(const ImportedFiles &files);
    ImportedFiles loadImportedFiles(const QString &substationName);

private:
    DBManager() = default;
    ~DBManager();
    DBManager(const DBManager&) = delete;
    DBManager& operator=(const DBManager&) = delete;

    void createTables();
    void seedSampleUsers();

    QSqlDatabase m_db;
    bool m_initialized = false;
};
