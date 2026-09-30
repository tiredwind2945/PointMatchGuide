#include "store/metadata/configstore.h"
#include "store/metadata/passwordsecurity.h"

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
        "  password_hash TEXT NOT NULL,"
        "  role        TEXT NOT NULL DEFAULT '操作员'"
        "              CHECK(role IN ('管理员','操作员','只读用户')),"
        "  enable      INTEGER NOT NULL DEFAULT 1,"
        "  must_change_password INTEGER NOT NULL DEFAULT 0,"
        "  last_login_time DATETIME,"
        "  created_at  DATETIME DEFAULT CURRENT_TIMESTAMP"
        ")"
    );

    query.exec(
        "CREATE TABLE IF NOT EXISTS security_audit_log ("
        "  id          INTEGER PRIMARY KEY AUTOINCREMENT,"
        "  user_id     INTEGER,"
        "  username    TEXT NOT NULL,"
        "  action      TEXT NOT NULL,"
        "  target      TEXT,"
        "  details     TEXT,"
        "  result      TEXT NOT NULL,"
        "  created_at  DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP"
        ")"
    );
    query.exec("CREATE INDEX IF NOT EXISTS idx_security_audit_created "
               "ON security_audit_log(created_at, id)");
    query.exec("CREATE TRIGGER IF NOT EXISTS security_audit_no_update "
               "BEFORE UPDATE ON security_audit_log "
               "BEGIN SELECT RAISE(ABORT, 'security audit is append-only'); END");
    query.exec("CREATE TRIGGER IF NOT EXISTS security_audit_no_delete "
               "BEFORE DELETE ON security_audit_log "
               "BEGIN SELECT RAISE(ABORT, 'security audit is append-only'); END");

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

void ConfigStore::seedInitialAdministrator()
{
    QSqlQuery check(m_db);
    check.exec("SELECT COUNT(*) FROM users");
    if (check.next() && check.value(0).toInt() > 0)
        return;

    QSqlQuery query(m_db);
    query.prepare("INSERT INTO users (username, password_hash, role, must_change_password) "
                  "VALUES (?, ?, '管理员', 1)");
    query.addBindValue(QStringLiteral("admin"));
    query.addBindValue(PasswordSecurity::hashPassword(QStringLiteral("admin123")));
    if (!query.exec())
        qWarning() << "Seed initial administrator failed:" << query.lastError().text();
}

bool ConfigStore::login(const QString &username, const QString &password, UserInfo *out)
{
    QSqlQuery query(m_db);
    query.prepare("SELECT id, username, password_hash, role, enable, must_change_password "
                  "FROM users WHERE username = ?");
    query.addBindValue(username);

    if (!query.exec() || !query.next() || query.value(4).toInt() == 0
        || !PasswordSecurity::verifyPassword(password, query.value(2).toString()))
        return false;

    const int userId = query.value(0).toInt();
    QSqlQuery update(m_db);
    update.prepare("UPDATE users SET last_login_time=CURRENT_TIMESTAMP WHERE id=?");
    update.addBindValue(userId);
    if (!update.exec())
        qWarning() << "Update last login time failed:" << update.lastError().text();

    if (out) {
        out->id = userId;
        out->username = query.value(1).toString();
        out->role = query.value(3).toString();
        out->enabled = true;
        out->mustChangePassword = query.value(5).toInt() != 0;
    }
    return true;
}

bool ConfigStore::verifyUserPassword(int userId, const QString &password)
{
    QSqlQuery query(m_db);
    query.prepare("SELECT password_hash, enable FROM users WHERE id=?");
    query.addBindValue(userId);
    return query.exec() && query.next() && query.value(1).toInt() != 0
        && PasswordSecurity::verifyPassword(password, query.value(0).toString());
}

bool ConfigStore::changePassword(int userId, const QString &newPassword)
{
    QString error;
    if (!PasswordSecurity::validateNewPassword(newPassword, &error)) {
        qWarning() << "Rejected weak password:" << error;
        return false;
    }
    QSqlQuery query(m_db);
    query.prepare("UPDATE users SET password_hash=?, must_change_password=0 WHERE id=?");
    query.addBindValue(PasswordSecurity::hashPassword(newPassword));
    query.addBindValue(userId);
    return query.exec() && query.numRowsAffected() == 1;
}

bool ConfigStore::addUser(const QString &username, const QString &password, const QString &role)
{
    QString passwordError;
    static const QStringList roles{QStringLiteral("管理员"), QStringLiteral("操作员"),
                                   QStringLiteral("只读用户")};
    if (username.trimmed().isEmpty() || !roles.contains(role)
        || !PasswordSecurity::validateNewPassword(password, &passwordError))
        return false;
    QSqlQuery query(m_db);
    query.prepare("INSERT INTO users (username, password_hash, role) VALUES (?, ?, ?)");
    query.addBindValue(username.trimmed());
    query.addBindValue(PasswordSecurity::hashPassword(password));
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
    query.exec("SELECT id, username, role, enable, must_change_password "
               "FROM users ORDER BY id");

    while (query.next()) {
        UserInfo u;
        u.id = query.value(0).toInt();
        u.username = query.value(1).toString();
        u.role = query.value(2).toString();
        u.enabled = query.value(3).toInt() != 0;
        u.mustChangePassword = query.value(4).toInt() != 0;
        users.append(u);
    }
    return users;
}

bool ConfigStore::appendSecurityAudit(const SecurityAuditEntry &entry)
{
    QSqlQuery query(m_db);
    query.prepare("INSERT INTO security_audit_log "
                  "(user_id, username, action, target, details, result) "
                  "VALUES (?, ?, ?, ?, ?, ?)");
    if (entry.userId > 0)
        query.addBindValue(entry.userId);
    else
        query.addBindValue(QVariant());
    query.addBindValue(entry.username.isEmpty() ? QStringLiteral("未登录") : entry.username);
    query.addBindValue(entry.action);
    query.addBindValue(entry.target);
    query.addBindValue(entry.details);
    query.addBindValue(entry.result);
    return query.exec();
}

QVector<SecurityAuditEntry> ConfigStore::getSecurityAudit(int limit)
{
    QVector<SecurityAuditEntry> entries;
    QSqlQuery query(m_db);
    query.prepare("SELECT id, user_id, username, action, target, details, result, created_at "
                  "FROM security_audit_log ORDER BY id DESC LIMIT ?");
    query.addBindValue(qBound(1, limit, 5000));
    if (!query.exec())
        return entries;
    while (query.next()) {
        SecurityAuditEntry entry;
        entry.id = query.value(0).toInt();
        entry.userId = query.value(1).toInt();
        entry.username = query.value(2).toString();
        entry.action = query.value(3).toString();
        entry.target = query.value(4).toString();
        entry.details = query.value(5).toString();
        entry.result = query.value(6).toString();
        entry.createdAt = query.value(7).toString();
        entries.append(entry);
    }
    return entries;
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


QVector<RecentProject> ConfigStore::getRecentProjects(QString *error)
{
    if (error) error->clear();
    QVector<RecentProject> list;
    QSqlQuery query(m_db);
    // SQLite CURRENT_TIMESTAMP 精度为秒；同一秒内连续打开多个工程时，
    // 使用最新插入的记录 ID 作为稳定的次级排序，确保刚打开的工程排在首位。
    if (!query.exec("SELECT id, name, path, station_name, last_open_time "
                    "FROM recent_projects ORDER BY last_open_time DESC, id DESC")) {
        if (error) *error = query.lastError().text();
        return list;
    }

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
