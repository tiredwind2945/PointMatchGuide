#pragma once
#include "projectdata/compare/filedifference.h"
#include "pointmatch/common/models/pointmatchtablemodel.h"
#include "report/tablereportwriter.h"
#include <QFutureWatcher>
#include <QUrl>
class ImportPageState;
struct FileComparisonSnapshot
{
    QVariantList versions, reacceptance, retestTasks;
    FileDifference::RecordMap oldRecords, newRecords;
    QVector<FileDifferenceRow> differences;
    QString error, oldPath, newPath, oldHash, newHash;
    bool compared = false;
};
class FileComparisonState final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList retestTasks READ retestTasks NOTIFY changed)
    Q_PROPERTY(QVariantList reacceptance READ reacceptance NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool exporting READ exporting NOTIFY changed)
    Q_PROPERTY(bool canExport READ canExport NOTIFY changed)
    Q_PROPERTY(QVariantList versions READ versions NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(QAbstractItemModel* table READ table CONSTANT)
    Q_PROPERTY(QString detail READ detail NOTIFY changed)
public:
    explicit FileComparisonState(ImportPageState* imports);
    ~FileComparisonState() override;
    bool busy() const { return m_reading || m_exporting; }
    bool exporting() const { return m_exporting; }
    bool canExport() const;
    QVariantList retestTasks() const {return m_snapshot.retestTasks;}
    QVariantList reacceptance() const {return m_snapshot.reacceptance;}
    QVariantList versions() const { return m_snapshot.versions; }
    QString message() const { return m_message; }
    QString detail() const { return m_detail; }
    QAbstractItemModel* table() { return &m_filter; }
    Q_INVOKABLE void reload();
    Q_INVOKABLE void compare(int type, const QUrl& oldFile, const QUrl& newFile);
    Q_INVOKABLE void comparePaths(int type, const QString& oldPath, const QString& newPath);
    Q_INVOKABLE void filter(const QString& text);
    Q_INVOKABLE void showDetails(int row);
    Q_INVOKABLE void exportReport(const QUrl& destination);
signals:
    void changed();

private:
    void begin(int type, const QString& oldPath, const QString& newPath);
    void clearComparison();
    void populate();
    ImportPageState* m_imports;
    PointMatchTableModel m_model;
    PointMatchTableFilter m_filter;
    FileComparisonSnapshot m_snapshot;
    QFutureWatcher<FileComparisonSnapshot> m_reader;
    QFutureWatcher<QString> m_writer;
    quint64 m_generation = 0, m_readGeneration = 0;
    bool m_reading = false, m_exporting = false;
    QString m_message, m_detail;
};
