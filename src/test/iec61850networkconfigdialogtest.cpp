#include "custom_widgets/iec61850networkconfigwidget.h"
#include "ui/dialogs/iec61850networkconfigdialog.h"

#include <QRadioButton>
#include <QCheckBox>
#include <QHeaderView>
#include <QTableWidget>
#include <QtTest>

/// 验证独立工具弹窗切换 A/B 网时，离开侧的用户输入不会写入错误槽位。
class Iec61850NetworkConfigDialogTest : public QObject
{
    Q_OBJECT
private slots:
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
