#pragma once

#include <QString>

struct CimeImportResult
{
    bool committed = false;
    int saved = 0;
    QString error;
};

/// 无界面、无活动工程单例的完整导入用例；在工作线程同步执行。
class CimeImportTask
{
public:
    static CimeImportResult run(const QString &projectDirectory, const QString &sourceFile);
};
