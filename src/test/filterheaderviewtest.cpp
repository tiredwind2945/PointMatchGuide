#include "filterheaderview.h"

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

QTEST_MAIN(FilterHeaderViewTest)

#include "filterheaderviewtest.moc"
