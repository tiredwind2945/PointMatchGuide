#include "custom_widgets/iec61850networkconfigwidget.h"
#include "ui/dialogs/iec61850networkconfigdialog.h"

#include <QRadioButton>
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
};

QTEST_MAIN(Iec61850NetworkConfigDialogTest)
#include "iec61850networkconfigdialogtest.moc"
