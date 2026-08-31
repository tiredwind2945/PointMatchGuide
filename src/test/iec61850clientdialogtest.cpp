#include "ui/dialogs/iec61850clientdialog.h"

#include <QComboBox>
#include <QLineEdit>
#include <QListWidget>
#include <QTableWidget>
#include <QTcpServer>
#include <QPushButton>
#include <QSpinBox>
#include <QtTest>
#include <QTemporaryFile>
#include <powercomm/data/parser/scdparser.h>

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
    void scdDescriptionsStayWithinSourceIed();
    void reportUpdatesTableValues();
    void typeAndKeywordFilterHidesRows();
    void batchReadLocksUntilLastResponse();
    void utf8ReadDoesNotAbortBatch();
    void oldDomainReadDoesNotUpdateNewTable();
    void reportsWithoutReferencesStillDisplayValues();
    void paginatedVariableListFillsTable();

private:
    /// 通过私有槽注入变量列表（模拟协议栈回调）
    static bool loadVariables(Iec61850ClientDialog &dialog,
                              const QString &domain,
                              const QStringList &names)
    {
        // 测试必须像真实浏览流程一样先选择域，再接收该域的变量列表。
        auto *domains = dialog.findChild<QComboBox *>("cmb_domain");
        if (domains->findText(domain) < 0)
            domains->addItem(domain);
        domains->setCurrentText(domain);
        const PowerComm::Error noError;
        return QMetaObject::invokeMethod(&dialog, "onNameListReceived",
                                         Qt::DirectConnection,
                                         Q_ARG(QString, domain),
                                         Q_ARG(QStringList, names),
                                         Q_ARG(PowerComm::Error, noError));
    }
};

namespace {
QByteArray testTlv(quint8 tag, const QByteArray &data)
{
    return QByteArray(1, char(tag)) + QByteArray(1, char(data.size())) + data;
}

QByteArray testPacket(const QByteArray &data)
{
    QByteArray frame = QByteArray::fromHex("0300000002f080") + data;
    frame[2] = char(frame.size() >> 8);
    frame[3] = char(frame.size());
    return frame;
}

// 独立编码的 COTP CC + COSP ACCEPT/CPA/AARE/MMS Initiate 响应。
QByteArray testAssociationFrames()
{
    return QByteArray::fromHex("0300000b06d00001000200")
        + testPacket(QByteArray::fromHex("0e750506130100160102c16b3169a003800101a262a512300780010081025101300780010081025101614c304a020101a0456143a10706052b0a030001a203020100a305a103020100be2c282a020103a025a923800300fa00810105820105a4168001018103050000820c03fffffffffffffffffffff8"));
}

QByteArray testReadResponse(int invokeId, bool success = true, const QByteArray &data = {})
{
    const QByteArray mms = testTlv(0xA1,
        testTlv(0x02, QByteArray(1, char(invokeId)))
        + testTlv(0xA4, testTlv(0xA1, data.isEmpty()
            ? QByteArray::fromHex(success ? "830101" : "800103") : data)));
    return testPacket(QByteArray::fromHex("01000100") + testTlv(0x61,
        testTlv(0x30, QByteArray::fromHex("020103") + testTlv(0xA0, mms))));
}

// 使用短列表构造真实 MMS 响应，非末页省略 moreFollows，测试默认 TRUE。
QByteArray testNameListResponse(int invokeId, const QStringList &names, bool moreFollows)
{
    QByteArray identifiers;
    for (const QString &name : names)
        identifiers += testTlv(0x1A, name.toUtf8());
    const QByteArray data = testTlv(0xA0, identifiers)
        + (moreFollows ? QByteArray() : QByteArray::fromHex("810100"));
    const QByteArray mms = testTlv(0xA1,
        testTlv(0x02, QByteArray(1, char(invokeId))) + testTlv(0xA1, data));
    return testPacket(QByteArray::fromHex("01000100") + testTlv(0x61,
        testTlv(0x30, QByteArray::fromHex("020103") + testTlv(0xA0, mms))));
}
} // namespace

void Iec61850ClientDialogTest::paginatedVariableListFillsTable()
{
    // 从按钮发起域/变量查询，不直接注入回调；验证外部 Core 的跨 FC 分页能填表。
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    Iec61850ClientDialog dialog;
    dialog.findChild<QLineEdit *>("le_ip")->setText("127.0.0.1");
    dialog.findChild<QSpinBox *>("sp_port")->setValue(server.serverPort());
    dialog.findChild<QPushButton *>("btn_connect")->click();
    QTRY_VERIFY(server.hasPendingConnections());
    std::unique_ptr<QTcpSocket> peer(server.nextPendingConnection());
    peer->write(testAssociationFrames());
    auto *listDomains = dialog.findChild<QPushButton *>("btn_list_domains");
    auto *listVars = dialog.findChild<QPushButton *>("btn_list_vars");
    auto *domains = dialog.findChild<QComboBox *>("cmb_domain");
    auto *table = dialog.findChild<QTableWidget *>("table_vars");
    QTRY_VERIFY(listDomains->isEnabled());
    listDomains->click();
    peer->write(testNameListResponse(1, {"CG3501LD0"}, false));
    QTRY_COMPARE(domains->currentText(), QString("CG3501LD0"));
    QVERIFY(listVars->isEnabled());
    listVars->click();
    QVERIFY(!listVars->isEnabled());
    QVERIFY(!domains->isEnabled());

    const QStringList pages{"LLN0$CO$FunEna5$Cancel$ctlVal", "LLN0$BR$brcbRelayEna01$TrgOps"};
    for (int page = 0; page < pages.size(); ++page) {
        // 等待当前请求到达后清空，再验证收到响应后确实发出了下一页请求。
        QTRY_VERIFY(peer->bytesAvailable() > 0);
        peer->readAll();
        peer->write(testNameListResponse(page + 2, {pages.at(page)}, true));
        // TCP 可先到达上一请求或半包，不能把任意 bytesAvailable 当成完整续传。
        const QByteArray cursor = testTlv(0x82, pages.at(page).toUtf8());
        QTRY_COMPARE(peer->peek(peer->bytesAvailable()).right(cursor.size()), cursor);
        QCOMPARE(table->rowCount(), 0);
        QVERIFY(!listVars->isEnabled());
        QVERIFY(!domains->isEnabled());
    }
    peer->write(testNameListResponse(4, {}, false));
    QTRY_COMPARE(table->rowCount(), 2);
    QVERIFY(listVars->isEnabled());
    QVERIFY(domains->isEnabled());
    // 表格可自行排序，但两页变量必须完整保留；无需加载 SCD。
    QStringList actual;
    for (int row = 0; row < table->rowCount(); ++row)
        actual.append(table->item(row, 0)->text());
    QStringList expected = pages;
    actual.sort();
    expected.sort();
    QCOMPARE(actual, expected);
}

void Iec61850ClientDialogTest::utf8ReadDoesNotAbortBatch()
{
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    Iec61850ClientDialog dialog;
    dialog.findChild<QLineEdit *>("le_ip")->setText("127.0.0.1");
    dialog.findChild<QSpinBox *>("sp_port")->setValue(server.serverPort());
    dialog.findChild<QPushButton *>("btn_connect")->click();
    QTRY_VERIFY(server.hasPendingConnections());
    std::unique_ptr<QTcpSocket> peer(server.nextPendingConnection());
    peer->write(testAssociationFrames());
    auto *readAll = dialog.findChild<QPushButton *>("btn_read_all");
    QTRY_VERIFY(readAll->isEnabled());
    QVERIFY(loadVariables(dialog, "IEDLD", {"A", "B"}));
    readAll->click();
    const QString description = QStringLiteral("装置描述/型号");
    peer->write(testReadResponse(1, true, testTlv(0x90, description.toUtf8())));
    auto *table = dialog.findChild<QTableWidget *>("table_vars");
    QTRY_COMPARE(table->item(0, 6)->text(), description);
    QVERIFY(!readAll->isEnabled()); // MMSString 读取成功，批量队列必须继续。
    peer->write(testReadResponse(2));
    QTRY_COMPARE(table->item(1, 6)->text(), QString("true"));
    QTRY_VERIFY(readAll->isEnabled());
}

void Iec61850ClientDialogTest::batchReadLocksUntilLastResponse()
{
    // UI → 公共门面 → 本地 TCP 对端 → UI 的最小集成冒烟流程。
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    Iec61850ClientDialog dialog;
    dialog.findChild<QSpinBox *>("sp_port")->setValue(server.serverPort());
    QVERIFY(QMetaObject::invokeMethod(&dialog, "onConnect", Qt::DirectConnection));
    QTRY_VERIFY(server.hasPendingConnections());
    std::unique_ptr<QTcpSocket> peer(server.nextPendingConnection());
    peer->write(testAssociationFrames());
    auto *readAll = dialog.findChild<QPushButton *>("btn_read_all");
    auto *domains = dialog.findChild<QComboBox *>("cmb_domain");
    QTRY_VERIFY(readAll->isEnabled());
    QVERIFY(loadVariables(dialog, "IEDLD", {"A", "B"}));
    QVERIFY(QMetaObject::invokeMethod(&dialog, "onReadAll", Qt::DirectConnection));
    QVERIFY(!readAll->isEnabled());
    QVERIFY(!domains->isEnabled());
    auto *table = dialog.findChild<QTableWidget *>("table_vars");
    peer->write(testReadResponse(1));
    QTRY_COMPARE(table->item(0, 6)->text(), QString("true"));
    QVERIFY(!readAll->isEnabled());
    QVERIFY(!domains->isEnabled());
    peer->write(testReadResponse(2));
    QTRY_VERIFY(readAll->isEnabled());
    QVERIFY(domains->isEnabled());
    QCOMPARE(table->item(1, 6)->text(), QString("true"));

    // 第一项失败即停止队列并解锁，不能卡住或继续读取第二项。
    QVERIFY(QMetaObject::invokeMethod(&dialog, "onReadAll", Qt::DirectConnection));
    QVERIFY(!readAll->isEnabled());
    peer->write(testReadResponse(3, false));
    QTRY_VERIFY(readAll->isEnabled());
    QVERIFY(domains->isEnabled());

    // 批量过程中断线也要清掉队列和在途状态，不能继续发下一项。
    QVERIFY(QMetaObject::invokeMethod(&dialog, "onReadAll", Qt::DirectConnection));
    peer->abort();
    QTRY_VERIFY(dialog.findChild<QPushButton *>("btn_connect")->isEnabled());
    QCOMPARE(table->rowCount(), 0);
    QVERIFY(!readAll->isEnabled());
}

void Iec61850ClientDialogTest::oldDomainReadDoesNotUpdateNewTable()
{
    Iec61850ClientDialog dialog;
    QVERIFY(loadVariables(dialog, "old", {"sameName"}));
    QVERIFY(loadVariables(dialog, "new", {"sameName"}));
    const PowerComm::Error noError;
    const QVariant value(true);
    QVERIFY(QMetaObject::invokeMethod(&dialog, "onValueRead", Qt::DirectConnection,
        Q_ARG(QString, QString("old")), Q_ARG(QString, QString("sameName")),
        Q_ARG(QVariant, value), Q_ARG(PowerComm::Error, noError)));
    auto *table = dialog.findChild<QTableWidget *>("table_vars");
    QVERIFY(table->item(0, 6)->text().isEmpty());
}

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
    QMap<QString, QString> doiToDesc{{"PL1101LD0/GGIO1.Alm2", QStringLiteral("告警2")}};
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
    // 行 1：精确引用未命中，退化为 DOI 级描述（完整域/LN.DO）
    QCOMPARE(variables->item(1, 5)->text(), QStringLiteral("告警2"));
}

void Iec61850ClientDialogTest::scdDescriptionsStayWithinSourceIed()
{
    QTemporaryFile scd;
    QVERIFY(scd.open());
    const QByteArray xml =
        "<SCL><IED name='IA'><AccessPoint name='AP'><Server><LDevice inst='LD0'>"
        "<LN lnClass='GGIO' inst='1'><DOI name='Alm1' desc='Alpha'/></LN>"
        "</LDevice></Server></AccessPoint></IED>"
        "<IED name='IB'><AccessPoint name='AP'><Server><LDevice inst='LD0'>"
        "<LN lnClass='GGIO' inst='1'><DOI name='Alm1' desc='Beta'/></LN>"
        "</LDevice></Server></AccessPoint></IED></SCL>";
    QCOMPARE(scd.write(xml), qint64(xml.size()));
    scd.flush();
    const auto descriptions = PowerComm::Data::ScdParser::extractDoiDescsByDomain(scd.fileName());
    Iec61850ClientDialog dialog;
    // 先获取变量，再加载 SCD；既验证首次描述，也验证已有行的刷新。
    QVERIFY(loadVariables(dialog, "IBLD0", {"GGIO1$ST$Alm1$stVal"}));
    dialog.applyScdModel({{"IALD0", "IA"}, {"IBLD0", "IB"}}, {}, descriptions);
    auto *table = dialog.findChild<QTableWidget *>("table_vars");
    QCOMPARE(table->item(0, 5)->text(), QString("Beta"));
    QCOMPARE(table->item(0, 1)->text(), QString("IB"));
    QVERIFY(loadVariables(dialog, "IALD0", {"GGIO1$ST$Alm1$stVal"}));
    QCOMPARE(table->item(0, 5)->text(), QString("Alpha"));
    QVERIFY(loadVariables(dialog, "ICLD0", {"GGIO1$ST$Alm1$stVal"}));
    QVERIFY(table->item(0, 5)->text().isEmpty());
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

    // 单点 IEC 报告经真实 Core 解码再回填，RptID 不能冒充成员引用。
    QVector<Iec61850ReportItem> items;
    QString dataset;
    const QByteArray values = testTlv(0x8A, "PL1101LD0/LLN0$BR$brcbAlarm")
        + QByteArray::fromHex("840306040084020780")
        + testTlv(0x8A, "PL1101LD0/GGIO1$ST$Alm1") + QByteArray::fromHex("830101");
    const QByteArray pdu = testTlv(0xA3, testTlv(0xA0,
        testTlv(0xA1, testTlv(0x80, "RPT")) + testTlv(0xA0, values)));
    QVERIFY(Iec61850Client::decodeInformationReport(pdu, &dataset, &items));
    QVERIFY(QMetaObject::invokeMethod(&dialog, "onReportReceived",
                                      Qt::DirectConnection,
                                      Q_ARG(QString, dataset),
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

void Iec61850ClientDialogTest::reportsWithoutReferencesStillDisplayValues()
{
    Iec61850ClientDialog dialog;
    QVERIFY(loadVariables(dialog, "IEDLD", {"A"}));
    QVector<Iec61850ReportItem> values;
    Iec61850ReportItem value;
    value.value = QVariantList{true, qlonglong(-1)};
    value.ok = true;
    values.append(value);
    QVERIFY(QMetaObject::invokeMethod(&dialog, "onReportReceived", Qt::DirectConnection,
        Q_ARG(QString, QString("RPT")), Q_ARG(QVector<Iec61850ReportItem>, values)));
    auto *reports = dialog.findChild<QListWidget *>("lw_reports");
    QCOMPARE(reports->count(), 2);
    QVERIFY(reports->item(1)->text().contains("[true, -1]"));
    QVERIFY(reports->item(1)->text().contains(QStringLiteral("引用未知")));
    auto *table = dialog.findChild<QTableWidget *>("table_vars");
    QVERIFY(table->item(0, 6)->text().isEmpty()); // 不猜测归属、不回填。
}

QTEST_MAIN(Iec61850ClientDialogTest)
#include "iec61850clientdialogtest.moc"
