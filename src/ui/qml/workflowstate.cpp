#include "workflowstate.h"

WorkflowState::WorkflowState(QObject *parent) : QObject(parent), m_logs(new LogPageState(this)), m_logExport(new LogExportState(this)), m_documentation(new DocumentationState(this))
{
    m_logs->setActive(false);
    for (int page = 0; page < pages().size(); ++page)
        m_navigation.append(QVariantMap{{"available", page == 0}, {"complete", false},
            {"reason", page == 0 ? QString() : QStringLiteral("请先打开工程。")}});
}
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
    if (!canEnter(page) || page == m_currentPage)
        return;
    m_currentPage = page;
    cancelServiceStartup();
    emit currentPageChanged();
}
void WorkflowState::beginServiceStartup()
{
    m_serviceStartupPending = m_currentPage == 2;
}
void WorkflowState::cancelServiceStartup()
{
    m_serviceStartupPending = false;
}
void WorkflowState::completeServiceStartup()
{
    if (!m_serviceStartupPending || m_currentPage != 2) return;
    // Consume before navigating or reporting a blocked destination; later updates cannot retry it.
    cancelServiceStartup();
    if (!canEnter(3)) {
        emit simulationNavigationBlocked(blockedReason(3));
        return;
    }
    setCurrentPage(3);
    emit simulationNavigationCompleted();
}
bool WorkflowState::canEnter(int page) const
{
    return page >= 0 && page < m_navigation.size()
        && m_navigation.at(page).toMap().value("available").toBool();
}
QString WorkflowState::blockedReason(int page) const
{
    return page >= 0 && page < m_navigation.size()
        ? m_navigation.at(page).toMap().value("reason").toString() : QStringLiteral("无效步骤。");
}
void WorkflowState::setNavigation(const QVariantList &navigation)
{
    if (navigation.size() != pages().size() || navigation == m_navigation
        || !navigation.first().toMap().value("available").toBool()) return;
    m_navigation = navigation;
    // Data replacement may invalidate the open workspace; keep a reachable import entry.
    if (!canEnter(m_currentPage)) setCurrentPage(0);
    emit navigationChanged();
}
QString WorkflowState::navigationHint() const
{
    QStringList hints;
    const auto titles = pages();
    for (int page = 1; page < titles.size(); ++page)
        if (!canEnter(page)) hints.append(titles.at(page) + QStringLiteral("：") + blockedReason(page));
    return hints.join(QStringLiteral("　"));
}
void WorkflowState::setTheme(int theme)
{
    if (theme < 0 || theme > 2 || theme == m_theme)
        return;
    m_theme = theme;
    emit themeChanged();
}
