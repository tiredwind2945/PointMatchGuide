#pragma once
#include "store/pointdata/filecontentreader.h"
#include <QAbstractListModel>
#include <QFutureWatcher>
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
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(QStringList headers READ headers NOTIFY changed)
    Q_PROPERTY(QStringList types READ types NOTIFY changed)
    Q_PROPERTY(QStringList ieds READ ieds NOTIFY changed)
    Q_PROPERTY(int total READ total NOTIFY changed)
public:
    explicit FileContentState(ImportPageState *imports);
    ~FileContentState() override;
    QObject *model() { return &m_model; }
    bool loading() const { return m_loading; }
    QString error() const { return m_snapshot.error; }
    QStringList headers() const { return m_snapshot.headers; }
    QStringList types() const { return QStringList{"全部类型"} + m_snapshot.types; }
    QStringList ieds() const { return QStringList{"全部 IED"} + m_snapshot.ieds; }
    int total() const { return m_total; }
    Q_INVOKABLE void openFile(int fileType);
    Q_INVOKABLE void clear();
    Q_INVOKABLE void filter(const QString &keyword, int typeIndex, int iedIndex);
signals:
    void changed();
private:
    void startRead();
    ImportPageState *m_imports;
    FileContentModel m_model;
    FileContentSnapshot m_snapshot;
    QFutureWatcher<FileContentSnapshot> m_watcher;
    QString m_directory;
    int m_fileType = 0;
    int m_total = 0;
    quint64 m_generation = 0;
    quint64 m_readGeneration = 0;
    bool m_active = false;
    bool m_loading = false;
};
