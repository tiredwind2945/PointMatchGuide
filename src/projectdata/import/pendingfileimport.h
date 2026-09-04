#pragma once

#include <QString>
#include "projectdata/import/projectmanager.h"

/// 导入文件稳定快照的生命周期：事务成功前不登记 project_file，失败或取消时删除副本。
/// 不持有数据库连接；在工程所属线程中创建、提交和销毁。
class PendingFileImport
{
public:
    PendingFileImport() = default;
    ~PendingFileImport();
    PendingFileImport(const PendingFileImport &) = delete;
    PendingFileImport &operator=(const PendingFileImport &) = delete;

    bool begin(const QString &sourcePath, int fileType);
    QString filePath() const { return m_filePath; }
    const ProjectFileRegistration &registration() const { return m_registration; }
    void commit();
    void rollback();

private:
    QString m_filePath;
    ProjectFileRegistration m_registration;
    bool m_pending = false;
};
