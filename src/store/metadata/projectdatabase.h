#pragma once
#include <QSqlDatabase>
#include <QString>

/// A task-local connection to an existing project. Never creates or migrates a database.
class ProjectDatabase final
{
public:
    ProjectDatabase(const QString& directory, bool readOnly);
    ~ProjectDatabase();
    ProjectDatabase(const ProjectDatabase&) = delete;
    ProjectDatabase& operator=(const ProjectDatabase&) = delete;
    QSqlDatabase database() const { return m_database; }
    QString error() const { return m_error; }

private:
    QString m_name, m_error;
    QSqlDatabase m_database;
};
