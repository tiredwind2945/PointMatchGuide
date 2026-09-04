#include "ui/widgets/filterheaderview.h"
#include "ui/widgets/numericsorttablewidgetitem.h"

#include <QApplication>
#include <QCoreApplication>
#include <QFont>
#include <QLineEdit>
#include <QSignalSpy>
#include <QStandardItemModel>
#include <QTableView>
#include <QtTest>

/// 验证过滤表头对外发出的过滤条件以及字体缩放时的布局行为。
class FilterHeaderViewTest : public QObject
{
    Q_OBJECT

private slots:
    void clearFiltersEmitsEmptyConditions();
    void sizeHintGrowsWithFont();
    void numericItemsSortByValueAndTextFallsBack();
    void alwaysHiddenSectionSurvivesShowAll();
};

void FilterHeaderViewTest::clearFiltersEmitsEmptyConditions()
{
    QTableView table;
    QStandardItemModel model(1, 2, &table);
    model.setHeaderData(0, Qt::Horizontal, QStringLiteral("点号"));
    model.setHeaderData(1, Qt::Horizontal, QStringLiteral("状态"));
    table.setModel(&model);

    auto *header = new FilterHeaderView(Qt::Horizontal, &table);
    table.setHorizontalHeader(header);
    table.show();
    QCoreApplication::processEvents();

    const auto editors = header->findChildren<QLineEdit *>();
    QCOMPARE(editors.size(), 2);
    editors.at(0)->setText(QStringLiteral("1001"));
    editors.at(1)->setText(QStringLiteral("成功"));
    QCoreApplication::processEvents();

    QSignalSpy spy(header, &FilterHeaderView::filterTextChanged);
    header->clearFilters();

    QCOMPARE(spy.count(), 2);
    QCOMPARE(spy.at(0).at(1).toString(), QString());
    QCOMPARE(spy.at(1).at(1).toString(), QString());
    QCOMPARE(header->filterText(0), QString());
    QCOMPARE(header->filterText(1), QString());
}

void FilterHeaderViewTest::sizeHintGrowsWithFont()
{
    QTableView table;
    QStandardItemModel model(1, 1, &table);
    model.setHeaderData(0, Qt::Horizontal, QStringLiteral("点号"));
    table.setModel(&model);

    auto *header = new FilterHeaderView(Qt::Horizontal, &table);
    table.setHorizontalHeader(header);
    const int defaultHeight = header->sizeHint().height();

    QFont largeFont = header->font();
    largeFont.setPointSize(largeFont.pointSize() + 16);
    header->setFont(largeFont);
    QCoreApplication::processEvents();

    QVERIFY(header->sizeHint().height() > defaultHeight);
}

void FilterHeaderViewTest::numericItemsSortByValueAndTextFallsBack()
{
    // 正常与边界：整数、小数和负数均按实际数值比较。
    const NumericSortTableWidgetItem two(QStringLiteral("2"));
    const NumericSortTableWidgetItem ten(QStringLiteral("10"));
    const NumericSortTableWidgetItem negative(QStringLiteral("-1.5"));
    QVERIFY(two < ten);
    QVERIFY(negative < two);

    // 异常/混合输入：任一侧不是纯数值时，保留 QTableWidgetItem 的默认比较。
    const NumericSortTableWidgetItem textA(QStringLiteral("A2"));
    const NumericSortTableWidgetItem textB(QStringLiteral("B1"));
    QVERIFY(textA < textB);
}

void FilterHeaderViewTest::alwaysHiddenSectionSurvivesShowAll()
{
    QTableView table;
    QStandardItemModel model(1, 3, &table);
    table.setModel(&model);
    auto *header = new FilterHeaderView(Qt::Horizontal, &table);
    table.setHorizontalHeader(header);

    header->setSectionAlwaysHidden(0, true);
    header->hideSection(1);
    header->showAllColumns();
    QVERIFY(header->isSectionHidden(0));
    QVERIFY(!header->isSectionHidden(1));

    header->setSectionAlwaysHidden(0, false);
    QVERIFY(!header->isSectionHidden(0));
}

QTEST_MAIN(FilterHeaderViewTest)

#include "filterheaderviewtest.moc"
