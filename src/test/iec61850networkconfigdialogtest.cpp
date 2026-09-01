#include "custom_widgets/iec61850networkconfigwidget.h"
#include "ui/dialogs/iec61850networkconfigdialog.h"

#include <QRadioButton>
#include <QToolButton>
#include <QComboBox>
#include <QCheckBox>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QStyleOptionViewItem>
#include <QTableWidget>
#include <QtTest>

/// 验证独立工具弹窗切换 A/B 网时，离开侧的用户输入不会写入错误槽位。
class Iec61850NetworkConfigDialogTest : public QObject
{
    Q_OBJECT
private slots:
    void iedIdentityAndAddressAreReadOnly()
    {
        Iec61850NetworkConfigWidget widget;
        widget.setIedRows({{"IED1", "172.16.0.101", "172.16.1.101", true}});
        auto *table = widget.findChild<QTableWidget *>("tbw_ied_addresses");
        QVERIFY(table);
        widget.show();
        QTest::qWait(20);
        QCOMPARE(table->editTriggers(), QAbstractItemView::EditTriggers(QAbstractItemView::NoEditTriggers));
        for (const bool useB : {false, true}) {
            widget.setUseBNetwork(useB);
            for (const int column : {1, 2}) {
                auto *item = table->item(0, column);
                QVERIFY(!(item->flags() & Qt::ItemIsEditable));
                const QString original = item->text();
                // 同时覆盖双击与键盘编辑入口，避免显示值与应用地址产生分歧。
                table->setCurrentItem(item);
                QTest::mouseDClick(table->viewport(), Qt::LeftButton, Qt::NoModifier,
                                  table->visualItemRect(item).center());
                QTest::keyClick(table, Qt::Key_F2);
                QVERIFY(table->findChildren<QLineEdit *>().isEmpty());
                QCOMPARE(item->text(), original);
            }
            QCOMPARE(widget.selectedVisibleIedNames(), QStringList{"IED1"});
            QCOMPARE(widget.selectedVisibleIedIps(), QStringList{useB ? "172.16.1.101" : "172.16.0.101"});
        }
        // 只读不能禁止复选框：通过真实鼠标操作验证勾选仍能改变执行选择。
        // 复选框靠单元格左侧绘制，整格中心在不同样式下可能落在点击区域之外。
        QStyleOptionViewItem option;
        option.initFrom(table);
        option.rect = table->visualItemRect(table->item(0, 0));
        option.features = QStyleOptionViewItem::HasCheckIndicator;
        option.checkState = Qt::Checked;
        const QPoint checkbox = table->style()->subElementRect(
            QStyle::SE_ItemViewItemCheckIndicator, &option, table).center();
        QTest::mouseClick(table->viewport(), Qt::LeftButton, Qt::NoModifier, checkbox);
        QVERIFY(widget.selectedVisibleIedNames().isEmpty());
        QVERIFY(!widget.iedRows().first().selected);
        QTest::mouseClick(table->viewport(), Qt::LeftButton, Qt::NoModifier, checkbox);
        QCOMPARE(widget.selectedVisibleIedNames(), QStringList{"IED1"});
        widget.setIedRows({});
        QVERIFY(widget.iedRows().isEmpty());
    }

    void gatewayVisibilityDoesNotChangeStandaloneFields()
    {
        Iec61850NetworkConfigWidget widget;
        auto *gateway = widget.findChild<QLineEdit *>("le_gateway");
        auto *label = widget.findChild<QLabel *>("lbl_gateway");
        QVERIFY(gateway && label);
        QVERIFY(!gateway->isHidden() && !label->isHidden());
        widget.setGatewayVisible(false);
        widget.setNetworkCards({"eth0"});
        widget.setFields({"eth0", "172.16.0.100", "255.255.255.0", "192.168.1.1"});
        // 系统参数回填、A/B 显示刷新都不能把接收方方案隐藏的网关重新显示出来。
        widget.setUseBNetwork(true);
        QVERIFY(gateway->isHidden() && label->isHidden());
        widget.setGatewayVisible(true);
        QVERIFY(!gateway->isHidden() && !label->isHidden());
        QCOMPARE(widget.fields().gateway, QString("192.168.1.1"));
    }

    void refreshPreservesInputAndDiscoversNewCard()
    {
        Iec61850NetworkConfigWidget widget;
        widget.setNetworkCards({QStringLiteral("Card A")});
        const Iec61850NetworkSettings edited{
            QStringLiteral("Card A"), QStringLiteral("192.168.5.20"),
            QStringLiteral("255.255.255.0"), QStringLiteral("192.168.5.1")};
        widget.setFields(edited);
        widget.setDualNetworkEnabled(true);
        widget.setBNetworkEnabled(false);
        QSignalSpy cardChanges(&widget, &Iec61850NetworkConfigWidget::networkCardChanged);
        // 用可控的枚举结果模拟插入网口，不依赖测试机的真实硬件。
        connect(&widget, &Iec61850NetworkConfigWidget::refreshNetworkCardsRequested,
                &widget, [&widget]() {
            widget.setNetworkCards({QStringLiteral("Card B"), QStringLiteral("Card A")});
            widget.setBNetworkEnabled(true);
        });
        auto *button = widget.findChild<QToolButton *>(QStringLiteral("btn_refresh_netcards"));
        QVERIFY(button);
        // 刷新按钮与项目管理页保持同一视觉规格，并使用主题图标资源。
        QCOMPARE(button->minimumSize(), QSize(44, 34));
        QCOMPARE(button->maximumSize(), QSize(44, 34));
        QCOMPARE(button->iconSize(), QSize(30, 20));
        QCOMPARE(button->accessibleName(), QStringLiteral("刷新网卡列表"));
        QVERIFY(!button->icon().isNull());
        button->click();
        QCOMPARE(widget.fields().netcard, edited.netcard);
        QCOMPARE(widget.fields().ip, edited.ip);
        QCOMPARE(widget.fields().mask, edited.mask);
        QCOMPARE(widget.fields().gateway, edited.gateway);
        QCOMPARE(cardChanges.count(), 0);
        QVERIFY(widget.isBNetworkEnabled());
        auto *combo = widget.findChild<QComboBox *>(QStringLiteral("cmb_netcard"));
        QVERIFY(combo);
        QCOMPARE(combo->count(), 2);
        QVERIFY(combo->findText(QStringLiteral("Card B")) >= 0);
    }

    void removedCardIsNotSilentlyReplaced()
    {
        Iec61850NetworkConfigWidget widget;
        widget.setNetworkCards({QStringLiteral("Card A")});
        widget.setFields({QStringLiteral("Card A"), QStringLiteral("192.168.5.20"),
                          QStringLiteral("255.255.255.0"), {}});
        widget.setNetworkCards({QStringLiteral("Card B")});
        QVERIFY(widget.fields().netcard.isEmpty());
        QCOMPARE(widget.fields().ip, QStringLiteral("192.168.5.20"));
        widget.setNetworkCards({QStringLiteral("Card B")});
        QVERIFY(widget.fields().netcard.isEmpty());
        widget.setNetworkCards({});
        QVERIFY(widget.fields().netcard.isEmpty());
        widget.setNetworkCards({QStringLiteral("Card C")});
        QCOMPARE(widget.fields().netcard, QStringLiteral("Card C"));
        // 切回保存了已拔出网卡的槽位，也不得借用当前另一张网卡。
        widget.setFields({QStringLiteral("Card A"), {}, {}, {}});
        QVERIFY(widget.fields().netcard.isEmpty());
    }

    void preservesEditedSideWhenSwitching()
    {
        Iec61850NetworkConfigDialog dialog;
        const Iec61850NetworkSettings networkA{
            QStringLiteral("Card A"), QStringLiteral("192.168.1.10"),
            QStringLiteral("255.255.255.0"), {}};
        const Iec61850NetworkSettings networkB{
            QStringLiteral("Card B"), QStringLiteral("192.168.2.10"),
            QStringLiteral("255.255.255.0"), {}};
        dialog.setInitialSettings(networkA, networkB, false, true);

        auto *widget = dialog.findChild<Iec61850NetworkConfigWidget *>();
        QVERIFY(widget);
        widget->setBNetworkEnabled(true);
        Iec61850NetworkSettings editedA = widget->fields();
        editedA.ip = QStringLiteral("192.168.1.20");
        widget->setFields(editedA);
        auto *networkBButton = widget->findChild<QRadioButton *>(
            QStringLiteral("rdo_network_b"));
        QVERIFY(networkBButton);
        networkBButton->click();

        QCOMPARE(dialog.networkA().ip, QStringLiteral("192.168.1.20"));
        QCOMPARE(widget->fields().ip, QStringLiteral("192.168.2.10"));
        QCOMPARE(dialog.listenIp(), QStringLiteral("0.0.0.0"));
    }

    void filtersSelectionByVisibleNetworkSide()
    {
        Iec61850NetworkConfigWidget widget;
        widget.setIedRows({
            {QStringLiteral("IED_A"), QStringLiteral("192.168.1.101"), {}, true},
            {QStringLiteral("IED_B"), {}, QStringLiteral("192.168.2.101"), true},
            {QStringLiteral("IED_AB"), QStringLiteral("192.168.1.102"),
             QStringLiteral("192.168.2.102"), false}});

        widget.setUseBNetwork(false);
        QCOMPARE(widget.selectedVisibleIedNames(),
                 QStringList({QStringLiteral("IED_A")}));
        widget.setUseBNetwork(true);
        QCOMPARE(widget.selectedVisibleIedNames(),
                 QStringList({QStringLiteral("IED_B")}));

        auto *table = widget.findChild<QTableWidget *>(
            QStringLiteral("tbw_ied_addresses"));
        QVERIFY(table);
        QVERIFY(!table->horizontalHeader()->stretchLastSection());
    }

    void disablesBNetworkWithoutDualMode()
    {
        Iec61850NetworkConfigWidget widget;
        auto *bButton = widget.findChild<QRadioButton *>(
            QStringLiteral("rdo_network_b"));
        auto *dualBox = widget.findChild<QCheckBox *>(
            QStringLiteral("chk_dual_network"));
        QVERIFY(bButton);
        QVERIFY(dualBox);

        // 即使 B 网可用，未勾选双网时 B 网单选也必须置灰且不能选中。
        widget.setBNetworkEnabled(true);
        QVERIFY(!bButton->isEnabled());
        QVERIFY(!widget.useBNetwork());

        // 勾选双网后 B 网单选可操作。
        widget.setDualNetworkEnabled(true);
        QVERIFY(bButton->isEnabled());

        // 停留在 B 网时取消双网：自动切回 A 网且 B 网置灰。
        widget.setUseBNetwork(true);
        QVERIFY(widget.useBNetwork());
        widget.setDualNetworkEnabled(false);
        QVERIFY(!bButton->isEnabled());
        QVERIFY(!widget.useBNetwork());
    }
};

QTEST_MAIN(Iec61850NetworkConfigDialogTest)
#include "iec61850networkconfigdialogtest.moc"
