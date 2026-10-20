#pragma once
#include <QAbstractTableModel>
#include <QSortFilterProxyModel>
#include <QHash>
#include <QMap>
#include <QVariantList>

struct PointMatchTableRow
{
    QString key;
    int type = 0;
    QString status;
    QStringList cells;
    QVariantList choices;
    int choice = -1;
    bool choiceEnabled = false;
    int bayId = 0;
    QString bayName;
    // Execution conditions are independent of the latest saved result.
    QString availability = QStringLiteral("READY"); // READY / BLOCKED / WAITING
    QString availabilityReason;
};
/// Shared presentation values only; no database or communication access.
class PointMatchTableModel final : public QAbstractTableModel
{
    Q_OBJECT
public:
    enum class StatusPresentation { None, ModelUpdate, ManualConfirmation };
    explicit PointMatchTableModel(QObject* parent = nullptr);
    int rowCount(const QModelIndex& parent = { }) const override;
    int columnCount(const QModelIndex& parent = { }) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    void load(const QStringList& headers, QVector<PointMatchTableRow> rows);
    void apply(const PointMatchTableRow& row);
    void setStatusPresentation(StatusPresentation presentation, int statusColumn, int reasonColumn);
    PointMatchTableRow row(const QString& key) const;
    const QVector<PointMatchTableRow>& rows() const { return m_rows; }
    QVariantList bayOptions() const;

signals:
    void bayOptionsChanged();

private:
    QString presentationStatus(const PointMatchTableRow& row) const;
    QString presentationText(const PointMatchTableRow& row) const;
    QString presentationReason(const PointMatchTableRow& row) const;
    StatusPresentation m_statusPresentation = StatusPresentation::None;
    int m_statusColumn = -1;
    int m_reasonColumn = -1;
    QStringList m_headers;
    QVector<PointMatchTableRow> m_rows;
    QHash<QString, int> m_index;
    mutable QVariantList m_bayOptions;
    mutable bool m_bayOptionsDirty = true;
};
class PointMatchTableFilter final : public QSortFilterProxyModel
{
    Q_OBJECT
public:
    explicit PointMatchTableFilter(QObject* parent = nullptr);
    void filter(int type, const QString& search, bool failuresOnly);
    void setSearchColumns(const QVector<int>& columns);
    static bool isException(const PointMatchTableRow& row);
    QString keyAt(int row) const;
    void setBay(int bayId);
    int bay() const { return m_bayId; }
    QVariantList bayOptions() const;
    static QVariantList bayOptions(const QMap<int,QString> &bays);
    static bool matchesBay(int selectedBayId,int pointBayId);

protected:
    bool filterAcceptsRow(int row, const QModelIndex& parent) const override;

private:
    int m_type = 0;
    QString m_search;
    bool m_failuresOnly = false;
    QVector<int> m_searchColumns;
    int m_bayId = 0;
};
