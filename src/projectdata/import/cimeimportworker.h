#pragma once

#include <QObject>
#include <QString>

#include "projectdata/import/projectmanager.h"

class QSqlDatabase;

/// CIME 解析、写库和文件版本登记工作线程。
class CimeImportWorker : public QObject
{
    Q_OBJECT
public:
    CimeImportWorker(const QString &projectDir, int projectId, const QString &filePath,
                     const ProjectFileRegistration &fileRegistration = {});

signals:
    void progressText(const QString &text);
    void progress(int done, int total);
    void finished(bool ok, const QString &error, int saved);

public slots:
    void process();

private:
    bool openConnection(QSqlDatabase &db, QString *error) const;
    void closeConnection();

    QString m_projectDir;
    int m_projectId = 0;
    QString m_filePath;
    ProjectFileRegistration m_fileRegistration;
    QString m_connName;
};
