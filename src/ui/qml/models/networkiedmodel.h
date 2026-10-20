#pragma once

#include <QAbstractListModel>
#include <QHash>
#include <QStringList>
#include <QVariantList>
#include <QVector>

class NetworkIedModel final : public QAbstractListModel
{
    Q_OBJECT
public:
    enum Role {
        NameRole = Qt::UserRole + 1,
        IpRole,
        IpBRole,
        SelectedRole,
        SourceIndexRole,
        SearchARole,
        SearchBRole
    };

    explicit NetworkIedModel(QObject *parent = nullptr);
    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    void replace(const QVector<QVariantMap> &ieds, const QStringList &selected);
    int rowForName(const QString &name) const;
    bool isSelected(int row) const;
    bool setSelected(int row, bool selected);
    bool setAllSelected(bool selected);
    QVariantList snapshot() const;

private:
    struct Row {
        QString name, ip, ipB, searchA, searchB;
        bool selected = false;
    };
    QVector<Row> m_rows;
    QHash<QString, int> m_rowByName;
    mutable QVariantList m_snapshot;
    mutable bool m_snapshotDirty = true;
};
