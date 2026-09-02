#pragma once

#include <QString>

/// 主窗口向页面 Controller 暴露的最小工程上下文。
///
/// Controller 依赖此端口读取或更新界面会话状态，不依赖 App 层的 MainWindow 类型。
class ProjectUiContext
{
public:
    virtual ~ProjectUiContext() = default;

    virtual QString projectMode() const = 0;
    virtual QString projectDir() const = 0;
    virtual int projectId() const = 0;
    virtual void setProjectId(int id) = 0;

    virtual QString scdFile() const = 0;
    virtual void setScdFile(const QString &path) = 0;
    virtual QString rcdFile() const = 0;
    virtual void setRcdFile(const QString &path) = 0;
    virtual QString excelFile() const = 0;
    virtual void setExcelFile(const QString &path) = 0;
    virtual QString cimeFile() const = 0;
    virtual void setCimeFile(const QString &path) = 0;
};
