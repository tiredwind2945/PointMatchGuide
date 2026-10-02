#pragma once
#include "projectdata/mapping/mappingmaintenance.h"
#include "pointmatch/common/models/pointmatchtablemodel.h"
#include <QFutureWatcher>
#include <QLockFile>
#include <memory>
class ImportPageState;
class MappingPageState final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QAbstractItemModel* table READ table CONSTANT)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool editable READ editable NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(QVariantMap selection READ selection NOTIFY changed)
    Q_PROPERTY(QVariantList rcdPoints READ rcdPoints NOTIFY changed)
    Q_PROPERTY(QVariantList scdPoints READ scdPoints NOTIFY changed)
    Q_PROPERTY(QVariantList masterPoints READ masterPoints NOTIFY changed)
public:
    explicit MappingPageState(ImportPageState* imports);
    ~MappingPageState() override;
    bool busy() const { return m_loading || m_writing; }
    bool writing() const { return m_writing; }
    bool editable() const;
    QString message() const { return m_message; }
    QAbstractItemModel* table() { return &m_filter; }
    QVariantMap selection() const;
    QVariantList rcdPoints() const;
    QVariantList scdPoints() const;
    QVariantList masterPoints() const;
    Q_INVOKABLE void reload();
    Q_INVOKABLE void filter(const QString& text);
    Q_INVOKABLE void select(int row);
    Q_INVOKABLE void newMapping();
    Q_INVOKABLE void save(int rcdId, int scdId, int masterId, const QString& notes);
    Q_INVOKABLE void reset();
    Q_INVOKABLE void confirm(bool value);
signals:
    void changed();
    void mappingsChanged();

private:
    void submit(MappingMaintenanceWrite request);
    void populate();
    ImportPageState* m_imports;
    PointMatchTableModel m_model;
    PointMatchTableFilter m_filter;
    MappingMaintenanceSnapshot m_snapshot;
    PointMappingRecord m_selected;
    QFutureWatcher<MappingMaintenanceSnapshot> m_reader;
    QFutureWatcher<QString> m_writer;
    std::unique_ptr<QLockFile> m_lock;
    quint64 m_generation = 0, m_readGeneration = 0;
    bool m_loading = false, m_writing = false, m_ready = false;
    QString m_message;
};
