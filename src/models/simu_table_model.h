#pragma once

#include <QAbstractTableModel>
#include <QStringList>
#include <QVector>
#include <QVariant>

/// 通用模拟表格 Model，供 tbw_simu_104 / tbw_simu_61850 共用
class SimuTableModel : public QAbstractTableModel
{
    Q_OBJECT
public:
    explicit SimuTableModel(const QStringList &headers, QObject *parent = nullptr);

    // QAbstractTableModel interface
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    int columnCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    bool setData(const QModelIndex &index, const QVariant &value, int role = Qt::EditRole) override;
    Qt::ItemFlags flags(const QModelIndex &index) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override;

    /// 批量设置行数（新增行填充空串）
    void setRowCount(int rows);

    /// 设置指定单元格的值
    void setCellData(int row, int col, const QVariant &value);

    /// 清空所有数据行（保留表头）
    void clearData();

private:
    QStringList m_headers;
    QVector<QStringList> m_rows;
};
