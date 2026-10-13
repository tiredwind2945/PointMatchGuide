#pragma once
#include "store/pointdata/filecontentreader.h"
#include <QAbstractListModel>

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
    Q_INVOKABLE QVariantMap pointAt(int visibleRow) const;
signals:
    void countChanged();
private:
    QVector<FileContentRow> m_rows;
    QList<int> m_visible;
};
