#include "tools/iec61850client/iec61850clientdialog.h"
#include "ui/theme/themestyle.h"

#include <QComboBox>
#include <QFrame>
#include <QGroupBox>
#include <QLineEdit>
#include <QLabel>
#include <QListWidget>
#include <QMouseEvent>
#include <QTableWidget>
#include <QTreeWidget>
#include <QTcpServer>
#include <QPushButton>
#include <QSettings>
#include <QSplitter>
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
    void initTestCase();
    void init();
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
    void redesignedWorkbenchExposesActions();
    void unifiedOperationPanelWritesTypedValues();
    void activityDrawerExpandsWithoutShrinkingWorkspace();
    void restoresConnectionSettings();
    void liveConnectionWhenConfigured();
    void applicationThemesKeepWorkbenchVisible();
    void onlineModelCachesAllDomains();
    void reportAndControlActionsSendMmsWrites();
    void normalSboControlUsesRead();
    void rendersReferenceState();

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

QByteArray testWriteResponse(int invokeId, bool success = true)
{
    const QByteArray mms = testTlv(0xA1,
        testTlv(0x02, QByteArray(1, char(invokeId)))
        + testTlv(0xA5, success ? QByteArray::fromHex("8100")
                                : QByteArray::fromHex("800103")));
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

void Iec61850ClientDialogTest::initTestCase()
{
    // 正式程序在 main 中配置组织名；测试进程也需配置，QSettings 才使用稳定作用域。
    QCoreApplication::setOrganizationName(QStringLiteral("Wiscom System"));
    QCoreApplication::setApplicationName(QStringLiteral("pmg_iec61850clientdialog_test"));
}

void Iec61850ClientDialogTest::init()
{
    // 每个用例从自动本地地址和 .ui 默认端点开始，避免连接参数跨用例持久化。
    QSettings().remove(QStringLiteral("Iec61850Client"));
}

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
    QStringList expected;
    for (QString name : pages)
        expected.append(name.replace('$', '.'));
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
    QTRY_COMPARE(table->item(1, 6)->text(), QString("TRUE"));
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
    QTRY_COMPARE(table->item(0, 6)->text(), QString("TRUE"));
    QVERIFY(!readAll->isEnabled());
    QVERIFY(!domains->isEnabled());
    peer->write(testReadResponse(2));
    QTRY_VERIFY(readAll->isEnabled());
    QVERIFY(domains->isEnabled());
    QCOMPARE(table->item(1, 6)->text(), QString("TRUE"));

    // 第一项不可读时必须继续第二项，避免 CO/RP/BR 成员阻断后续 ST/MX 数据。
    QVERIFY(QMetaObject::invokeMethod(&dialog, "onReadAll", Qt::DirectConnection));
    QVERIFY(!readAll->isEnabled());
    peer->write(testReadResponse(3, false));
    QTest::qWait(20);
    QVERIFY(!readAll->isEnabled());
    QVERIFY(!domains->isEnabled());
    peer->write(testReadResponse(4));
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
    QCOMPARE(variables->item(0, 0)->text(), QString("GGIO1.ST.Alm1"));
    QCOMPARE(variables->item(0, 0)->data(Qt::UserRole).toString(),
             QString("GGIO1$ST$Alm1"));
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
    Iec61850ReportMetadata metadata;
    const QByteArray values = testTlv(0x8A, "PL1101LD0/LLN0$BR$brcbAlarm")
        + QByteArray::fromHex("840306040084020780")
        + testTlv(0x8A, "PL1101LD0/GGIO1$ST$Alm1") + QByteArray::fromHex("830101");
    const QByteArray pdu = testTlv(0xA3, testTlv(0xA0,
        testTlv(0xA1, testTlv(0x80, "RPT")) + testTlv(0xA0, values)));
    QVERIFY(Iec61850Client::decodeInformationReport(pdu, &dataset, &items, &metadata));
    QVERIFY(QMetaObject::invokeMethod(&dialog, "onReportReceived",
                                      Qt::DirectConnection,
                                      Q_ARG(QString, dataset),
                                      Q_ARG(QVector<Iec61850ReportItem>, items),
                                      Q_ARG(Iec61850ReportMetadata, metadata)));

    QCOMPARE(variables->item(0, 6)->text(), QString("TRUE"));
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
    QCOMPARE(variables->item(0, 0)->text(), QString("MMXU1.MX.TotW"));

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
    const Iec61850ReportMetadata metadata;
    QVERIFY(QMetaObject::invokeMethod(&dialog, "onReportReceived", Qt::DirectConnection,
        Q_ARG(QString, QString("RPT")), Q_ARG(QVector<Iec61850ReportItem>, values),
        Q_ARG(Iec61850ReportMetadata, metadata)));
    auto *reports = dialog.findChild<QListWidget *>("lw_reports");
    QCOMPARE(reports->count(), 2);
    QVERIFY(reports->item(1)->text().contains("[TRUE, -1]"));
    QVERIFY(reports->item(1)->text().contains(QStringLiteral("引用未知")));
    auto *table = dialog.findChild<QTableWidget *>("table_vars");
    QVERIFY(table->item(0, 6)->text().isEmpty()); // 不猜测归属、不回填。
}

void Iec61850ClientDialogTest::redesignedWorkbenchExposesActions()
{
    Iec61850ClientDialog dialog;
    // 独立工具由系统标题栏提供窗口操作，并继承 QApplication 的主题样式。
    QVERIFY(!dialog.windowFlags().testFlag(Qt::FramelessWindowHint));
    QVERIFY(dialog.windowFlags().testFlag(Qt::WindowSystemMenuHint));
    QVERIFY(dialog.windowFlags().testFlag(Qt::WindowMinimizeButtonHint));
    QVERIFY(dialog.windowFlags().testFlag(Qt::WindowMaximizeButtonHint));
    QVERIFY(dialog.windowFlags().testFlag(Qt::WindowCloseButtonHint));
    QVERIFY(!dialog.windowFlags().testFlag(Qt::WindowContextHelpButtonHint));
    QVERIFY(dialog.styleSheet().isEmpty());
    QVERIFY(dialog.findChild<QComboBox *>("cmb_local_ip"));
    QVERIFY(dialog.findChild<QPushButton *>("btn_read_model"));
    QVERIFY(dialog.findChild<QPushButton *>("btn_subscribe_reports"));
    QVERIFY(dialog.findChild<QPushButton *>("btn_gi"));
    QVERIFY(dialog.findChild<QPushButton *>("btn_export_logs"));
    QVERIFY(dialog.findChild<QPushButton *>("btn_control_select"));
    QVERIFY(dialog.findChild<QPushButton *>("btn_control_operate"));
    QVERIFY(dialog.findChild<QPushButton *>("btn_control_cancel"));
    QVERIFY(dialog.findChild<QGroupBox *>("grp_operation"));
    QVERIFY(dialog.findChild<QComboBox *>("cmb_operation_value"));
    QVERIFY(dialog.findChild<QLabel *>("lbl_operation_target"));
    QVERIFY(dialog.findChild<QLabel *>("lbl_operation_control"));
    QVERIFY(!dialog.findChild<QGroupBox *>("grp_write"));
    QVERIFY(!dialog.findChild<QGroupBox *>("grp_control"));
    QVERIFY(dialog.findChild<QTreeWidget *>("tree_model"));
    QCOMPARE(dialog.findChild<QComboBox *>("cmb_local_ip")->itemData(0).toString(),
             QString());
    dialog.resize(1280, 720);
    dialog.show();
    QTest::qWait(20);
    auto *exportButton = dialog.findChild<QPushButton *>("btn_export_logs");
    const QPoint exportRight = exportButton->mapTo(&dialog,
        QPoint(exportButton->width(), exportButton->height() / 2));
    QVERIFY(exportRight.x() <= dialog.width() - 8);
    QVERIFY(!dialog.findChild<QPushButton *>("btn_close"));
}

void Iec61850ClientDialogTest::unifiedOperationPanelWritesTypedValues()
{
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    Iec61850ClientDialog dialog;
    dialog.findChild<QSpinBox *>("sp_port")->setValue(server.serverPort());
    dialog.findChild<QPushButton *>("btn_connect")->click();
    QTRY_VERIFY(server.hasPendingConnections());
    std::unique_ptr<QTcpSocket> peer(server.nextPendingConnection());
    peer->write(testAssociationFrames());
    QTRY_VERIFY(dialog.findChild<QPushButton *>("btn_read_model")->isEnabled());
    QTRY_VERIFY(peer->bytesAvailable() > 0);
    peer->readAll();

    QVERIFY(loadVariables(dialog, "IEDLD", {"GGIO1$SP$Set$setVal"}));
    auto *value = dialog.findChild<QComboBox *>("cmb_operation_value");
    auto *write = dialog.findChild<QPushButton *>("btn_write");
    QVERIFY(value->isEditable());

    // 自由输入整数时自动选择 INT32 MMS 编码。
    value->setEditText(QStringLiteral("42"));
    QTRY_VERIFY(write->isEnabled());
    write->click();
    QTRY_VERIFY(peer->bytesAvailable() > 0);
    QByteArray frame = peer->readAll();
    QVERIFY(frame.contains("GGIO1$SP$Set$setVal"));
    QVERIFY(frame.contains(QByteArray::fromHex("85040000002a")));
    peer->write(testWriteResponse(1));
    QTRY_VERIFY(write->isEnabled());

    // 预置遥控值也可直接作为布尔写值，与原型保持一个入口。
    value->setCurrentIndex(0);
    write->click();
    QTRY_VERIFY(peer->bytesAvailable() > 0);
    frame = peer->readAll();
    QVERIFY(frame.contains(QByteArray::fromHex("830101")));
    peer->write(testWriteResponse(2));
    QTRY_VERIFY(write->isEnabled());
}

void Iec61850ClientDialogTest::activityDrawerExpandsWithoutShrinkingWorkspace()
{
    Iec61850ClientDialog dialog;
    dialog.resize(1280, 720);
    dialog.show();
    QTest::qWait(20);

    auto *host = dialog.findChild<QWidget *>("w_main_activity");
    auto *workspace = dialog.findChild<QSplitter *>("sp_workspace");
    auto *activity = dialog.findChild<QSplitter *>("sp_activity");
    auto *grip = dialog.findChild<QFrame *>("frm_activity_grip");
    QVERIFY(host);
    QVERIFY(workspace);
    QVERIFY(activity);
    QVERIFY(grip);
    QCOMPARE(workspace->parentWidget(), host);
    QCOMPARE(activity->parentWidget(), host);
    QCOMPARE(grip->parentWidget(), host);

    const QRect initialWorkspace = workspace->geometry();
    const int initialActivityHeight = activity->height();
    const QPoint localStart = grip->rect().center();
    const QPoint globalStart = grip->mapToGlobal(localStart);
    const QPoint globalMoved = globalStart - QPoint(0, 140);
    const QPoint localMoved = grip->mapFromGlobal(globalMoved);

    QMouseEvent press(QEvent::MouseButtonPress, QPointF(localStart),
                      QPointF(globalStart), Qt::LeftButton, Qt::LeftButton,
                      Qt::NoModifier);
    QApplication::sendEvent(grip, &press);
    QMouseEvent move(QEvent::MouseMove, QPointF(localMoved), QPointF(globalMoved),
                     Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(grip, &move);
    QMouseEvent release(QEvent::MouseButtonRelease, QPointF(localMoved),
                        QPointF(globalMoved), Qt::LeftButton, Qt::NoButton,
                        Qt::NoModifier);
    QApplication::sendEvent(grip, &release);

    // 向上拖动增加的高度覆盖在工作区上，不触发上方重排。
    QCOMPARE(workspace->geometry(), initialWorkspace);
    const QString drawerGeometry = QStringLiteral(
        "host=%1, workspace=%2, activity=%3->%4")
        .arg(host->height()).arg(workspace->height())
        .arg(initialActivityHeight).arg(activity->height());
    QVERIFY2(activity->height() >= initialActivityHeight + 130,
             qPrintable(drawerGeometry));
    QVERIFY(activity->geometry().intersects(workspace->geometry()));
    const QString screenshotPath = qEnvironmentVariable(
        "PMG_IEC61850_DRAWER_SCREENSHOT");
    if (!screenshotPath.isEmpty())
        QVERIFY2(dialog.grab().save(screenshotPath), qPrintable(screenshotPath));

    QMouseEvent doubleClick(QEvent::MouseButtonDblClick, QPointF(localStart),
                            QPointF(globalStart), Qt::LeftButton, Qt::LeftButton,
                            Qt::NoModifier);
    QApplication::sendEvent(grip, &doubleClick);
    QCOMPARE(activity->height(), initialActivityHeight);
    QCOMPARE(workspace->geometry(), initialWorkspace);
}

void Iec61850ClientDialogTest::restoresConnectionSettings()
{
    QSettings settings;
    settings.beginGroup(QStringLiteral("Iec61850Client"));
    settings.setValue(QStringLiteral("targetIp"), QStringLiteral("192.0.2.10"));
    settings.setValue(QStringLiteral("targetPort"), 8102);
    settings.setValue(QStringLiteral("localIp"), QStringLiteral("192.0.2.20"));
    settings.endGroup();
    settings.sync();

    Iec61850ClientDialog dialog;
    QCOMPARE(dialog.findChild<QLineEdit *>("le_ip")->text(),
             QStringLiteral("192.0.2.10"));
    QCOMPARE(dialog.findChild<QSpinBox *>("sp_port")->value(), 8102);
    // 已离线或已删除的网卡地址不能继续强制绑定，应安全回到自动路由。
    QCOMPARE(dialog.findChild<QComboBox *>("cmb_local_ip")->currentData().toString(),
             QString());
}

void Iec61850ClientDialogTest::liveConnectionWhenConfigured()
{
    // 默认跳过；现场联调通过环境变量验证“连接按钮 → 门面 → 真实 IED”的完整路径。
    const QString host = QString::fromLocal8Bit(qgetenv("PMG_IEC61850_TEST_HOST"));
    if (host.isEmpty())
        QSKIP("PMG_IEC61850_TEST_HOST is not configured");
    bool portOk = false;
    const int port = QString::fromLatin1(qgetenv("PMG_IEC61850_TEST_PORT")).toInt(&portOk);

    Iec61850ClientDialog dialog;
    dialog.findChild<QLineEdit *>("le_ip")->setText(host);
    dialog.findChild<QSpinBox *>("sp_port")->setValue(portOk ? port : 102);
    dialog.findChild<QComboBox *>("cmb_local_ip")->setCurrentIndex(0);
    dialog.findChild<QPushButton *>("btn_connect")->click();
    QTRY_VERIFY_WITH_TIMEOUT(
        dialog.findChild<QPushButton *>("btn_read_model")->isEnabled(), 12000);
    dialog.findChild<QPushButton *>("btn_disconnect")->click();
}

void Iec61850ClientDialogTest::applicationThemesKeepWorkbenchVisible()
{
    const QString originalStyle = qApp->styleSheet();
    const QPalette originalPalette = qApp->palette();
    for (const AppTheme theme : {AppTheme::Standard, AppTheme::Light, AppTheme::Dark}) {
        QString error;
        const auto style = loadThemeStyle(theme, &error);
        QVERIFY2(style.has_value(), qPrintable(error));
        qApp->setPalette(style->palette);
        qApp->setStyleSheet(style->styleSheet);

        Iec61850ClientDialog dialog;
        dialog.resize(1280, 720);
        dialog.show();
        QTest::qWait(20);
        for (const char *name : {"btn_connect", "btn_read_model", "btn_read",
                                 "btn_subscribe_reports", "btn_gi", "btn_export_logs"}) {
            auto *button = dialog.findChild<QPushButton *>(name);
            QVERIFY(button);
            QVERIFY2(button->isVisible(), name);
            const QRect buttonRect(button->mapTo(&dialog, QPoint()), button->size());
            QVERIFY2(dialog.rect().contains(buttonRect), name);
        }
        QVERIFY(loadVariables(dialog, "IEDLD", {"GGIO1$ST$Ind1$stVal"}));
        const PowerComm::Error noError;
        QVERIFY(QMetaObject::invokeMethod(&dialog, "onValueRead", Qt::DirectConnection,
            Q_ARG(QString, QString("IEDLD")),
            Q_ARG(QString, QString("GGIO1$ST$Ind1$stVal")),
            Q_ARG(QVariant, QVariant(true)), Q_ARG(PowerComm::Error, noError)));
        QLabel semanticProbe;
        semanticProbe.setProperty("state", "success");
        semanticProbe.ensurePolished();
        auto *table = dialog.findChild<QTableWidget *>("table_vars");
        QCOMPARE(table->item(0, 6)->foreground().color(),
                 semanticProbe.palette().color(QPalette::WindowText));
    }
    qApp->setPalette(originalPalette);
    qApp->setStyleSheet(originalStyle);
}

void Iec61850ClientDialogTest::onlineModelCachesAllDomains()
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
    auto *readModel = dialog.findChild<QPushButton *>("btn_read_model");
    QTRY_VERIFY(readModel->isEnabled());
    QTRY_VERIFY(peer->bytesAvailable() > 0);
    peer->readAll();

    readModel->click();
    QTRY_VERIFY(peer->bytesAvailable() > 0);
    peer->readAll();
    peer->write(testNameListResponse(1, {"IED1LD0", "IED2LD0"}, false));

    QTRY_VERIFY(peer->bytesAvailable() > 0);
    peer->readAll();
    peer->write(testNameListResponse(2, {"GGIO1$ST$Ind1$stVal"}, false));
    QTRY_VERIFY(peer->bytesAvailable() > 0);
    peer->readAll();
    peer->write(testNameListResponse(3, {"MMXU1$MX$A$mag$f"}, false));

    QTRY_VERIFY(readModel->isEnabled());
    auto *domains = dialog.findChild<QComboBox *>("cmb_domain");
    auto *table = dialog.findChild<QTableWidget *>("table_vars");
    auto *tree = dialog.findChild<QTreeWidget *>("tree_model");
    QCOMPARE(domains->count(), 2);
    QCOMPARE(table->rowCount(), 1);
    QCOMPARE(table->item(0, 0)->data(Qt::UserRole).toString(),
             QString("GGIO1$ST$Ind1$stVal"));
    QVERIFY(tree->topLevelItemCount() >= 2);

    domains->setCurrentText("IED2LD0");
    QCOMPARE(table->rowCount(), 1);
    QCOMPARE(table->item(0, 0)->data(Qt::UserRole).toString(),
             QString("MMXU1$MX$A$mag$f"));
}

void Iec61850ClientDialogTest::reportAndControlActionsSendMmsWrites()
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
    QTRY_VERIFY(dialog.findChild<QPushButton *>("btn_read_model")->isEnabled());
    QTRY_VERIFY(peer->bytesAvailable() > 0);
    peer->readAll();

    const QStringList names{
        "LLN0$BR$brcb01$RptEna", "LLN0$BR$brcb01$ResvTms",
        "LLN0$BR$brcb01$GI",
        "LLN0$BR$brcb01$DatSet", "XCBR1$ST$Pos$stVal",
        "XCBR1$CO$Pos$SBOw", "XCBR1$CO$Pos$Oper", "XCBR1$CO$Pos$Cancel"};
    QVERIFY(loadVariables(dialog, "IEDLD", names));

    auto *subscribe = dialog.findChild<QPushButton *>("btn_subscribe_reports");
    auto *gi = dialog.findChild<QPushButton *>("btn_gi");
    auto *rcb = dialog.findChild<QComboBox *>("cmb_rcb");
    QCOMPARE(rcb->currentText(), QString("LLN0$BR$brcb01"));
    QVERIFY(subscribe->isEnabled());
    subscribe->click();
    QTRY_VERIFY(peer->bytesAvailable() > 0);
    QVERIFY(peer->readAll().contains("LLN0$BR$brcb01$ResvTms"));
    peer->write(testWriteResponse(1));
    QTRY_VERIFY(peer->bytesAvailable() > 0);
    QVERIFY(peer->readAll().contains("LLN0$BR$brcb01$RptEna"));
    peer->write(testWriteResponse(2));
    QTRY_VERIFY(gi->isEnabled());
    QVERIFY(subscribe->isChecked());

    gi->click();
    QTRY_VERIFY(peer->bytesAvailable() > 0);
    QVERIFY(peer->readAll().contains("LLN0$BR$brcb01$GI"));
    peer->write(testWriteResponse(3));
    QTRY_VERIFY(subscribe->isEnabled());

    auto *table = dialog.findChild<QTableWidget *>("table_vars");
    int statusRow = -1;
    for (int row = 0; row < table->rowCount(); ++row) {
        if (table->item(row, 0)->data(Qt::UserRole).toString()
            == QLatin1String("XCBR1$ST$Pos$stVal")) {
            statusRow = row;
            break;
        }
    }
    QVERIFY(statusRow >= 0);
    table->setCurrentCell(statusRow, 0);
    auto *writeTarget = dialog.findChild<QLabel *>("lbl_operation_target");
    auto *operationValue = dialog.findChild<QComboBox *>("cmb_operation_value");
    auto *writeButton = dialog.findChild<QPushButton *>("btn_write");
    QVERIFY(writeTarget->text().contains("XCBR1.ST.Pos.stVal"));
    QVERIFY(operationValue->isEnabled());
    QVERIFY(writeButton->isEnabled());

    auto *select = dialog.findChild<QPushButton *>("btn_control_select");
    auto *operate = dialog.findChild<QPushButton *>("btn_control_operate");
    auto *controlValue = operationValue;
    auto *controlState = dialog.findChild<QLabel *>("lbl_operation_control");
    QVERIFY(controlState->text().contains("XCBR1.CO.Pos"));
    QVERIFY(controlState->text().contains("Select"));
    QVERIFY(controlState->text().contains("SBOw"));
    QVERIFY(select->isEnabled());
    QVERIFY(!operate->isEnabled());

    select->click();
    QTRY_VERIFY(peer->bytesAvailable() > 0);
    QByteArray controlFrame = peer->readAll();
    QVERIFY(controlFrame.contains("XCBR1$CO$Pos$SBOw"));
    QVERIFY(controlFrame.contains(QByteArray::fromHex("a2")));
    peer->write(testWriteResponse(4));
    QTRY_VERIFY(operate->isEnabled());
    QTRY_VERIFY(controlState->text().contains(QStringLiteral("已 Select")));
    QVERIFY(!controlValue->isEnabled());

    // 即使代码侧改变下拉索引，Operate 也必须使用 Select 时缓存的 TRUE 命令。
    controlValue->setCurrentIndex(1);
    operate->click();
    QTRY_VERIFY(peer->bytesAvailable() > 0);
    controlFrame = peer->readAll();
    QVERIFY(controlFrame.contains("XCBR1$CO$Pos$Oper"));
    QVERIFY(controlFrame.contains(QByteArray::fromHex("830101a2")));
    peer->write(testWriteResponse(5, false));
    QTRY_VERIFY(operate->isEnabled());
    QVERIFY(!controlValue->isEnabled());

    // Operate 失败保留原 Select，重试仍发送 Select 时缓存的 TRUE。
    operate->click();
    QTRY_VERIFY(peer->bytesAvailable() > 0);
    controlFrame = peer->readAll();
    QVERIFY(controlFrame.contains(QByteArray::fromHex("830101a2")));
    peer->write(testWriteResponse(6));
    QTRY_VERIFY(controlValue->isEnabled());
    QVERIFY(!operate->isEnabled());
    QVERIFY(writeButton->isEnabled());
    QVERIFY(controlState->text().contains("Select"));
}

void Iec61850ClientDialogTest::normalSboControlUsesRead()
{
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    Iec61850ClientDialog dialog;
    dialog.findChild<QSpinBox *>("sp_port")->setValue(server.serverPort());
    dialog.findChild<QPushButton *>("btn_connect")->click();
    QTRY_VERIFY(server.hasPendingConnections());
    std::unique_ptr<QTcpSocket> peer(server.nextPendingConnection());
    peer->write(testAssociationFrames());
    QTRY_VERIFY(dialog.findChild<QPushButton *>("btn_read_model")->isEnabled());
    QTRY_VERIFY(peer->bytesAvailable() > 0);
    peer->readAll();

    QVERIFY(loadVariables(dialog, "IEDLD",
        {"XCBR1$ST$Pos$stVal", "XCBR1$CO$Pos$SBO",
         "XCBR1$CO$Pos$Oper", "XCBR1$CO$Pos$Cancel"}));
    auto *table = dialog.findChild<QTableWidget *>("table_vars");
    for (int row = 0; row < table->rowCount(); ++row) {
        if (table->item(row, 0)->data(Qt::UserRole).toString()
            == QLatin1String("XCBR1$ST$Pos$stVal")) {
            table->setCurrentCell(row, 0);
            break;
        }
    }
    auto *select = dialog.findChild<QPushButton *>("btn_control_select");
    auto *operate = dialog.findChild<QPushButton *>("btn_control_operate");
    QVERIFY(select->isEnabled());
    select->click();
    QTRY_VERIFY(peer->bytesAvailable() > 0);
    const QByteArray frame = peer->readAll();
    QVERIFY(frame.contains("XCBR1$CO$Pos$SBO"));
    QVERIFY(!frame.contains("XCBR1$CO$Pos$SBOw"));
    peer->write(testReadResponse(1, true,
        testTlv(0x8A, "IEDLD/XCBR1$CO$Pos")));
    QTRY_VERIFY(operate->isEnabled());
}

void Iec61850ClientDialogTest::rendersReferenceState()
{
    // 截图按主程序实际应用主题渲染，不使用 Qt 测试进程的原生经典风格。
    const QString originalStyle = qApp->styleSheet();
    const QPalette originalPalette = qApp->palette();
    QString themeError;
    const auto theme = loadThemeStyle(AppTheme::Light, &themeError);
    QVERIFY2(theme.has_value(), qPrintable(themeError));
    qApp->setPalette(theme->palette);
    qApp->setStyleSheet(theme->styleSheet);

    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    Iec61850ClientDialog dialog;
    dialog.findChild<QLineEdit *>("le_ip")->setText("192.168.1.100");
    dialog.findChild<QSpinBox *>("sp_port")->setValue(server.serverPort());
    // 实际连接仍走回环对端，展示端点在连接建立后改成参考图地址。
    dialog.findChild<QLineEdit *>("le_ip")->setText("127.0.0.1");
    dialog.findChild<QPushButton *>("btn_connect")->click();
    QTRY_VERIFY(server.hasPendingConnections());
    std::unique_ptr<QTcpSocket> peer(server.nextPendingConnection());
    peer->write(testAssociationFrames());
    QTRY_VERIFY(dialog.findChild<QPushButton *>("btn_read_model")->isEnabled());
    dialog.findChild<QLineEdit *>("le_ip")->setText("192.168.1.100");

    dialog.applyScdModel({{"IED_110kV_Bay1LD0", "IED_110kV_Bay1"}},
                         {{"IED_110kV_Bay1LD0/XCBR1$ST$Pos$stVal", QStringLiteral("断路器位置")},
                          {"IED_110kV_Bay1LD0/MMXU1$MX$A$phsA$cVal$mag$f", QStringLiteral("A相电流")},
                          {"IED_110kV_Bay1LD0/GGIO1$ST$Ind1$stVal", QStringLiteral("开入状态")}},
                         {});
    const QString domain = QStringLiteral("IED_110kV_Bay1LD0");
    const QStringList names{
        "XCBR1$ST$Pos$stVal", "XCBR1$ST$Pos$q", "XCBR1$ST$Pos$t",
        "XCBR1$CO$Pos$SBOw", "XCBR1$CO$Pos$Oper", "XCBR1$CO$Pos$Cancel",
        "MMXU1$MX$A$phsA$cVal$mag$f", "MMXU1$MX$A$phsA$cVal$q",
        "GGIO1$ST$Ind1$stVal", "GGIO1$ST$Ind1$q",
        "LLN0$BR$brcbXCBR$RptEna", "LLN0$BR$brcbXCBR$DatSet",
        "LLN0$BR$brcbXCBR$BufTm", "LLN0$BR$brcbXCBR$IntgPd",
        "LLN0$BR$brcbXCBR$SqNum", "LLN0$BR$brcbXCBR$GI"};
    QVERIFY(loadVariables(dialog, domain, names));
    const auto injectValue = [&dialog, &domain](const QString &name, const QVariant &value) {
        const PowerComm::Error noError;
        return QMetaObject::invokeMethod(&dialog, "onValueRead", Qt::DirectConnection,
            Q_ARG(QString, domain), Q_ARG(QString, name), Q_ARG(QVariant, value),
            Q_ARG(PowerComm::Error, noError));
    };
    QVERIFY(injectValue("XCBR1$ST$Pos$stVal", true));
    QVERIFY(injectValue("XCBR1$ST$Pos$q", QStringLiteral("0x0000")));
    QVERIFY(injectValue("XCBR1$ST$Pos$t", QDateTime::currentDateTime()));
    QVERIFY(injectValue("MMXU1$MX$A$phsA$cVal$mag$f", 220.35));
    QVERIFY(injectValue("MMXU1$MX$A$phsA$cVal$q", QStringLiteral("0x0000")));
    QVERIFY(injectValue("GGIO1$ST$Ind1$stVal", false));
    QVERIFY(injectValue("LLN0$BR$brcbXCBR$RptEna", true));
    QVERIFY(injectValue("LLN0$BR$brcbXCBR$DatSet", QStringLiteral("DS_XCBR")));
    QVERIFY(injectValue("LLN0$BR$brcbXCBR$BufTm", 100));
    QVERIFY(injectValue("LLN0$BR$brcbXCBR$IntgPd", 1000));
    QVERIFY(injectValue("LLN0$BR$brcbXCBR$SqNum", 123));

    QVector<Iec61850ReportItem> items;
    items.append({domain + QStringLiteral("/XCBR1$ST$Pos$stVal"), true, true});
    items.append({domain + QStringLiteral("/MMXU1$MX$A$phsA$cVal$mag$f"), 220.35, true});
    Iec61850ReportMetadata metadata;
    metadata.reportId = QStringLiteral("LLN0$BR$brcbXCBR");
    metadata.hasSequenceNumber = true;
    metadata.sequenceNumber = 124;
    metadata.hasEntryTime = true;
    metadata.entryTime = QDateTime::currentDateTime();
    QVERIFY(QMetaObject::invokeMethod(&dialog, "onReportReceived", Qt::DirectConnection,
        Q_ARG(QString, QString("DS_XCBR")),
        Q_ARG(QVector<Iec61850ReportItem>, items),
        Q_ARG(Iec61850ReportMetadata, metadata)));

    auto *tree = dialog.findChild<QTreeWidget *>("tree_model");
    tree->expandAll();
    auto *table = dialog.findChild<QTableWidget *>("table_vars");
    for (int row = 0; row < table->rowCount(); ++row) {
        if (table->item(row, 0)->data(Qt::UserRole).toString()
            == QLatin1String("XCBR1$ST$Pos$stVal")) {
            table->setCurrentCell(row, 0);
            break;
        }
    }
    dialog.resize(1672, 887);
    dialog.show();
    QTest::qWait(80);
    QCOMPARE(dialog.size(), QSize(1672, 887));
    const QString screenshotPath = qEnvironmentVariable("PMG_IEC61850_SCREENSHOT");
    if (!screenshotPath.isEmpty())
        QVERIFY2(dialog.grab().save(screenshotPath), qPrintable(screenshotPath));
    qApp->setPalette(originalPalette);
    qApp->setStyleSheet(originalStyle);
}

QTEST_MAIN(Iec61850ClientDialogTest)
#include "iec61850clientdialogtest.moc"
