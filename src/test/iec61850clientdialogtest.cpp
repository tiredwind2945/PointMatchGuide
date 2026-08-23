#include "ui/dialogs/iec61850clientdialog.h"

#include <QComboBox>
#include <QLineEdit>
#include <QListWidget>
#include <QTableWidget>
#include <QtTest>

/// IEC 61850 客户端界面回归测试：
/// 覆盖跨域旧变量隔离、列表失败的数据保留、SCD 描述/IED 映射注入、
/// 报告值回填表格与类型/关键字过滤。
class Iec61850ClientDialogTest : public QObject
{
    Q_OBJECT

private slots:
    void domainChangeClearsStaleVariables();
    void failedDomainListKeepsExistingDomains();
    void scdModelFillsIedAndDescColumns();
    void reportUpdatesTableValues();
    void typeAndKeywordFilterHidesRows();

private:
    /// 通过私有槽注入变量列表（模拟协议栈回调）
    static bool loadVariables(Iec61850ClientDialog &dialog,
                              const QString &domain,
                              const QStringList &names)
    {
        const PowerComm::Error noError;
        return QMetaObject::invokeMethod(&dialog, "onNameListReceived",
                                         Qt::DirectConnection,
                                         Q_ARG(QString, domain),
                                         Q_ARG(QStringList, names),
                                         Q_ARG(PowerComm::Error, noError));
    }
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
    QVERIFY(loadVariables(dialog, "domainA", variableNames));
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

    const PowerComm::Error failure{PowerComm::ErrorDomain::Iec61850,
                                   PowerComm::ErrorCode::ProtocolError,
                                   QStringLiteral("模拟失败"), {}};
    QVERIFY(QMetaObject::invokeMethod(&dialog, "onNameListReceived",
                                      Qt::DirectConnection,
                                      Q_ARG(QString, QString()),
                                      Q_ARG(QStringList, QStringList()),
                                      Q_ARG(PowerComm::Error, failure)));
    QCOMPARE(domains->count(), 2);
    QCOMPARE(domains->itemText(0), QString("domainA"));
}

void Iec61850ClientDialogTest::scdModelFillsIedAndDescColumns()
{
    Iec61850ClientDialog dialog;
    auto *variables = dialog.findChild<QTableWidget *>("table_vars");
    QVERIFY(variables);

    // 注入 SCD 模型：域→IED 映射 + 精确引用描述 + DOI 级兜底描述
    QMap<QString, QString> domainToIed{{"PL1101LD0", "PL1101"}};
    QMap<QString, QString> refToDesc{{"PL1101LD0/GGIO1$ST$Alm1", QStringLiteral("断路器位置")}};
    QMap<QString, QString> doiToDesc{{"LD0/GGIO1.Alm2", QStringLiteral("告警2")}};
    dialog.applyScdModel(domainToIed, refToDesc, doiToDesc);

    QVERIFY(loadVariables(dialog, "PL1101LD0",
                          {"GGIO1$ST$Alm1", "GGIO1$ST$Alm2"}));
    QCOMPARE(variables->rowCount(), 2);

    // 行 0：精确引用命中描述；IED 列来自域映射
    QCOMPARE(variables->item(0, 0)->text(), QString("GGIO1$ST$Alm1"));
    QCOMPARE(variables->item(0, 1)->text(), QString("PL1101"));
    QCOMPARE(variables->item(0, 2)->text(), QString("GGIO1"));
    QCOMPARE(variables->item(0, 3)->text(), QString("ST"));
    QCOMPARE(variables->item(0, 4)->text(), QStringLiteral("遥信"));
    QCOMPARE(variables->item(0, 5)->text(), QStringLiteral("断路器位置"));
    // 行 1：精确引用未命中，退化为 DOI 级描述（LD/LN.DO）
    QCOMPARE(variables->item(1, 5)->text(), QStringLiteral("告警2"));
}

void Iec61850ClientDialogTest::reportUpdatesTableValues()
{
    Iec61850ClientDialog dialog;
    auto *variables = dialog.findChild<QTableWidget *>("table_vars");
    auto *reports = dialog.findChild<QListWidget *>("lw_reports");
    auto *domains = dialog.findChild<QComboBox *>("cmb_domain");
    QVERIFY(variables);
    QVERIFY(reports);
    QVERIFY(domains);

    domains->addItems({"PL1101LD0"});
    QVERIFY(loadVariables(dialog, "PL1101LD0", {"GGIO1$ST$Alm1"}));

    // 模拟报告回填：引用 域/变量 命中当前表 → 值列与更新时间列刷新
    QVector<Iec61850ReportItem> items;
    Iec61850ReportItem item;
    item.ref = QStringLiteral("PL1101LD0/GGIO1$ST$Alm1");
    item.value = true;
    item.ok = true;
    items.append(item);
    QVERIFY(QMetaObject::invokeMethod(&dialog, "onReportReceived",
                                      Qt::DirectConnection,
                                      Q_ARG(QString, QStringLiteral("PL1101LD0/LLN0$dsAlarm")),
                                      Q_ARG(QVector<Iec61850ReportItem>, items)));

    QCOMPARE(variables->item(0, 6)->text(), QString("true"));
    QVERIFY(!variables->item(0, 7)->text().isEmpty());
    // 数据更新页有报告头与成员明细
    QVERIFY(reports->count() >= 2);
}

void Iec61850ClientDialogTest::typeAndKeywordFilterHidesRows()
{
    Iec61850ClientDialog dialog;
    auto *variables = dialog.findChild<QTableWidget *>("table_vars");
    auto *typeFilter = dialog.findChild<QComboBox *>("cmb_type");
    auto *search = dialog.findChild<QLineEdit *>("le_search");
    QVERIFY(variables);
    QVERIFY(typeFilter);
    QVERIFY(search);

    QVERIFY(loadVariables(dialog, "PL1101LD0",
                          {"GGIO1$ST$Alm1", "MMXU1$MX$TotW"}));
    QCOMPARE(variables->rowCount(), 2);

    // 类型过滤：仅显示遥测
    typeFilter->setCurrentText(QStringLiteral("遥测"));
    QCOMPARE(variables->rowCount(), 1);
    QCOMPARE(variables->item(0, 0)->text(), QString("MMXU1$MX$TotW"));

    // 关键字在类型过滤基础上进一步收窄（不匹配则无行）
    search->setText("alm");
    QCOMPARE(variables->rowCount(), 0);

    // 清空过滤后恢复全部行
    typeFilter->setCurrentText(QStringLiteral("全部"));
    search->clear();
    QCOMPARE(variables->rowCount(), 2);
}

QTEST_MAIN(Iec61850ClientDialogTest)
#include "iec61850clientdialogtest.moc"
