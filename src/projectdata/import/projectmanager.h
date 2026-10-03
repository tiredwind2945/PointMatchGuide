#pragma once

#include <QString>

/// 已复制到工程目录、但尚未写入 project_file 的稳定文件快照。
/// project_file 登记必须与对应业务数据在同一数据库事务中完成。
struct ProjectFileRegistration
{
    int fileType = 0;
    QString version;
    QString fileName;
    QString filePath;
    qint64 fileSize = 0;
    QString md5;
    bool needsRegistration = false;

    bool isValid() const { return fileType > 0 && !filePath.isEmpty(); }
};

/// 工程文件的稳定类型编号，与 project_file.file_type 保持一致。
class ProjectManager
{
public:
    enum FileType {
        FT_SCD   = 1,
        FT_RCD   = 2,
        FT_CIME  = 3,
        FT_POINT = 4,
        FT_ALARM = 5,
    };

};
