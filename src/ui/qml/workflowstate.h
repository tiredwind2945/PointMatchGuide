#pragma once

#include <QObject>
#include <QStringList>
#include <QVariantList>
#include "logpagestate.h"
#include "logexportstate.h"
#include "documentationstate.h"

// QML-facing presentation state. It does not own a project, database or protocol service.
class WorkflowState final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QObject* logExport READ logExport CONSTANT)
    Q_PROPERTY(QObject* logs READ logs CONSTANT)
    Q_PROPERTY(QObject* documentation READ documentation CONSTANT)
    Q_PROPERTY(QStringList pages READ pages CONSTANT)
    Q_PROPERTY(int currentPage READ currentPage WRITE setCurrentPage NOTIFY currentPageChanged)
    Q_PROPERTY(int theme READ theme WRITE setTheme NOTIFY themeChanged)
    Q_PROPERTY(QString currentTitle READ currentTitle NOTIFY currentPageChanged)
    Q_PROPERTY(QVariantList navigation READ navigation WRITE setNavigation NOTIFY navigationChanged)
    Q_PROPERTY(QString navigationHint READ navigationHint NOTIFY navigationChanged)
public:
    explicit WorkflowState(QObject *parent = nullptr);
    LogExportState *logExport() const { return m_logExport; }
    LogPageState *logs() const { return m_logs; }
    DocumentationState *documentation() const { return m_documentation; }
    QStringList pages() const;
    int currentPage() const;
    QString currentTitle() const;
    int theme() const;
    void setCurrentPage(int page);
    void setTheme(int theme);
    QVariantList navigation() const { return m_navigation; }
    QString navigationHint() const;
    void setNavigation(const QVariantList &navigation);
    Q_INVOKABLE bool canEnter(int page) const;
    Q_INVOKABLE QString blockedReason(int page) const;
    Q_INVOKABLE void beginServiceStartup();
    Q_INVOKABLE void cancelServiceStartup();
    Q_INVOKABLE void completeServiceStartup();

signals:
    void currentPageChanged();
    void themeChanged();
    void navigationChanged();
    void simulationNavigationCompleted();
    void simulationNavigationBlocked(const QString &reason);

private:
    LogPageState *m_logs;
    LogExportState *m_logExport;
    DocumentationState *m_documentation;
    int m_currentPage = 0;
    int m_theme = 1;
    QVariantList m_navigation;
    bool m_serviceStartupPending = false;
};
