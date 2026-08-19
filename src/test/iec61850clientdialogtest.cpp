#include "ui/dialogs/iec61850clientdialog.h"

#include <QComboBox>
#include <QTableWidget>
#include <QtTest>

class Iec61850ClientDialogTest : public QObject
{
    Q_OBJECT

private slots:
    void domainChangeClearsStaleVariables();
    void failedDomainListKeepsExistingDomains();
};

void Iec61850ClientDialogTest::domainChangeClearsStaleVariables()
{
    Iec61850ClientDialog dialog;
    auto *domains = dialog.findChild<QComboBox *>("cmb_domain");
    auto *variables = dialog.findChild<QTableWidget *>("table_vars");
    QVERIFY(domains);
    QVERIFY(variables);

    domains->addItems({"domainA", "domainB"});
    const QStringList variableNames{"item1", "item2"};
    QVERIFY(QMetaObject::invokeMethod(&dialog, "onNameListReceived",
                                      Qt::DirectConnection,
                                      Q_ARG(QString, QString("domainA")),
                                      Q_ARG(QStringList, variableNames),
                                      Q_ARG(bool, true)));
    QCOMPARE(variables->rowCount(), 2);

    domains->setCurrentText("domainB");
    QCOMPARE(variables->rowCount(), 0);
}

void Iec61850ClientDialogTest::failedDomainListKeepsExistingDomains()
{
    Iec61850ClientDialog dialog;
    auto *domains = dialog.findChild<QComboBox *>("cmb_domain");
    QVERIFY(domains);
    domains->addItems({"domainA", "domainB"});

    QVERIFY(QMetaObject::invokeMethod(&dialog, "onNameListReceived",
                                      Qt::DirectConnection,
                                      Q_ARG(QString, QString()),
                                      Q_ARG(QStringList, QStringList()),
                                      Q_ARG(bool, false)));
    QCOMPARE(domains->count(), 2);
    QCOMPARE(domains->itemText(0), QString("domainA"));
}

QTEST_MAIN(Iec61850ClientDialogTest)
#include "iec61850clientdialogtest.moc"
