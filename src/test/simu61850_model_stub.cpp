// Simu61850Model 冒烟测试桩实现
//
// 仅供 pmg_61850_smoke 链接使用：冒烟测试不加载点表/数据库，
// 这些方法返回空值/直接忽略，保证移植内核可独立编译链接验证。
// 正式程序仍使用 src/models/simu61850_model.cpp 的真实实现。

#include "models/simu61850_model.h"

int Simu61850Model::rowCount(const QModelIndex &) const
{
    return m_points.size();
}

int Simu61850Model::columnCount(const QModelIndex &) const
{
    return ColCount;
}

QVariant Simu61850Model::data(const QModelIndex &, int) const
{
    return QVariant();
}

bool Simu61850Model::setData(const QModelIndex &, const QVariant &, int)
{
    return false;
}

Qt::ItemFlags Simu61850Model::flags(const QModelIndex &index) const
{
    return QAbstractItemModel::flags(index);
}

QVariant Simu61850Model::headerData(int, Qt::Orientation, int) const
{
    return QVariant();
}

void Simu61850Model::loadFromDB(int)
{
}

void Simu61850Model::toggleYX(int)
{
}

void Simu61850Model::setYXValue(int, bool)
{
}

void Simu61850Model::setYCSimValue(int, double)
{
}

void Simu61850Model::setCurrentValue(int, const QVariant &)
{
}

void Simu61850Model::setPointQuality(int, bool)
{
}

void Simu61850Model::autoStep(int, double, double, double)
{
}

int Simu61850Model::findRowByRef(const QString &) const
{
    return -1;
}

int Simu61850Model::findRowByP6Ref(const QString &) const
{
    return -1;
}

int Simu61850Model::findRowByIedRef(const QString &, const QString &) const
{
    return -1;
}

int Simu61850Model::yxCount() const
{
    return 0;
}

int Simu61850Model::ycCount() const
{
    return 0;
}

QStringList Simu61850Model::uniqueIEDNames() const
{
    return QStringList();
}

QStringList Simu61850Model::uniqueFCs() const
{
    return QStringList();
}

void Simu61850Model::resetAllYX(bool /*onlyRunning*/)
{
}

void Simu61850Model::resetAllValues(bool /*onlyRunning*/)
{
}

void Simu61850Model::clear()
{
    beginResetModel();
    m_points.clear();
    endResetModel();
}
