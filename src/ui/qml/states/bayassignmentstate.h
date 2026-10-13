#pragma once
#include "store/pointdata/bayrepository.h"
#include "pointmatch/common/models/pointmatchtablemodel.h"
#include <QFutureWatcher>
#include <QSet>

class ImportPageState;
/// Engineering bay maintenance; models contain values and tasks own SQL connections.
class BayAssignmentState final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QAbstractItemModel* table READ table CONSTANT)
    Q_PROPERTY(QVariantList bays READ bays NOTIFY changed)
    Q_PROPERTY(int source READ source NOTIFY changed)
    Q_PROPERTY(int selectedCount READ selectedCount NOTIFY changed)
    Q_PROPERTY(int visibleCount READ visibleCount NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool editable READ editable NOTIFY availabilityChanged)
    Q_PROPERTY(QString message READ message NOTIFY changed)
public:
    explicit BayAssignmentState(ImportPageState* imports);
    ~BayAssignmentState() override;
    QAbstractItemModel* table() { return &m_filter; }
    QVariantList bays() const;
    int source() const { return int(m_source); }
    int selectedCount() const { return m_selected.size(); }
    int visibleCount() const { return m_filter.rowCount(); }
    bool busy() const { return m_loading || m_writing; }
    bool writing() const { return m_writing; }
    bool editable() const;
    QString message() const { return m_message; }
    Q_INVOKABLE void reload();
    Q_INVOKABLE void setSource(int source);
    Q_INVOKABLE void filter(const QString& text);
    Q_INVOKABLE void toggle(int visibleRow);
    Q_INVOKABLE void selectVisible(bool selected);
    Q_INVOKABLE void clearSelection();
    Q_INVOKABLE void create(const QString& fullName);
    Q_INVOKABLE void assign(int bayId);
signals:
    void changed();
    void availabilityChanged();
    void baysChanged();
private:
    void populate();
    void setSelected(const QString& key, bool selected);
    ImportPageState* m_imports;
    PointMatchTableModel m_model;
    PointMatchTableFilter m_filter;
    BayPointSource m_source = BayPointSource::Rcd;
    BaySnapshot m_snapshot;
    QSet<int> m_selected;
    QFutureWatcher<BaySnapshot> m_reader;
    QFutureWatcher<BayWriteResult> m_writer;
    quint64 m_generation = 0, m_readGeneration = 0;
    bool m_loading = false, m_writing = false, m_ready = false;
    QString m_message;
};
