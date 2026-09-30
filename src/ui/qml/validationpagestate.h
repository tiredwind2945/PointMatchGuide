#pragma once
#include "projectdata/validate/validationtask.h"
#include "projectdata/validate/validationstate.h"
#include <QFutureWatcher>
#include <QVariantList>

class ImportPageState;
class ValidationPageState final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool running READ running NOTIFY changed)
    Q_PROPERTY(bool canStart READ canStart NOTIFY changed)
    Q_PROPERTY(bool completed READ completed NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QString conclusion READ conclusion NOTIFY changed)
    Q_PROPERTY(QString checkedAt READ checkedAt NOTIFY changed)
    Q_PROPERTY(QVariantMap stats READ stats NOTIFY changed)
    Q_PROPERTY(QVariantList rows READ rows NOTIFY changed)
    Q_PROPERTY(QVariantList fileChecks READ fileChecks NOTIFY changed)
    Q_PROPERTY(QVariantList coherencePoints READ coherenceRows NOTIFY changed)
    Q_PROPERTY(int totalRows READ totalRows NOTIFY changed)
    Q_PROPERTY(int tab READ tab WRITE setTab NOTIFY changed)
    Q_PROPERTY(bool onlyIssues READ onlyIssues WRITE setOnlyIssues NOTIFY changed)
    Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY changed)
public:
    explicit ValidationPageState(ImportPageState *imports);
    ~ValidationPageState() override;
    bool running() const { return m_running; }
    bool canStart() const;
    bool completed() const { return m_batch.completed; }
    QString status() const { return m_status; }
    QString conclusion() const;
    QString checkedAt() const { return m_checkedAt; }
    QVariantMap stats() const;
    QVariantList rows() const;
    int totalRows() const;
    int tab() const { return m_tab; }
    bool onlyIssues() const { return m_onlyIssues; }
    QString search() const { return m_search; }
    void setTab(int tab);
    void setOnlyIssues(bool enabled);
    void setSearch(const QString &text);
    Q_INVOKABLE void start();
    Q_INVOKABLE void locateIssues();
signals:
    void changed();
private:
    void invalidate();
    QVariantList summaryRows() const;
    QVariantList fileChecks() const;
    QVariantList coherenceRows() const;
    ImportPageState *m_imports;
    QFutureWatcher<ValidationBatch> m_watcher;
    ValidationSession m_session;
    ValidationTicket m_ticket;
    ValidationBatch m_batch;
    QString m_status, m_checkedAt, m_search;
    int m_tab = 0;
    bool m_onlyIssues = false;
    bool m_running = false;
};
