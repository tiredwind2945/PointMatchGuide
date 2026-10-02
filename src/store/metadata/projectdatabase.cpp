#include "projectdatabase.h"
#include <QDir>
#include <QFileInfo>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>
#include <QUrl>
ProjectDatabase::ProjectDatabase(const QString& directory, bool readOnly)
    : m_name("qml-mode-" + QUuid::createUuid().toString())
{
    const auto path = QDir(directory).filePath("project.db");
    if (!QFileInfo(path).isFile())
    {
        m_error = QStringLiteral("工程数据库不存在。");
        return;
    }
    m_database = QSqlDatabase::addDatabase("QSQLITE", m_name);
    auto url = QUrl::fromLocalFile(path);
    url.setQuery(readOnly ? "mode=ro" : "mode=rw");
    m_database.setDatabaseName(url.toString(QUrl::FullyEncoded));
    m_database.setConnectOptions("QSQLITE_OPEN_URI;QSQLITE_BUSY_TIMEOUT=1000");
    if (!m_database.open())
        m_error = m_database.lastError().text();
    else
    {
        QSqlQuery query(m_database);
        if (!query.exec("PRAGMA foreign_keys=ON"))
            m_error = query.lastError().text();
    }
}
ProjectDatabase::~ProjectDatabase()
{
    if (!m_database.isValid())
        return;
    m_database.close();
    m_database = { };
    QSqlDatabase::removeDatabase(m_name);
}
