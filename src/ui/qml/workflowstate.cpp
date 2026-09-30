#include "workflowstate.h"

WorkflowState::WorkflowState(QObject *parent) : QObject(parent), m_logs(new LogPageState(this)), m_logExport(new LogExportState(this)) {}
QStringList WorkflowState::pages() const
{
    return {QStringLiteral("数据导入"), QStringLiteral("静态校验"),
            QStringLiteral("通道建立"), QStringLiteral("数据模拟"), QStringLiteral("查看报告")};
}
int WorkflowState::currentPage() const { return m_currentPage; }
QString WorkflowState::currentTitle() const { return pages().at(m_currentPage); }
int WorkflowState::theme() const { return m_theme; }
void WorkflowState::setCurrentPage(int page)
{
    if (page < 0 || page >= pages().size() || page == m_currentPage)
        return;
    m_currentPage = page;
    emit currentPageChanged();
}
void WorkflowState::setTheme(int theme)
{
    if (theme < 0 || theme > 2 || theme == m_theme)
        return;
    m_theme = theme;
    emit themeChanged();
}
