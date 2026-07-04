#include "dbmanager.h"

#include <QSqlQuery>
#include <QSqlError>
#include <QDebug>
#include <QDir>
#include <QCoreApplication>

DBManager& DBManager::instance()
{
    static DBManager inst;
    return inst;
}

DBManager::~DBManager()
{
    close();
}

bool DBManager::init(const QString &dbPath)
{
    if (m_initialized)
        return true;

    m_db = QSqlDatabase::addDatabase("QSQLITE");
    m_db.setDatabaseName(dbPath);

    if (!m_db.open()) {
        qCritical() << "Failed to open database:" << m_db.lastError().text();
        return false;
    }

    qDebug() << "Database opened:" << dbPath;
    createTables();
    seedSampleUsers();
    m_initialized = true;
    return true;
}

void DBManager::close()
{
    if (m_db.isOpen()) {
        m_db.close();
        m_initialized = false;
    }
}

void DBManager::createTables()
{
    QSqlQuery query(m_db);
    const QString sql = R"(
        CREATE TABLE IF NOT EXISTS users (
            id          INTEGER PRIMARY KEY AUTOINCREMENT,
            username    TEXT NOT NULL UNIQUE,
            password    TEXT NOT NULL,
            role        TEXT NOT NULL DEFAULT 'operator',
            created_at  DATETIME DEFAULT CURRENT_TIMESTAMP
        )
    )";
    if (!query.exec(sql)) {
        qCritical() << "Create table failed:" << query.lastError().text();
    }
}

void DBManager::seedSampleUsers()
{
    QSqlQuery check(m_db);
    check.exec("SELECT COUNT(*) FROM users");
    if (check.next() && check.value(0).toInt() > 0)
        return; // 已有用户，不重复插入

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

bool DBManager::login(const QString &username, const QString &password, UserInfo *out)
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

bool DBManager::addUser(const QString &username, const QString &password, const QString &role)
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

bool DBManager::deleteUser(int userId)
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

QVector<UserInfo> DBManager::getAllUsers()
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
