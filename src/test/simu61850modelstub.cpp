// Simu61850Model 冒烟测试桩实现
//
// 仅供 pmg_61850_smoke 链接使用：冒烟测试不加载点表/数据库，
// 这些方法返回空值/直接忽略，保证移植内核可独立编译链接验证。
// 正式程序仍使用 src/models/simu61850model.cpp 的真实实现。

#include "models/simu61850model.h"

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

// 签名与 models/simu61850model.h 保持一致（含品质/时标参数）；
// 桩语义为“直接忽略”，统一返回 false。
bool Simu61850Model::setYXValue(int, bool, quint8, const QDateTime &)
{
    return false;
}

bool Simu61850Model::setYCSimValue(int, double, quint8, const QDateTime &)
{
    return false;
}

void Simu61850Model::setCurrentValue(int, const QVariant &)
{
}

void Simu61850Model::setPointQuality(int, bool)
{
}

// ---- 以下为头文件后续新增接口的桩实现，保持与真实模型声明同步 ----

// PointAction 定义在命名空间级（simu61850model.h:32），非类内嵌套
PointAction Simu61850Model::pointAction(int) const
{
    // 桩环境无点表语义，返回任意合法枚举即可
    return PointAction::SetValue;
}

void Simu61850Model::triggerYX(int)
{
}

void Simu61850Model::setIedRunning(const QString &, bool)
{
}

void Simu61850Model::applyP6Descs(const QMap<QString, QString> &)
{
}

void Simu61850Model::applyDoiDescs(const QMap<QString, QString> &)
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
