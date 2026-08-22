#include <QAbstractItemModel>
#include <QModelIndex>
#include <QObject>
#include <QSortFilterProxyModel>
#include <QStringList>
#include <QTest>

#include "columnfilterproxymodel.h"

namespace {

// 测试夹具：3 列 × N 行的只读表格模型，数据由构造参数给定，
// 避免 QtGui 依赖（不使用 QStandardItemModel）。
class TableModel : public QAbstractTableModel
{
public:
    explicit TableModel(const QList<QStringList> &rows, QObject *parent = nullptr)
        : QAbstractTableModel(parent), m_rows(rows)
    {
    }

    int rowCount(const QModelIndex &parent = QModelIndex()) const override
    {
        return parent.isValid() ? 0 : m_rows.size();
    }

    int columnCount(const QModelIndex &parent = QModelIndex()) const override
    {
        return parent.isValid() ? 0 : (m_rows.isEmpty() ? 0 : m_rows.first().size());
    }

    QVariant data(const QModelIndex &index, int role) const override
    {
        if (!index.isValid() || role != Qt::DisplayRole)
            return QVariant();
        return m_rows.at(index.row()).at(index.column());
    }

private:
    QList<QStringList> m_rows;
};

// 验证继承扩展模式：业务规则与基类逐列过滤叠加为"与"关系
class NameStartsWithProxy : public ColumnFilterProxyModel
{
public:
    explicit NameStartsWithProxy(QObject *parent = nullptr)
        : ColumnFilterProxyModel(parent)
    {
    }

protected:
    bool filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const override
    {
        if (!sourceModel())
            return true;
        const QString name = sourceModel()
                                 ->index(sourceRow, 1, sourceParent)
                                 .data(Qt::DisplayRole).toString();
        if (!name.startsWith(QLatin1Char('A')))
            return false;
        return ColumnFilterProxyModel::filterAcceptsRow(sourceRow, sourceParent);
    }
};

} // namespace

class ColumnFilterTest : public QObject
{
    Q_OBJECT

private slots:
    // 正常：单列包含匹配，不区分大小写
    void singleColumnContainsCaseInsensitive();
    // 正常：多列条件叠加为"与"关系
    void multipleColumnsAnded();
    // 边界：空串取消该列条件；空白自动修剪；重复设置覆盖旧值
    void emptyAndTrimAndOverwrite();
    // 边界：越界列号被忽略，不影响其余条件
    void outOfRangeColumnIgnored();
    // 异常：未设置模型时全部放行；clearAllFilters 恢复全部行
    void nullSourceAndClearAll();
    // 继承扩展：业务规则 + 基类逐列过滤共同生效
    void derivedCombinesBusinessRuleAndColumnFilters();
    // 排序：数值感知比较与不区分大小写的文本比较
    void numericAwareAndTextSorting();
};

void ColumnFilterTest::singleColumnContainsCaseInsensitive()
{
    TableModel model({
        { "1", "Line1 IED",  "遥信" },
        { "2", "Breaker A",  "遥测" },
        { "3", "breaker B",  "遥信" },
    });
    ColumnFilterProxyModel proxy;
    proxy.setSourceModel(&model);

    QCOMPARE(proxy.rowCount(), 3);
    proxy.setColumnFilter(1, QStringLiteral("BREAKER"));
    QCOMPARE(proxy.rowCount(), 2);
    QCOMPARE(proxy.mapToSource(proxy.index(0, 0)).row(), 1);
    QCOMPARE(proxy.mapToSource(proxy.index(1, 0)).row(), 2);
}

void ColumnFilterTest::multipleColumnsAnded()
{
    TableModel model({
        { "IED1", "A", "遥信" },
        { "IED2", "B", "遥测" },
        { "IED1", "C", "遥信" },
    });
    ColumnFilterProxyModel proxy;
    proxy.setSourceModel(&model);

    proxy.setColumnFilter(0, QStringLiteral("ied1"));
    QCOMPARE(proxy.rowCount(), 2);
    // 叠加第二列后收窄为"与"结果
    proxy.setColumnFilter(2, QStringLiteral("遥测"));
    QCOMPARE(proxy.rowCount(), 0);

    proxy.clearAllFilters();
    QCOMPARE(proxy.rowCount(), 3);
}

void ColumnFilterTest::emptyAndTrimAndOverwrite()
{
    TableModel model({
        { "abc", "x" },
        { "abd", "y" },
    });
    ColumnFilterProxyModel proxy;
    proxy.setSourceModel(&model);

    // 空白修剪后仍可匹配："AB" 与 abc/abd 均包含，故两行都保留
    proxy.setColumnFilter(0, QStringLiteral("  AB  "));
    QCOMPARE(proxy.rowCount(), 2);
    QCOMPARE(proxy.columnFilter(0), QStringLiteral("AB"));

    // 空串（含纯空白）取消该列条件
    proxy.setColumnFilter(0, QString());
    QCOMPARE(proxy.rowCount(), 2);
    QVERIFY(proxy.columnFilter(0).isEmpty());

    // 同列重复设置覆盖而非叠加
    proxy.setColumnFilter(0, QStringLiteral("abc"));
    proxy.setColumnFilter(0, QStringLiteral("abd"));
    QCOMPARE(proxy.rowCount(), 1);
}

void ColumnFilterTest::outOfRangeColumnIgnored()
{
    TableModel model({
        { "keep" },
        { "drop" },
    });
    ColumnFilterProxyModel proxy;
    proxy.setSourceModel(&model);

    // 负数与超界列号均被忽略，有效条件照常生效
    proxy.setColumnFilter(-1, QStringLiteral("anything"));
    proxy.setColumnFilter(5, QStringLiteral("anything"));
    QCOMPARE(proxy.rowCount(), 2);

    proxy.setColumnFilter(0, QStringLiteral("KEEP"));
    QCOMPARE(proxy.rowCount(), 1);
}

void ColumnFilterTest::nullSourceAndClearAll()
{
    ColumnFilterProxyModel proxy;
    // 未设置模型时不崩溃且放行（rowCount 为 0 属代理正常表现）
    proxy.setColumnFilter(0, QStringLiteral("x"));

    TableModel model({
        { "a" }, { "b" }, { "ax" },
    });
    proxy.setSourceModel(&model);
    // 条件 x 立即生效：仅第三行 ax 包含 x
    QCOMPARE(proxy.rowCount(), 1);
    QCOMPARE(proxy.mapToSource(proxy.index(0, 0)).row(), 2);

    proxy.clearAllFilters();
    QCOMPARE(proxy.rowCount(), 3);
    // 无条件时 clearAllFilters 幂等
    proxy.clearAllFilters();
    QCOMPARE(proxy.rowCount(), 3);
}

void ColumnFilterTest::derivedCombinesBusinessRuleAndColumnFilters()
{
    TableModel model({
        { "1", "Alpha",  "k1" },
        { "2", "Beta",   "k2" },
        { "3", "Alice",  "k3" },
    });
    NameStartsWithProxy proxy;
    proxy.setSourceModel(&model);

    // 业务规则：名称以 A 开头 → 第 0、2 行
    QCOMPARE(proxy.rowCount(), 2);
    // 叠加逐列过滤：第 2 列含 k3 → 仅剩第 2 行
    proxy.setColumnFilter(2, QStringLiteral("K3"));
    QCOMPARE(proxy.rowCount(), 1);
    QCOMPARE(proxy.columnFilter(2), QStringLiteral("K3"));
}

void ColumnFilterTest::numericAwareAndTextSorting()
{
    TableModel model({
        { "10", "beta" },
        { "9",  "Alpha" },
        { "2",  "Gamma" },
    });
    ColumnFilterProxyModel proxy;
    proxy.setSourceModel(&model);

    // 数值列按数值升序：2, 9, 10（纯字符串序会错排为 10, 2, 9）
    proxy.sort(0, Qt::AscendingOrder);
    QCOMPARE(proxy.data(proxy.index(0, 0)).toString(), QStringLiteral("2"));
    QCOMPARE(proxy.data(proxy.index(1, 0)).toString(), QStringLiteral("9"));
    QCOMPARE(proxy.data(proxy.index(2, 0)).toString(), QStringLiteral("10"));

    // 文本列不区分大小写：Alpha < beta < Gamma
    proxy.sort(1, Qt::AscendingOrder);
    QCOMPARE(proxy.data(proxy.index(0, 1)).toString(), QStringLiteral("Alpha"));
    QCOMPARE(proxy.data(proxy.index(1, 1)).toString(), QStringLiteral("beta"));
    QCOMPARE(proxy.data(proxy.index(2, 1)).toString(), QStringLiteral("Gamma"));

    // 降序反转
    proxy.sort(0, Qt::DescendingOrder);
    QCOMPARE(proxy.data(proxy.index(0, 0)).toString(), QStringLiteral("10"));
    QCOMPARE(proxy.data(proxy.index(2, 0)).toString(), QStringLiteral("2"));

    // 过滤与排序叠加生效
    proxy.setColumnFilter(0, QStringLiteral("9"));
    QCOMPARE(proxy.rowCount(), 1);
}

QTEST_MAIN(ColumnFilterTest)
#include "columnfiltertest.moc"
