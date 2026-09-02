#pragma once

#include <QString>

/// 文件登记的暂存生命周期：解析/写库失败时撤销新版本，恢复旧 current。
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
    void commit();
    void rollback();

private:
    int m_fileType = 0;
    int m_previousId = 0;
    QString m_filePath;
    bool m_pending = false;
};
