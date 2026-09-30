#pragma once

#include <QObject>
#include <QStringList>
#include "logpagestate.h"
#include "logexportstate.h"

// QML-facing presentation state. It does not own a project, database or protocol service.
class WorkflowState final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QObject* logExport READ logExport CONSTANT)
    Q_PROPERTY(QObject* logs READ logs CONSTANT)
    Q_PROPERTY(QStringList pages READ pages CONSTANT)
    Q_PROPERTY(int currentPage READ currentPage WRITE setCurrentPage NOTIFY currentPageChanged)
    Q_PROPERTY(int theme READ theme WRITE setTheme NOTIFY themeChanged)
    Q_PROPERTY(QString currentTitle READ currentTitle NOTIFY currentPageChanged)
public:
    explicit WorkflowState(QObject *parent = nullptr);
    LogExportState *logExport() const { return m_logExport; }
    LogPageState *logs() const { return m_logs; }
    QStringList pages() const;
    int currentPage() const;
    QString currentTitle() const;
    int theme() const;
    void setCurrentPage(int page);
    void setTheme(int theme);

signals:
    void currentPageChanged();
    void themeChanged();

private:
    LogPageState *m_logs;
    LogExportState *m_logExport;
    int m_currentPage = 0;
    int m_theme = 0;
};
