#pragma once
#include "logging/logarchive.h"
#include <QObject>
#include <QFutureWatcher>
#include <QSet>
#include <QUrl>
#include <QVariantList>

// Owns one frozen file selection; asynchronous work only captures value snapshots.
class LogExportState final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QVariantList files READ files NOTIFY changed)
    Q_PROPERTY(int selectedCount READ selectedCount NOTIFY changed)
    Q_PROPERTY(qint64 selectedBytes READ selectedBytes NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(QString scope READ scope NOTIFY changed)
public:
    explicit LogExportState(QObject *parent = nullptr, const QString &globalRoot = {});
    ~LogExportState() override;
    bool busy() const { return m_busy; }
    QVariantList files() const;
    int selectedCount() const { return m_selected.size(); }
    qint64 selectedBytes() const;
    QString message() const { return m_message; }
    QString scope() const { return m_scope; }
    Q_INVOKABLE void refresh(const QString &projectDirectory, const QString &from, const QString &to);
    Q_INVOKABLE void invalidate();
    Q_INVOKABLE void select(int index, bool selected);
    Q_INVOKABLE void toggleAll();
    Q_INVOKABLE void save(const QUrl &destination);
signals:
    void changed();
private:
    QString m_globalRoot, m_message, m_scope, m_destination;
    QVector<LogArchive::File> m_files;
    QSet<int> m_selected;
    QFutureWatcher<QVector<LogArchive::File>> m_listing;
    QFutureWatcher<QString> m_saving;
    bool m_busy = false;
};
