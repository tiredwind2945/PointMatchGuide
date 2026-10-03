#pragma once
#include "store/pointdata/filecontentreader.h"
#include <QAbstractListModel>
#include <QFutureWatcher>
#include <QUrl>
#include <functional>
#include "report/tablereportwriter.h"
class ImportPageState;

class FileContentModel final : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)
public:
    explicit FileContentModel(QObject *parent = nullptr) : QAbstractListModel(parent) {}
    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    void replace(QVector<FileContentRow> rows);
    void filter(const QString &keyword, const QString &type, const QString &ied);
    QVector<QStringList> visibleRows() const;
signals:
    void countChanged();
private:
    QVector<FileContentRow> m_rows;
    QList<int> m_visible;
};
class FileContentState final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QObject *model READ model CONSTANT)
    Q_PROPERTY(bool loading READ loading NOTIFY changed)
    Q_PROPERTY(bool exporting READ exporting NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool canExport READ canExport NOTIFY exportAvailabilityChanged)
    Q_PROPERTY(QString exportMessage READ exportMessage NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(QString expressionStatus READ expressionStatus NOTIFY changed)
    Q_PROPERTY(QVariantList iedMetadata READ iedMetadata NOTIFY changed)
    Q_PROPERTY(QVariantMap currentFile READ currentFile NOTIFY changed)
    Q_PROPERTY(QStringList headers READ headers NOTIFY changed)
    Q_PROPERTY(QStringList types READ types NOTIFY changed)
    Q_PROPERTY(QStringList ieds READ ieds NOTIFY changed)
    Q_PROPERTY(int total READ total NOTIFY changed)
public:
    using Reader = std::function<FileContentSnapshot(const QString &, int)>;
    using Writer = std::function<QString(const TableReport &, const QString &)>;
    explicit FileContentState(ImportPageState *imports, Reader reader = {}, Writer writer = {});
    ~FileContentState() override;
    QObject *model() { return &m_model; }
    bool loading() const { return m_loading; }
    bool exporting() const { return m_exporting; }
    bool busy() const { return loading() || exporting(); }
    bool canExport() const;
    QString exportMessage() const { return m_exportMessage; }
    QString error() const { return m_snapshot.error; }
    QString expressionStatus() const { return m_snapshot.expressionStatus; }
    QVariantList iedMetadata() const;
    QVariantMap currentFile() const { return m_snapshot.file; }
    QStringList headers() const { return m_snapshot.headers; }
    QStringList types() const { return QStringList{"全部类型"} + m_snapshot.types; }
    QStringList ieds() const { return QStringList{"全部 IED"} + m_snapshot.ieds; }
    int total() const { return m_total; }
    Q_INVOKABLE void openFile(int fileType);
    Q_INVOKABLE void clear();
    Q_INVOKABLE void filter(const QString &keyword, int typeIndex, int iedIndex);
    Q_INVOKABLE void exportReport(const QUrl &destination);
signals:
    void changed();
    void exportAvailabilityChanged();
private:
    void startRead();
    ImportPageState *m_imports;
    FileContentModel m_model;
    FileContentSnapshot m_snapshot;
    QFutureWatcher<FileContentSnapshot> m_watcher;
    QFutureWatcher<QString> m_writer;
    Reader m_reader;
    Writer m_write;
    QString m_directory;
    int m_fileType = 0;
    int m_total = 0;
    quint64 m_generation = 0;
    quint64 m_readGeneration = 0;
    bool m_active = false;
    bool m_loading = false;
    bool m_exporting = false;
    quint64 m_exportGeneration = 0;
    QString m_exportMessage;
    QString m_keyword, m_typeFilter, m_iedFilter;
    int m_typeIndex = 0, m_iedIndex = 0;
};
