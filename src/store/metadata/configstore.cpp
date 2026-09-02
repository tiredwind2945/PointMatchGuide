#include "store/metadata/configstore.h"

#include <QSqlQuery>
#include <QSqlError>
#include <QDebug>

void ConfigStore::createTables()
{
    QSqlQuery query(m_db);

    query.exec(
        "CREATE TABLE IF NOT EXISTS users ("
        "  id          INTEGER PRIMARY KEY AUTOINCREMENT,"
        "  username    TEXT NOT NULL UNIQUE,"
        "  password    TEXT NOT NULL,"
        "  role        TEXT NOT NULL DEFAULT 'operator',"
        "  enable      INTEGER NOT NULL DEFAULT 1,"
        "  last_login_time DATETIME,"
        "  created_at  DATETIME DEFAULT CURRENT_TIMESTAMP"
        ")"
    );

    query.exec(
        "CREATE TABLE IF NOT EXISTS recent_projects ("
        "  id              INTEGER PRIMARY KEY AUTOINCREMENT,"
        "  name            TEXT NOT NULL,"
        "  path            TEXT NOT NULL UNIQUE,"
        "  station_name    TEXT,"
        "  last_open_time  DATETIME DEFAULT CURRENT_TIMESTAMP"
        ")"
    );
}

void ConfigStore::seedSampleUsers()
{
    QSqlQuery check(m_db);
    check.exec("SELECT COUNT(*) FROM users");
    if (check.next() && check.value(0).toInt() > 0)
        return;

    QSqlQuery query(m_db);
    query.prepare("INSERT OR IGNORE INTO users (username, password, role) VALUES (?, ?, ?)");

    struct { const char *u, *p, *r; } samples[] = {
        {"admin",    "admin123", "管理员"},
        {"operator", "op123",    "操作员"},
        {"viewer",   "view123",  "只读用户"},
    };

    for (auto &s : samples) {
        query.addBindValue(QString(s.u));
        query.addBindValue(QString(s.p));
        query.addBindValue(QString(s.r));
        if (!query.exec())
            qWarning() << "Seed user failed:" << s.u << query.lastError().text();
    }
    qDebug() << "Sample users seeded";
}

bool ConfigStore::login(const QString &username, const QString &password, UserInfo *out)
{
    QSqlQuery query(m_db);
    query.prepare("SELECT id, username, password, role FROM users WHERE username = ? AND password = ?");
    query.addBindValue(username);
    query.addBindValue(password);

    if (!query.exec() || !query.next())
        return false;

    if (out) {
        out->id = query.value(0).toInt();
        out->username = query.value(1).toString();
        out->password = query.value(2).toString();
        out->role = query.value(3).toString();
    }
    return true;
}


bool ConfigStore::addUser(const QString &username, const QString &password, const QString &role)
{
    QSqlQuery query(m_db);
    query.prepare("INSERT INTO users (username, password, role) VALUES (?, ?, ?)");
    query.addBindValue(username);
    query.addBindValue(password);
    query.addBindValue(role);

    if (!query.exec()) {
        qWarning() << "Add user failed:" << query.lastError().text();
        return false;
    }
    return true;
}

bool ConfigStore::deleteUser(int userId)
{
    QSqlQuery query(m_db);
    query.prepare("DELETE FROM users WHERE id = ?");
    query.addBindValue(userId);

    if (!query.exec()) {
        qWarning() << "Delete user failed:" << query.lastError().text();
        return false;
    }
    return true;
}

QVector<UserInfo> ConfigStore::getAllUsers()
{
    QVector<UserInfo> users;
    QSqlQuery query(m_db);
    query.exec("SELECT id, username, password, role FROM users ORDER BY id");

    while (query.next()) {
        UserInfo u;
        u.id = query.value(0).toInt();
        u.username = query.value(1).toString();
        u.password = query.value(2).toString();
        u.role = query.value(3).toString();
        users.append(u);
    }
    return users;
}

// ====================================================================
// 最近工程
// ====================================================================


int ConfigStore::addRecentProject(const QString &name, const QString &path,
                                 const QString &stationName)
{
    QSqlQuery query(m_db);
    query.prepare(
        "INSERT OR REPLACE INTO recent_projects (name, path, station_name, last_open_time) "
        "VALUES (?, ?, ?, CURRENT_TIMESTAMP)"
    );
    query.addBindValue(name);
    query.addBindValue(path);
    query.addBindValue(stationName);

    if (!query.exec()) {
        qWarning() << "Add recent project failed:" << query.lastError().text();
        return -1;
    }
    return query.lastInsertId().toInt();
}


QVector<RecentProject> ConfigStore::getRecentProjects()
{
    QVector<RecentProject> list;
    QSqlQuery query(m_db);
    // SQLite CURRENT_TIMESTAMP 精度为秒；同一秒内连续打开多个工程时，
    // 使用最新插入的记录 ID 作为稳定的次级排序，确保刚打开的工程排在首位。
    query.exec("SELECT id, name, path, station_name, last_open_time "
               "FROM recent_projects ORDER BY last_open_time DESC, id DESC");

    while (query.next()) {
        RecentProject r;
        r.id = query.value(0).toInt();
        r.name = query.value(1).toString();
        r.path = query.value(2).toString();
        r.stationName = query.value(3).toString();
        r.lastOpenTime = query.value(4).toString();
        list.append(r);
    }
    return list;
}


bool ConfigStore::removeRecentProject(const QString &path)
{
    QSqlQuery query(m_db);
    query.prepare("DELETE FROM recent_projects WHERE path = ?");
    query.addBindValue(path);
    return query.exec();
}

bool ConfigStore::updateRecentProject(const QString &path, const QString &name,
                                      const QString &stationName)
{
    QSqlQuery query(m_db);
    query.prepare("UPDATE recent_projects SET name = ?, station_name = ? WHERE path = ?");
    query.addBindValue(name);
    query.addBindValue(stationName);
    query.addBindValue(path);
    return query.exec();
}

// ====================================================================
// 工程库（project.db）
// ====================================================================
