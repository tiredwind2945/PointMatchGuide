#include "test/projectdata/qmlimportfixture.h"
#include "store/configuration/channelconfigstore.h"
#include "ui/qml/states/importpagestate.h"
#include "ui/qml/states/networkpagestate.h"
#include "ui/qml/states/workflowstate.h"
#include "ui/qml/states/masterstationmonitor.h"
#include "ui/qml/states/preacceptancestate.h"
#include "ui/qml/states/masterstationpointmatchstate.h"
#include <QClipboard>
#include <QDir>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlExpression>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QPointer>
#include <QMetaProperty>
#include <QAbstractItemModel>
#include <QAbstractItemModelTester>
#include <QScopeGuard>
#include <QStandardPaths>
#include <QTcpServer>

namespace {
QQuickItem *find(QQuickItem *root, const QString &name)
{
    if (root->objectName() == name) return root;
    for (auto *child : root->childItems())
        if (auto *item = find(child, name)) return item;
    return nullptr;
}

struct NetworkInputPage
{
    ProjectFixture fixture;
    ImportPageState imports;
    WorkflowState workflow;
    QList<QQmlError> warnings;
    QQmlApplicationEngine engine;
    NetworkPageState *network = nullptr;
    QQuickWindow *window = nullptr;

    bool open(const QString &mode, int width = 1800, int height = 1000, const QStringList &savedIeds = {}, int iedCount = 2)
    {
        if (!fixture.init()) return false;
        if (iedCount == 2) {
            if (!fixture.importScd()) return false;
        } else {
            QFile source(fixture.scd()); if (!source.open(QIODevice::ReadOnly)) return false;
            auto xml = source.readAll();
            const auto begin = xml.indexOf("<IED name=\"IED2\">");
            const auto end = xml.indexOf("</IED>", begin);
            if (begin < 0 || end < 0) return false;
            const auto templateIed = xml.mid(begin, end + 6 - begin);
            QByteArray additionalIeds;
            for (int index = 3; index <= iedCount; ++index) {
                auto ied = templateIed;
                ied.replace("name=\"IED2\"", "name=\"IED" + QByteArray::number(index) + "\"");
                additionalIeds.append(ied);
            }
            xml.insert(xml.indexOf("<DataTypeTemplates>"), additionalIeds);
            const auto preview = EngineeringImportTask::prepare(fixture.directory.path(), fixture.write("manyieds.scd", xml), 1);
            if (!preview.isValid() || preview.ieds.size() != iedCount) return false;
            QVector<int> selected; for (int index = 0; index < iedCount; ++index) selected.append(index);
            if (!EngineeringImportTask::commit(preview.prepared, selected, {}).committed) return false;
        }
        ProjectStore files; files.setDatabase(fixture.db);
        if (files.saveProjectFile(2, "1", "points.rcd", fixture.rcd()) <= 0
            || files.saveProjectFile(4, "1", "master.xlsx", fixture.master()) <= 0) return false;
        ChannelConfigStore store;
        store.setDatabase(fixture.db); store.createTables();
        QSqlQuery query(fixture.db);
        query.prepare("UPDATE project SET point_match_mode=?"); query.addBindValue(mode);
        if (!query.exec()) return false;
        if (!query.exec("UPDATE ied SET ip='192.0.2.'||(id+10),ip_b='198.51.100.'||(id+10)")) return false;
        if (!savedIeds.isEmpty()) {
            auto saved = ChannelConfigRepository::read(fixture.directory.path());
            if (!saved.error.isEmpty()) return false;
            saved.server.selectedIeds = savedIeds;
            if (!ChannelConfigRepository::save(fixture.directory.path(), saved.client, saved.server, true).isEmpty()) return false;
        }
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        network = qobject_cast<NetworkPageState *>(imports.network());
        if (!network || !QTest::qWaitFor([&] { return network->ready() && !imports.busy(); })) return false;
        if (network->channel104Supported()) network->setChannel(0, true, "");
        if (network->serverSupported()) {
            network->setField("sync", false);
            network->setField("ip", "192.0.2.10"); network->setField("mask", "255.255.255.0");
            network->setField("ipB", "198.51.100.10"); network->setField("maskB", "255.255.255.0");
            network->setField("sntpIp", "");
            network->setReceiver(0, "ip", ""); network->setReceiver(0, "ipB", "");
        }
        workflow.setNavigation(imports.workflowNavigation()); workflow.setCurrentPage(2);
        QObject::connect(&engine, &QQmlApplicationEngine::warnings, &engine,
                         [&](const QList<QQmlError> &items) { warnings += items; });
        engine.setInitialProperties({{"imports", QVariant::fromValue(&imports)},
                                     {"workflow", QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml"));
        if (engine.rootObjects().isEmpty()) return false;
        window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        if (!window) return false;
        window->resize(width, height);
        return QTest::qWaitFor([&] { return item("scv_network_page") && item("scv_network_page")->height() > 0; });
    }

    QQuickItem *item(const QString &name) const { return find(window->contentItem(), name); }

    bool reveal(QQuickItem *input)
    {
        if (!input || !input->isVisible()) return false;
        QCoreApplication::processEvents();
        // Inner forms and the narrow page each have their own scrolling viewport.
        for (auto *ancestor = input->parentItem(); ancestor; ancestor = ancestor->parentItem()) {
            if (ancestor->metaObject()->indexOfProperty("contentY") < 0
                || ancestor->metaObject()->indexOfProperty("contentHeight") < 0) continue;
            const auto top = ancestor->mapFromScene(input->mapToScene(QPointF())).y()
                + ancestor->property("contentY").toReal();
            const auto maximum = qMax<qreal>(0, ancestor->property("contentHeight").toReal() - ancestor->height());
            if (!ancestor->setProperty("contentY", qBound<qreal>(0, top - 8, maximum))) return false;
            QCoreApplication::processEvents();
        }
        const QRectF bounds(input->mapToScene(QPointF()), QSizeF(input->width(), input->height()));
        return input->width() > 0 && input->height() > 0 && bounds.top() >= 0
            && bounds.left() >= 0 && bounds.bottom() <= window->height() && bounds.right() <= window->width();
    }

    bool focus(QQuickItem *input)
    {
        if (!input || !input->isEnabled() || !QTest::qWaitFor([&] { return reveal(input); })) return false;
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                          input->mapToScene(QPointF(input->width() / 2, input->height() / 2)).toPoint());
        return QTest::qWaitFor([&] { return input->hasActiveFocus(); });
    }

    bool click(QQuickItem *control)
    {
        if (!control) return false;
        QList<QQuickItem *> ancestors;
        for (auto *item = control; item; item = item->parentItem()) ancestors.prepend(item);
        // Search results can exist before the restored list has been laid out.
        for (auto *item : ancestors) item->ensurePolished();
        if (!control || !control->isEnabled() || !QTest::qWaitFor([&] { return reveal(control); })) return false;
        QSignalSpy clicked(control, SIGNAL(clicked()));
        if (!clicked.isValid()) return false;
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                          control->mapToScene(QPointF(control->width() / 2, control->height() / 2)).toPoint());
        return clicked.size() == 1;
    }

    bool type(QQuickItem *input, const QString &text)
    {
        if (!focus(input)) return false;
        QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
        QTest::keyClick(window, Qt::Key_Backspace);
        for (const auto character : text) QTest::keyClick(window, character.toLatin1());
        return true;
    }

    bool paste(QQuickItem *input, const QString &text)
    {
        if (!focus(input)) return false;
        QGuiApplication::clipboard()->setText(text);
        QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
        QTest::keyClick(window, Qt::Key_V, Qt::ControlModifier);
        return true;
    }

    QString draft(QQuickItem *input) const
    {
        const auto name = input->objectName();
        if (name.startsWith("le_network_104_"))
            return network->channels().at(name.mid(QString("le_network_104_").size()).toInt()).toMap().value("ip").toString();
        for (const auto &leg : {QString("a"), QString("b")}) {
            const QString prefix = "le_network_receiver_" + leg + "_";
            if (name.startsWith(prefix))
                return network->receivers().at(name.mid(prefix.size()).toInt()).toMap().value(leg == "a" ? "ip" : "ipB").toString();
        }
        return network->fields().value(name.mid(QString("le_network_").size())).toString();
    }

    bool capture(const QString &suffix)
    {
        const auto directory = qEnvironmentVariable("PMG_QML_NETWORK_INPUT_CAPTURE_DIR");
        if (directory.isEmpty()) return true;
        return QDir().mkpath(directory)
            && window->grabWindow().save(QDir(directory).filePath(network->projectMode() + suffix + ".png"));
    }
};

QString error(QQuickItem *input) { return input->property("validationError").toString(); }
QObject *errorTip(QQuickItem *input) { return input->findChild<QObject *>("tip_" + input->objectName() + "_error"); }
}

class QmlNetworkDataFlowTest : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QQuickStyle::setStyle("Basic");
    }

    void dataFlowPreview_data()
    {
        QTest::addColumn<QString>("mode");
        QTest::addColumn<int>("width");
        for (const auto &mode : {QString("station_remote_check"), QString("master_station_simulation"),
                                 QString("master_station_point_match"), QString("sequence_forwarding")}) {
            for (const int width : {1800, 820})
                QTest::newRow(qPrintable(mode + QString::number(width))) << mode << width;
        }
        QTest::newRow("unsupported") << QString("unknown_mode") << 820;
    }

    void dataFlowPreview()
    {
        QFETCH(QString, mode); QFETCH(int, width);
        const bool supported = mode != "unknown_mode";
        NetworkInputPage page; QVERIFY(page.open(supported ? mode : QString("station_remote_check"), width, width == 820 ? 720 : 1000));
        if (!supported) {
            QSqlQuery query(page.fixture.db);
            QVERIFY(query.exec("UPDATE project SET point_match_mode='unknown_mode'"));
            page.imports.refresh();
            QTRY_COMPARE(page.network->projectMode(), mode);
        }
        auto *button = page.item("btn_network_data_flow"); QVERIFY(button);
        auto *popup = page.window->findChild<QObject *>("popup_network_data_flow"); QVERIFY(popup);
        QTRY_COMPARE(button->isVisible(), supported);
        QTRY_COMPARE(button->isEnabled(), supported);
        QVERIFY(!popup->property("visible").toBool());
        if (!supported) return;
        QTRY_VERIFY(page.reveal(button));
        auto *separator = page.item("sep_network_data_flow"); QVERIFY(separator && separator->isVisible());
        QVERIFY(separator->mapToScene({}).x() > button->mapToScene({}).x() + button->width());
        const auto fields = page.network->fields();
        const auto channels = page.network->channels();
        const auto receivers = page.network->receivers();
        const auto outside = QPoint(10, 150);
        const auto buttonCenter = button->mapToScene(QPointF(button->width() / 2, button->height() / 2)).toPoint();
        QTest::mouseMove(page.window, outside);
        QTest::mouseMove(page.window, buttonCenter);
        QTest::qWait(100);
        QVERIFY(!popup->property("visible").toBool());
        // A brief pass across the label must not leave a delayed preview behind.
        QTest::mouseMove(page.window, outside);
        QTest::qWait(350);
        QVERIFY(!popup->property("visible").toBool());
        QTest::mouseMove(page.window, buttonCenter);
        QTRY_VERIFY(button->property("hovered").toBool());
        QTRY_VERIFY(popup->property("visible").toBool());
        QVERIFY(!popup->property("pinned").toBool());
        auto *loader = page.item("grp_network_data_flow_diagram"); QVERIFY(loader);
        QTRY_VERIFY(loader->property("item").value<QObject *>());
        auto *diagram = loader->property("item").value<QObject *>();
        QCOMPARE(diagram->property("modeKey").toString(), mode);
        QVERIFY(!diagram->property("mode").toMap().value("image").toString().isEmpty());
        QTRY_VERIFY(page.item("img_project_mode_device"));
        QTRY_COMPARE(page.item("img_project_mode_device")->property("status").toInt(), 1); // Image.Ready
        auto *preview = page.item("lbl_network_data_flow_title")->parentItem()->parentItem();
        const auto bounds = QRectF(preview->mapToScene({}), QSizeF(preview->width(), preview->height()));
        QVERIFY(QRectF(0, 0, page.window->width(), page.window->height()).contains(bounds));
        QVERIFY(bounds.top() >= page.item("frm_window_titlebar")->height());
        QVERIFY(bounds.top() > button->mapToScene(QPointF(0, button->height())).y());
        QTRY_VERIFY(loader->width() >= 250 && loader->height() >= 150);
        // Crossing the gap and reading the illustration keeps it open without stealing focus.
        QVERIFY(!popup->property("activeFocus").toBool());
        QTest::mouseMove(page.window, QPoint(buttonCenter.x(), button->mapToScene(QPointF(0, button->height())).y() + 4));
        QTest::mouseMove(page.window, bounds.center().toPoint());
        QTest::qWait(350);
        QVERIFY(popup->property("visible").toBool());
        QVERIFY(page.capture(QString(".dataflow.%1").arg(width)));
        QTest::mouseMove(page.window, outside);
        QTRY_VERIFY(!popup->property("visible").toBool());

        QVERIFY(page.click(button));
        QTRY_VERIFY(popup->property("visible").toBool());
        QVERIFY(popup->property("pinned").toBool());
        QTest::mouseMove(page.window, outside);
        QTest::qWait(350);
        QVERIFY(popup->property("visible").toBool());
        QTest::keyClick(page.window, Qt::Key_Escape);
        QTRY_VERIFY(!popup->property("visible").toBool());
        QTRY_VERIFY(button->hasActiveFocus());
        QTest::keyClick(page.window, Qt::Key_Space);
        QTRY_VERIFY(popup->property("visible").toBool());
        QVERIFY(popup->property("pinned").toBool());
        QTest::mouseClick(page.window, Qt::LeftButton, Qt::NoModifier, outside);
        QTRY_VERIFY(!popup->property("visible").toBool());
        QVERIFY(page.click(button));
        QVERIFY(page.click(button));
        QTRY_VERIFY(!popup->property("visible").toBool());
        QVERIFY(page.click(button));
        page.workflow.setCurrentPage(0);
        QTRY_VERIFY(!popup->property("visible").toBool());
        QCOMPARE(page.network->fields(), fields);
        QCOMPARE(page.network->channels(), channels);
        QCOMPARE(page.network->receivers(), receivers);
        QVERIFY(!page.network->active104()); QVERIFY(!page.network->activeServer());
        if (mode == "station_remote_check" && width == 1800) {
            page.workflow.setCurrentPage(2);
            QTRY_VERIFY(button->isVisible());
            QVERIFY(page.click(button));
            page.window->resize(820, 600);
            QTRY_VERIFY(QRectF(0, 0, 820, 600).contains(QRectF(button->mapToScene({}), QSizeF(button->width(), button->height()))));
            QTRY_VERIFY(QRectF(0, 0, 820, 600).contains(QRectF(preview->mapToScene({}), QSizeF(preview->width(), preview->height()))));
            QTRY_VERIFY(preview->mapToScene({}).y() >= page.item("frm_window_titlebar")->height());
            QTRY_VERIFY(preview->mapToScene({}).y() > button->mapToScene(QPointF(0, button->height())).y());
            QTRY_VERIFY(loader->width() >= 250 && loader->height() >= 150);
            QTest::qWait(100);
            QVERIFY(page.capture(".dataflow.resized"));
            QSqlQuery query(page.fixture.db);
            QVERIFY(query.exec("UPDATE project SET point_match_mode='sequence_forwarding'"));
            page.imports.refresh();
            QTRY_COMPARE(page.network->projectMode(), QString("sequence_forwarding"));
            QTRY_VERIFY(!popup->property("visible").toBool());
            QVERIFY(page.click(button));
            QTRY_VERIFY(loader->property("item").value<QObject *>());
            QCOMPARE(loader->property("item").value<QObject *>()->property("modeKey").toString(), QString("sequence_forwarding"));
            page.imports.closeProject();
            QTRY_VERIFY(!popup->property("visible").toBool());
        }
        QVERIFY2(page.warnings.isEmpty(), page.warnings.isEmpty() ? "" : qPrintable(page.warnings.first().toString()));
    }

};

class QmlNetworkInputTest : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QQuickStyle::setStyle("Basic");
    }

    void protocolInputHelp()
    {
        for (const auto &mode : {QString("station_remote_check"), QString("master_station_point_match")}) {
            NetworkInputPage page; QVERIFY(page.open(mode));
            auto *section = page.item("btn_network_protocol"); QVERIFY(section);
            QVERIFY(section->setProperty("expanded", true));
            auto *asdu = page.item("le_network_asdu"); QVERIFY(asdu);
            auto *asduTip = page.window->findChild<QObject *>("tip_le_network_asdu_help"); QVERIFY(asduTip);
            const QString asduText = mode == "master_station_point_match"
                ? QString("公共地址（CA）应与主站对点模块发送的测试数据一致。")
                : QString("公共地址（CA）应与对端设备配置一致。");
            QCOMPARE(asduTip->property("text").toString(), asduText);
            QQmlExpression description(QQmlEngine::contextForObject(asdu), asdu, "Accessible.description");
            QCOMPARE(description.evaluate().toString(), asduText);
            QVERIFY2(!description.hasError(), qPrintable(description.error().toString()));
            QVERIFY(page.focus(asdu));
            QTest::mouseMove(page.window, QPoint(1, 1));
            section->forceActiveFocus(Qt::TabFocusReason);
            asdu->forceActiveFocus(Qt::TabFocusReason);
            QTRY_VERIFY(asdu->hasActiveFocus());
            QTRY_VERIFY(asduTip->property("visible").toBool());
            if (mode == "master_station_point_match") {
                auto *offset = page.item("le_network_receive_ioa_offset"); QVERIFY(offset);
                auto *offsetTip = page.window->findChild<QObject *>("tip_le_network_receive_ioa_offset_help"); QVERIFY(offsetTip);
                const QString offsetText("匹配地址 = 报文 IOA + 偏移。点表地址比报文大 1 时填 1。");
                QCOMPARE(offsetTip->property("text").toString(), offsetText);
                QQmlExpression offsetDescription(QQmlEngine::contextForObject(offset), offset, "Accessible.description");
                QCOMPARE(offsetDescription.evaluate().toString(), offsetText);
                QVERIFY2(!offsetDescription.hasError(), qPrintable(offsetDescription.error().toString()));
                QVERIFY(page.reveal(offset));
                offset->forceActiveFocus(Qt::TabFocusReason);
                QTRY_VERIFY(offset->hasActiveFocus());
                QTRY_VERIFY(offsetTip->property("visible").toBool());
                QTRY_VERIFY(!asduTip->property("visible").toBool());
                QVERIFY(section->setProperty("expanded", false));
                QTRY_VERIFY(!offsetTip->property("visible").toBool());
            }
            QVERIFY(section->setProperty("expanded", false));
            QTRY_VERIFY(!asduTip->property("visible").toBool());
            QVERIFY2(page.warnings.isEmpty(), page.warnings.isEmpty() ? "" : qPrintable(page.warnings.first().toString()));
        }
    }

    void masterReceiveIoaOffsetInput()
    {
        NetworkInputPage page; QVERIFY(page.open("master_station_point_match"));
        auto *section = page.item("btn_network_protocol"); QVERIFY(section);
        QVERIFY(section->setProperty("expanded", true));
        auto *input = page.item("le_network_receive_ioa_offset"); QVERIFY(input);
        QTRY_VERIFY(input->isVisible());
        QCOMPARE(page.network->fields().value("receiveIoaOffset").toInt(), 0);
        for (const auto &test : {qMakePair(QString("0"), 0), qMakePair(QString("+1"), 1),
                                 qMakePair(QString("-1"), -1), qMakePair(QString("16777215"), 16777215),
                                 qMakePair(QString("-16777215"), -16777215)}) {
            QVERIFY(page.paste(input, test.first));
            QCOMPARE(input->property("text").toString(), test.first);
            QTRY_COMPARE(page.network->fields().value("receiveIoaOffset").toInt(), test.second);
            QTest::keyClick(page.window, Qt::Key_Tab);
            QTRY_VERIFY(!input->hasActiveFocus());
            QCOMPARE(page.network->fields().value("receiveIoaOffset").toInt(), test.second);
        }
        QVERIFY(page.type(input, "12"));
        QTest::keyClick(page.window, Qt::Key_A);
        QTest::keyClick(page.window, Qt::Key_Period);
        QCOMPARE(input->property("text").toString(), QString("12"));
        QCOMPARE(page.network->fields().value("receiveIoaOffset").toInt(), 12);
        QVERIFY(input->setProperty("cursorPosition", 1));
        QGuiApplication::clipboard()->setText("a.5");
        QTest::keyClick(page.window, Qt::Key_V, Qt::ControlModifier);
        QCOMPARE(input->property("text").toString(), QString("12"));
        QCOMPARE(page.network->fields().value("receiveIoaOffset").toInt(), 12);
        for (const auto &invalid : {QString("abc"), QString("1.5"), QString("1,000"), QString("167772159")}) {
            QVERIFY(page.paste(input, invalid));
            QCOMPARE(input->property("text").toString(), QString("12"));
            QCOMPARE(page.network->fields().value("receiveIoaOffset").toInt(), 12);
        }
        page.network->setChannel(0, true, "127.0.0.1");
        const auto saved = page.fixture.rows("SELECT * FROM iec104_config");
        for (const auto &invalid : {QString(), QString("+"), QString("-"),
                                    QString("16777216"), QString("-16777216")}) {
            QVERIFY(invalid.isEmpty() ? page.type(input, invalid) : page.paste(input, invalid));
            QCOMPARE(input->property("text").toString(), invalid);
            page.network->connect104();
            QVERIFY(!page.network->busy()); QVERIFY(!page.network->active104());
            QVERIFY(page.network->clientMessage().contains("接收 IOA 偏移"));
            QCOMPARE(page.fixture.rows("SELECT * FROM iec104_config"), saved);
        }
    }

    void otherModesCannotSetReceiveIoaOffset()
    {
        for (const auto &mode : {QString("station_remote_check"), QString("master_station_simulation"),
                                 QString("sequence_forwarding")}) {
            NetworkInputPage page; QVERIFY(page.open(mode));
            const int before = page.network->fields().value("receiveIoaOffset").toInt();
            auto *input = page.item("le_network_receive_ioa_offset"); QVERIFY(input);
            QVERIFY(!input->isVisible());
            page.network->setField("receiveIoaOffset", 1);
            QCOMPARE(page.network->fields().value("receiveIoaOffset").toInt(), before);
            page.network->setFieldDraft("receiveIoaOffset", "-1");
            QCOMPARE(page.network->fields().value("receiveIoaOffset").toInt(), before);
        }
    }

    void stationOffersOnlyUnifiedDisconnect()
    {
        NetworkInputPage page; QVERIFY(page.open("station_remote_check"));
        QVERIFY(page.item("btn_network_establish"));
        QVERIFY(!page.item("btn_network_more"));
        QVERIFY(!page.item("btn_network_connect104"));
        QVERIFY(!page.item("btn_network_start_server"));
    }

    void commonAddressLengthInput()
    {
        NetworkInputPage page; QVERIFY(page.open("master_station_point_match"));
        auto *section = page.item("btn_network_protocol"); QVERIFY(section);
        QVERIFY(section->setProperty("expanded", true));
        auto *length = page.item("cmb_network_ca_length"); QVERIFY(length);
        QTRY_VERIFY(length->isVisible());
        QCOMPARE(length->property("count").toInt(), 2);
        QCOMPARE(length->property("currentIndex").toInt(), 1);
        QCOMPARE(page.network->fields().value("commonAddressSize").toInt(), 2);

        page.network->setField("receiveIoaOffset", -1);
        page.network->setField("format", 1);
        QTcpServer server; QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        page.network->setField("port104", server.serverPort());
        page.network->setChannel(0, true, "127.0.0.1");

        QVERIFY(length->setProperty("currentIndex", 0));
        QVERIFY(QMetaObject::invokeMethod(length, "activated", Q_ARG(int, 0)));
        QCOMPARE(page.network->fields().value("commonAddressSize").toInt(), 1);
        QCOMPARE(page.network->fields().value("receiveIoaOffset").toInt(), -1);
        QCOMPARE(page.network->fields().value("format").toInt(), 1);
        page.network->setField("asdu", 255);
        const auto beforeInvalid = page.fixture.rows("SELECT * FROM iec104_config");
        page.network->connect104();
        QVERIFY(!page.network->busy()); QVERIFY(!page.network->active104());
        QVERIFY(!page.network->clientMessage().isEmpty());
        QCOMPARE(page.fixture.rows("SELECT * FROM iec104_config"), beforeInvalid);

        page.network->setField("asdu", 254);
        page.network->connect104();
        QTRY_VERIFY(server.hasPendingConnections());
        QTRY_VERIFY(!page.network->busy());
        auto saved = ChannelConfigRepository::read(page.fixture.directory.path());
        QVERIFY(saved.error.isEmpty());
        QCOMPARE(saved.client.commonAddressSize, 1);
        QCOMPARE(saved.client.asdu, 254);
        QCOMPARE(saved.client.receiveIoaOffset, -1);
        QCOMPARE(saved.client.scoFormat, 1);
        page.network->finishStopServices(); QTRY_VERIFY(!page.network->active104());

        QVERIFY(length->setProperty("currentIndex", 1));
        QVERIFY(QMetaObject::invokeMethod(length, "activated", Q_ARG(int, 1)));
        QCOMPARE(page.network->fields().value("commonAddressSize").toInt(), 2);
        page.network->setField("asdu", 255);
        while (server.hasPendingConnections()) server.nextPendingConnection()->deleteLater();
        page.network->connect104();
        QTRY_VERIFY(server.hasPendingConnections());
        QTRY_VERIFY(!page.network->busy());
        saved = ChannelConfigRepository::read(page.fixture.directory.path());
        QVERIFY(saved.error.isEmpty());
        QCOMPARE(saved.client.commonAddressSize, 2);
        QCOMPARE(saved.client.asdu, 255);
        QCOMPARE(saved.client.receiveIoaOffset, -1);
        QCOMPARE(saved.client.scoFormat, 1);
        page.network->finishStopServices(); QTRY_VERIFY(!page.network->active104());

        const auto beforeInvalidLength = page.fixture.rows("SELECT * FROM iec104_config");
        page.network->setField("commonAddressSize", 3);
        QCOMPARE(page.network->fields().value("commonAddressSize").toInt(), 2);
        QCOMPARE(page.fixture.rows("SELECT * FROM iec104_config"), beforeInvalidLength);
    }

    void monitorUpdatesReuseCellsAndBayNotifications()
    {
        for(const auto *meta:{&PreAcceptanceState::staticMetaObject,&MasterStationPointMatchState::staticMetaObject}){
            const auto property=meta->property(meta->indexOfProperty("bayOptions"));
            QCOMPARE(property.notifySignal().name(),QByteArray("bayOptionsChanged"));
        }
        NetworkInputPage page;QVERIFY(page.open("master_station_simulation"));
        auto *monitor=qobject_cast<MasterStationMonitor*>(page.imports.masterMonitor());QVERIFY(monitor);
        QTRY_VERIFY(!monitor->loading());
        auto *filter=qobject_cast<QSortFilterProxyModel*>(monitor->table());QVERIFY(filter);
        auto *types=qobject_cast<QSortFilterProxyModel*>(filter->sourceModel());QVERIFY(types);
        auto *values=dynamic_cast<MasterStationValues*>(types->sourceModel());QVERIFY(values);
        values->replace({{1,7,"测试遥信"}});
        page.workflow.setCurrentPage(3);
        QTRY_VERIFY(page.item("page_master_monitor"));
        QVERIFY(page.item("page_master_monitor")->setProperty("acceptanceView",false));
        QTRY_VERIFY(page.item("lbl_master_monitor_cell_0_0"));
        QPointer<QQuickItem> typeCell=page.item("lbl_master_monitor_cell_0_0");
        QPointer<QQuickItem> valueCell=page.item("lbl_master_monitor_cell_0_3");QVERIFY(valueCell);
        QSignalSpy changed(values,&QAbstractItemModel::dataChanged),reset(values,&QAbstractItemModel::modelReset);
        const auto time=QDateTime::currentDateTimeUtc();
        for(int i=0;i<5;++i){
            QVERIFY(values->receive(1,7,QString::number(i),quint8(i),time));
            QCoreApplication::processEvents();QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
            QVERIFY(typeCell);QVERIFY(valueCell);
            QCOMPARE(typeCell->property("text").toString(),QString("遥信"));
            QCOMPARE(valueCell->property("text").toString(),QString::number(i));
            QCOMPARE(page.item("lbl_master_monitor_cell_0_4")->property("text").toString(),QString("0X0%1").arg(i));
            QCOMPARE(page.item("lbl_master_monitor_cell_0_5")->property("text").toString(),time.toString(Qt::ISODateWithMs));
            QCOMPARE(page.item("lbl_master_monitor_cell_0_6")->property("text").toString(),QString::number(i+1));
        }
        QCOMPARE(changed.size(),5);QCOMPARE(reset.size(),0);
        QCOMPARE(qvariant_cast<QList<int>>(changed.last()[2]),QList<int>({Qt::UserRole+3,Qt::UserRole+4,Qt::UserRole+5,Qt::UserRole+6}));
        monitor->filter(1,"测试遥信");QCOMPARE(monitor->table()->rowCount(),1);
        QVERIFY(values->receive(2,8,"1.25",0,{}));QCOMPARE(monitor->table()->rowCount(),1);
        monitor->filter(2,{});QCOMPARE(monitor->table()->rowCount(),1);
    }

    void addressSemantics_data()
    {
        QTest::addColumn<QString>("kind"); QTest::addColumn<QString>("text"); QTest::addColumn<bool>("valid");
        for (const auto &kind : {QString("104"), QString("ip"), QString("mask"), QString("sntpIp"), QString("receiver")}) {
            for (const auto &value : {QString(), QString("192.0"), QString("192.0.2.999"), QString("192.00.2.1"),
                                     QString("station.example"), QString("::1"), QString("1.2.3.4.5")})
                QTest::newRow(qPrintable(kind + ":invalid:" + value)) << kind << value << false;
            if (kind == "mask") {
                for (const auto &value : {QString("255.255.255.0"), QString("255.255.255.255")})
                    QTest::newRow(qPrintable(kind + ":valid:" + value)) << kind << value << true;
                for (const auto &value : {QString("0.0.0.0"), QString("255.0.255.0")})
                    QTest::newRow(qPrintable(kind + ":invalid:" + value)) << kind << value << false;
            } else {
                for (const auto &value : {QString("192.0.2.10"), QString("192.0.2.0"), QString("192.0.2.255")})
                    QTest::newRow(qPrintable(kind + ":valid:" + value)) << kind << value << true;
                QTest::newRow(qPrintable(kind + ":loopback")) << kind << QString("127.0.0.1") << (kind == "104");
                if (kind != "104")
                    for (const auto &value : {QString("0.0.0.0"), QString("224.0.0.1"), QString("255.255.255.255")})
                        QTest::newRow(qPrintable(kind + ":invalid:" + value)) << kind << value << false;
            }
        }
    }

    void addressSemantics()
    {
        QFETCH(QString, kind); QFETCH(QString, text); QFETCH(bool, valid);
        ImportPageState imports;
        auto *network = qobject_cast<NetworkPageState *>(imports.network()); QVERIFY(network);
        const auto message = network->addressInputError(kind, text);
        QCOMPARE(message.isEmpty(), valid);
        if (!valid) QVERIFY(!message.trimmed().isEmpty());
    }

    void lexicalRestrictions()
    {
        NetworkInputPage page; QVERIFY(page.open("station_remote_check"));
        auto *input = page.item("le_network_104_0"); QVERIFY(input);
        const auto originalClipboard = QGuiApplication::clipboard()->text();
        const auto restoreClipboard = qScopeGuard([&] { QGuiApplication::clipboard()->setText(originalClipboard); });
        QCOMPARE(input->property("maximumLength").toInt(), 15);
        QVERIFY(page.type(input, "192.0.2.10")); QCOMPARE(page.draft(input), QString("192.0.2.10"));
        for (const auto character : QString("abc /:-")) QTest::keyClick(page.window, character.toLatin1());
        QCOMPARE(input->property("text").toString(), QString("192.0.2.10"));
        QCOMPARE(page.draft(input), QString("192.0.2.10"));
        for (const auto &invalid : {QString("1234.1.1.1"), QString("1.2.3.4.5"), QString("192.0.2.1a"),
                                   QString("192.0.2.1/24"), QString("192.0.2.1:104"), QString("192.0.2.1\n"),
                                   QString::fromUtf8("１９２.0.2.1")}) {
            QVERIFY(page.paste(input, invalid));
            QCOMPARE(input->property("text").toString(), QString("192.0.2.10"));
            QCOMPARE(page.draft(input), QString("192.0.2.10"));
        }
        QVERIFY(page.type(input, "123.123.123.123"));
        QCOMPARE(input->property("text").toString().size(), 15);
        QTest::keyClick(page.window, Qt::Key_4);
        QCOMPARE(input->property("text").toString(), QString("123.123.123.123"));
        QCOMPARE(page.draft(input), QString("123.123.123.123"));
        QVERIFY(page.paste(input, "203.0.113.42"));
        QCOMPARE(input->property("text").toString(), QString("203.0.113.42"));
        QCOMPARE(page.draft(input), QString("203.0.113.42"));
        QVERIFY(page.type(input, "192.0.2.999")); QVERIFY(error(input).isEmpty());
        QTest::keyClick(page.window, Qt::Key_Tab);
        QTRY_VERIFY(!input->hasActiveFocus()); QTRY_VERIFY(!error(input).isEmpty());
        QVERIFY(page.focus(input)); QVERIFY(!error(input).isEmpty());
        QVERIFY(page.type(input, "203.0.113.42")); QTRY_VERIFY(error(input).isEmpty());
        QVERIFY2(page.warnings.isEmpty(), page.warnings.isEmpty() ? "" : qPrintable(page.warnings.first().toString()));
    }

    void protocolFocusChangesDoNotRefreshThePage()
    {
        NetworkInputPage page; QVERIFY(page.open("station_remote_check", 1800, 1000, {}, 50));
        QVERIFY(page.click(page.item("btn_network_protocol")));
        QTest::qWait(100);
        QSignalSpy changed(page.network, &NetworkPageState::changed);
        QVERIFY(changed.isValid());
        for (const auto &name : {QString("le_network_port104"), QString("le_network_asdu"),
                                 QString("le_network_timeout"), QString("le_network_port104")}) {
            auto *input = page.item(name); QVERIFY2(input, qPrintable(name));
            QVERIFY2(page.focus(input), qPrintable(name));
            QCOMPARE(changed.size(), 0);
        }
        auto *length = page.item("cmb_network_ca_length"); QVERIFY(length); QVERIFY(page.reveal(length));
        QTest::mouseClick(page.window, Qt::LeftButton, Qt::NoModifier,
                          length->mapToScene(QPointF(length->width() / 2, length->height() / 2)).toPoint());
        QTest::keyClick(page.window, Qt::Key_Escape);
        QCOMPARE(changed.size(), 0);
        QVERIFY(page.type(page.item("le_network_port104"), "2405"));
        QVERIFY(page.focus(page.item("le_network_asdu")));
        QCOMPARE(page.network->fields().value("port104").toInt(), 2405);
        QCOMPARE(changed.size(), 1);
        QVERIFY(page.warnings.isEmpty());
    }

    void addressDraftsDoNotRefreshThePagePerKeystroke()
    {
        NetworkInputPage page; QVERIFY(page.open("station_remote_check"));
        for (const auto &name : {QString("le_network_104_0"),
                                 QString("le_network_receiver_a_0")}) {
            auto *input = page.item(name); QVERIFY2(input, qPrintable(name));
            QVERIFY2(page.focus(input), qPrintable(name));
            QSignalSpy changed(page.network, &NetworkPageState::changed);
            QVERIFY(changed.isValid());
            QTest::keyClick(page.window, Qt::Key_A, Qt::ControlModifier);
            QTest::keyClick(page.window, Qt::Key_Backspace);
            QTest::keyClick(page.window, Qt::Key_1);
            QCOMPARE(page.draft(input), QString("1"));
            QTest::keyClick(page.window, Qt::Key_Backspace);
            QCOMPARE(page.draft(input), QString());
            for (const auto character : QString("192.0.2.10"))
                QTest::keyClick(page.window, character.toLatin1());
            QCOMPARE(page.draft(input), QString("192.0.2.10"));
            QCOMPARE(changed.size(), 0);
            QTest::keyClick(page.window, Qt::Key_Tab);
            QTRY_VERIFY(!input->hasActiveFocus());
            QTRY_COMPARE(changed.size(), 1);
        }
        QVERIFY2(page.warnings.isEmpty(), page.warnings.isEmpty() ? "" : qPrintable(page.warnings.first().toString()));
    }

    void addressFocusChangesDoNotRefreshThePage()
    {
        NetworkInputPage page; QVERIFY(page.open("station_remote_check"));
        page.network->setChannel(0, true, "192.0.2.10");
        page.network->setReceiver(0, "ip", "192.0.2.21");
        auto *channel = page.item("le_network_104_0"); QVERIFY(channel);
        auto *receiver = page.item("le_network_receiver_a_0"); QVERIFY(receiver);
        QSignalSpy changed(page.network, &NetworkPageState::changed);
        QSignalSpy receivers(page.network, &NetworkPageState::receiversChanged);
        QVERIFY(page.focus(channel)); QVERIFY(page.focus(receiver)); QVERIFY(page.focus(channel));
        QCOMPARE(changed.size(), 0); QCOMPARE(receivers.size(), 0);
        QVERIFY(page.type(receiver, "192.0.2.22"));
        QVERIFY(page.focus(channel));
        QCOMPARE(page.network->receivers().first().toMap().value("ip").toString(), QString("192.0.2.22"));
        QCOMPARE(changed.size(), 1); QCOMPARE(receivers.size(), 1);
        QVERIFY(page.warnings.isEmpty());
    }

    void iedSearchCoalescesInputAndUsesCurrentNetwork()
    {
        NetworkInputPage page; QVERIFY(page.open("station_remote_check", 1800, 1000, {}, 50));
        QVERIFY(page.click(page.item("btn_network_ieds")));
        auto *search = page.item("le_network_ied_search"); QVERIFY(search);
        auto *model = page.network->iedModel(); QCOMPARE(model->rowCount(), 50);
        QVERIFY(page.focus(search));
        for (const auto character : QString("IED50")) QTest::keyClick(page.window, character.toLatin1());
        QCOMPARE(model->rowCount(), 50);
        QTRY_COMPARE(model->rowCount(), 1);
        QCOMPARE(model->data(model->index(0, 0), NetworkIedModel::NameRole).toString(), QString("IED50"));
        QVERIFY(page.type(search, "198.51.100.12"));
        page.network->setField("dual", true);
        QTRY_COMPARE(model->rowCount(), 1);
        QCOMPARE(model->data(model->index(0, 0), NetworkIedModel::NameRole).toString(), QString("IED2"));
        QVERIFY(page.type(search, "does-not-match")); QTRY_COMPARE(model->rowCount(), 0);
        QVERIFY(page.type(search, "")); QTRY_COMPARE(model->rowCount(), 50);
        QVERIFY(page.warnings.isEmpty());
    }

    void modeFields_data()
    {
        QTest::addColumn<QString>("mode"); QTest::addColumn<int>("width");
        for (const auto &mode : {QString("station_remote_check"), QString("master_station_point_match"),
                                 QString("master_station_simulation"), QString("sequence_forwarding")})
            for (const int width : {1800, 820})
                QTest::newRow(qPrintable(mode + ":" + QString::number(width))) << mode << width;
    }

    void modeFields()
    {
        QFETCH(QString, mode); QFETCH(int, width);
        NetworkInputPage page; QVERIFY(page.open(mode, width, width == 820 ? 600 : 1000));
        QStringList names;
        if (page.network->channel104Supported()) {
            names << "le_network_104_0";
            auto *input = page.item(names.first()); QVERIFY(input);
            QVERIFY(input->property("text").toString().isEmpty()); QVERIFY(error(input).isEmpty());
            QVERIFY(!page.item("lbl_le_network_104_0_error"));
            if (page.network->max104Channels() > 1) {
                page.network->addChannel();
                QTRY_VERIFY(page.item("le_network_104_1")); names << "le_network_104_1";
            }
        }
        if (page.network->serverSupported()) {
            page.network->setField("dual", true); page.network->setField("sync", true);
            QVERIFY(page.item("btn_network_server_protocol")->setProperty("expanded", true));
            QVERIFY(page.item("btn_network_sntp")->setProperty("expanded", true));
            QVERIFY(page.item("le_network_ip")); QVERIFY(!page.item("le_network_ip")->isVisible());
            QVERIFY(page.item("le_network_ipB")); QVERIFY(!page.item("le_network_ipB")->isVisible());
            QVERIFY(page.item("cmb_network_card_a")); QVERIFY(page.item("cmb_network_card_b"));
            names << "le_network_mask" << "le_network_maskB"
                  << "le_network_sntpIp" << "le_network_receiver_a_0" << "le_network_receiver_b_0";
            auto *receiver = page.item("le_network_receiver_a_0"); QVERIFY(receiver);
            QVERIFY(receiver->property("text").toString().isEmpty()); QVERIFY(error(receiver).isEmpty());
        }
        for (const auto &name : names) {
            auto *input = page.item(name); QVERIFY2(input, qPrintable(name));
            auto *tip = errorTip(input); QVERIFY(tip);
            QVERIFY(!page.item("lbl_" + name + "_error"));
            const auto kind = name.contains("receiver") ? QString("receiver") : name.contains("104") ? QString("104")
                : name.contains("mask") ? QString("mask") : name.endsWith("sntpIp") ? QString("sntpIp") : QString("ip");
            QCOMPARE(input->property("addressKind").toString(), kind);
            QCOMPARE(input->property("maximumLength").toInt(), 15);
            const auto invalid = kind == "mask" ? QString("255.0.255.0") : QString("192.0.2.999");
            const auto valid = kind == "mask" ? QString("255.255.255.0") : QString("192.0.2.23");
            QTRY_VERIFY(input->isVisible() && input->isEnabled() && input->width() > 0);
            QVERIFY(page.focus(input));
            const auto formHeight = input->parentItem()->height();
            const auto inputHeight = input->height();
            const auto inputHint = input->property("placeholderText").toString();
            QVERIFY(!inputHint.isEmpty());
            const bool previouslyValidated = input->property("validationRequested").toBool();
            QVERIFY2(page.type(input, invalid), qPrintable(name));
            QCOMPARE(input->property("text").toString(), invalid); QCOMPARE(page.draft(input), invalid);
            QCOMPARE(error(input), previouslyValidated ? page.network->addressInputError(kind, invalid) : QString());
            QTRY_COMPARE(tip->property("visible").toBool(), previouslyValidated);
            QTest::keyClick(page.window, Qt::Key_Tab); QTRY_VERIFY(!input->hasActiveFocus());
            QTRY_COMPARE(error(input), page.network->addressInputError(kind, invalid));
            QVERIFY(!error(input).isEmpty());
            QCOMPARE(tip->property("text").toString(), error(input));
            if (name == names.first()) {
                QTest::mouseMove(page.window, input->mapToScene(QPointF(input->width() / 2, input->height() / 2)).toPoint());
                QTRY_VERIFY(tip->property("visible").toBool());
            }
            QVERIFY(page.focus(input)); QVERIFY(!error(input).isEmpty());
            QTRY_VERIFY(tip->property("visible").toBool());
            QCOMPARE(input->property("text").toString(), invalid);
            QTRY_COMPARE(input->parentItem()->height(), formHeight);
            QCOMPARE(input->height(), inputHeight);
            QVERIFY(page.type(input, valid)); QCOMPARE(page.draft(input), valid);
            QTRY_VERIFY(error(input).isEmpty()); QTRY_VERIFY(!tip->property("visible").toBool());
            QVERIFY(page.type(input, "192.0")); QCOMPARE(page.draft(input), QString("192.0"));
            QTest::keyClick(page.window, Qt::Key_Tab); QTRY_VERIFY(!input->hasActiveFocus());
            QTRY_VERIFY(!error(input).isEmpty());
            QVERIFY(page.type(input, "")); QCOMPARE(page.draft(input), QString());
            QTest::keyClick(page.window, Qt::Key_Tab); QTRY_VERIFY(!input->hasActiveFocus());
            QTRY_VERIFY(!error(input).isEmpty());
            QCOMPARE(input->property("text").toString(), QString());
            QCOMPARE(input->property("placeholderText").toString(), inputHint);
            QTRY_COMPARE(input->parentItem()->height(), formHeight);
            QVERIFY(page.type(input, valid)); QTRY_VERIFY(error(input).isEmpty());
            QTest::keyClick(page.window, Qt::Key_Tab); QTRY_VERIFY(!input->hasActiveFocus());
            if (name == "le_network_104_0") {
                QVERIFY(page.type(input, invalid));
                QTest::keyClick(page.window, Qt::Key_Tab); QTRY_VERIFY(!input->hasActiveFocus());
                QTRY_VERIFY(page.reveal(input));
                QVERIFY(page.capture(".input." + kind + "." + QString::number(width)));
                QVERIFY(page.type(input, valid)); QTRY_VERIFY(error(input).isEmpty());
                QTest::keyClick(page.window, Qt::Key_Tab); QTRY_VERIFY(!input->hasActiveFocus());
            }
        }
        QVERIFY2(page.warnings.isEmpty(), page.warnings.isEmpty() ? "" : qPrintable(page.warnings.first().toString()));
    }

    void suppressedValidation()
    {
        NetworkInputPage page; QVERIFY(page.open("station_remote_check"));
        auto *ip = page.item("le_network_mask"); auto *ipB = page.item("le_network_maskB");
        auto *sntp = page.item("le_network_sntpIp"); auto *receiver = page.item("le_network_receiver_a_0");
        auto *channel = page.item("le_network_104_0");
        QVERIFY(ip); QVERIFY(ipB); QVERIFY(sntp); QVERIFY(receiver); QVERIFY(channel);
        for (auto *input : {ip, ipB, sntp, receiver, channel}) QVERIFY(errorTip(input));
        QVERIFY(page.item("le_network_ip")); QVERIFY(!page.item("le_network_ip")->isVisible());
        QVERIFY(page.item("le_network_ipB")); QVERIFY(!page.item("le_network_ipB")->isVisible());
        page.network->setField("mask", "255.0.255.0");
        QVERIFY(!ip->isVisible()); QVERIFY(error(ip).isEmpty());
        QVERIFY(page.item("btn_network_server_protocol")->setProperty("expanded", true));
        QTRY_VERIFY(!error(ip).isEmpty());
        QVERIFY(page.item("btn_network_server_protocol")->setProperty("expanded", false));
        QTRY_VERIFY(error(ip).isEmpty()); QTRY_VERIFY(!errorTip(ip)->property("visible").toBool());
        QVERIFY(page.item("btn_network_server_protocol")->setProperty("expanded", true));
        QTRY_VERIFY(!error(ip).isEmpty());
        page.network->setField("maskB", "255.0.255.0");
        QVERIFY(!ipB->isVisible()); QVERIFY(error(ipB).isEmpty());
        page.network->setField("dual", true); QTRY_VERIFY(!error(ipB).isEmpty());
        page.network->setField("dual", false); QTRY_VERIFY(error(ipB).isEmpty());
        page.network->setReceiver(0, "ip", "192.0.2.999"); QTRY_VERIFY(!error(receiver).isEmpty());
        page.network->setReceiver(0, "enabled", "false"); QTRY_VERIFY(!receiver->isEnabled());
        QVERIFY(error(receiver).isEmpty()); QTRY_VERIFY(!errorTip(receiver)->property("visible").toBool());
        page.network->setReceiver(0, "enabled", "true"); QTRY_VERIFY(!error(receiver).isEmpty());
        page.network->setField("sntpIp", "192.0.2.999");
        QVERIFY(page.item("btn_network_sntp")->setProperty("expanded", true));
        QVERIFY(!sntp->isEnabled()); QVERIFY(error(sntp).isEmpty());
        page.network->setField("sync", true); QTRY_VERIFY(!error(sntp).isEmpty());
        page.network->setField("sync", false); QTRY_VERIFY(error(sntp).isEmpty());
        page.network->setChannel(0, true, "192.0.2.999"); QTRY_VERIFY(!error(channel).isEmpty());
        page.network->setChannel(0, false, "192.0.2.999"); QTRY_VERIFY(!channel->isEnabled());
        QVERIFY(error(channel).isEmpty()); QTRY_VERIFY(!errorTip(channel)->property("visible").toBool());
        page.network->setChannel(0, true, "192.0.2.999"); QTRY_VERIFY(!error(channel).isEmpty());
        QVERIFY2(page.warnings.isEmpty(), page.warnings.isEmpty() ? "" : qPrintable(page.warnings.first().toString()));
    }

    void legacyInvalidConfiguration()
    {
        NetworkInputPage page; QVERIFY(page.open("station_remote_check"));
        const QString saved = "legacy-invalid-address-that-must-not-be-truncated";
        page.network->setChannel(0, true, saved); page.network->setField("ip", saved);
        for (const auto &name : {QString("le_network_104_0")}) {
            auto *input = page.item(name); QVERIFY(input);
            QTRY_COMPARE(input->property("text").toString(), saved);
            QCOMPARE(input->property("maximumLength").toInt(), saved.size());
            QTRY_VERIFY(!error(input).isEmpty());
            QVERIFY(page.focus(input)); QVERIFY(!error(input).isEmpty());
            QVERIFY(errorTip(input)); QTRY_VERIFY(errorTip(input)->property("visible").toBool());
            QVERIFY(page.type(input, "192.0.2.10"));
            QCOMPARE(input->property("text").toString(), QString("192.0.2.10"));
            QCOMPARE(page.draft(input), QString("192.0.2.10"));
            QTRY_COMPARE(input->property("maximumLength").toInt(), 15);
            QVERIFY(error(input).isEmpty());
            QTest::keyClick(page.window, Qt::Key_Tab); QTRY_VERIFY(!input->hasActiveFocus());
        }
        QVERIFY2(page.warnings.isEmpty(), page.warnings.isEmpty() ? "" : qPrintable(page.warnings.first().toString()));
    }

    void clearedAddressRejected_data()
    {
        QTest::addColumn<QString>("mode"); QTest::addColumn<bool>("server");
        QTest::newRow("104") << QString("master_station_simulation") << false;
        QTest::newRow("61850") << QString("sequence_forwarding") << true;
    }

    void clearedAddressRejected()
    {
        QFETCH(QString, mode); QFETCH(bool, server);
        NetworkInputPage page; QVERIFY(page.open(mode));
        if (server) {
            page.network->setField("netcard", "eth0");
            page.network->setField("ip", "192.0.2.10"); page.network->setField("mask", "255.255.255.0");
            page.network->setReceiver(0, "ip", "192.0.2.21"); page.network->setReceiver(1, "ip", "203.0.113.30");
        } else page.network->setChannel(0, true, "192.0.2.10");
        auto *input = page.item(server ? "cmb_network_card_a" : "le_network_104_0"); QVERIFY(input);
        auto *button = page.item("btn_network_establish"); QVERIFY(button);
        const auto saved = page.fixture.rows(server ? "SELECT * FROM protocol_61850_config" : "SELECT * FROM iec104_config");
        if (server) page.network->setField("ip", "");
        else {
            QVERIFY(page.type(input, "")); QCOMPARE(input->property("text").toString(), QString());
            QCOMPARE(page.draft(input), QString()); QVERIFY(input->hasActiveFocus());
        }
        QSignalSpy clicked(button, SIGNAL(clicked())); QVERIFY(clicked.isValid());
        QTRY_VERIFY(button->isEnabled() && page.reveal(button));
        QTest::mouseClick(page.window, Qt::LeftButton, Qt::NoModifier,
                          button->mapToScene(QPointF(button->width() / 2, button->height() / 2)).toPoint());
        QTRY_COMPARE(clicked.size(), 1);
        auto *dialog = page.window->findChild<QObject *>("dlg_network_invalid_configuration"); QVERIFY(dialog);
        QTRY_VERIFY(dialog->property("opened").toBool());
        auto *message = page.item("lbl_network_invalid_configuration"); QVERIFY(message);
        QCOMPARE(message->property("text").toString(), page.network->startupDetail());
        QVERIFY(!message->property("text").toString().isEmpty());
        QVERIFY(QMetaObject::invokeMethod(dialog, "close")); QTRY_VERIFY(input->hasActiveFocus());
        if (server) QCOMPARE(page.network->fields().value("ip").toString(), QString());
        else { QVERIFY(!page.draft(input).size()); QTRY_VERIFY(!error(input).isEmpty()); }
        QVERIFY(!(server ? page.network->serverMessage() : page.network->clientMessage()).isEmpty());
        QVERIFY(!page.network->busy()); QVERIFY(!page.network->active104()); QVERIFY(!page.network->activeServer());
        QVERIFY(page.network->preview().isEmpty());
        QCOMPARE(page.fixture.rows(server ? "SELECT * FROM protocol_61850_config" : "SELECT * FROM iec104_config"), saved);
        QVERIFY2(page.warnings.isEmpty(), page.warnings.isEmpty() ? "" : qPrintable(page.warnings.first().toString()));
    }

    void iedCountSummary_data()
    {
        QTest::addColumn<int>("width");
        QTest::addColumn<bool>("savedSubset");
        QTest::addColumn<int>("iedCount");
        QTest::newRow("wide-all") << 1800 << false << 2;
        QTest::newRow("narrow-all") << 820 << false << 2;
        QTest::newRow("wide-saved-subset") << 1800 << true << 2;
        QTest::newRow("narrow-saved-subset") << 820 << true << 2;
        QTest::newRow("wide-fifty-ieds") << 1800 << false << 50;
    }
    void iedCountSummary()
    {
        QFETCH(int, width); QFETCH(bool, savedSubset); QFETCH(int, iedCount);
        NetworkInputPage page;
        QVERIFY(page.open("station_remote_check", width, 1000, savedSubset ? QStringList{"IED2"} : QStringList{}, iedCount));
        auto *count = page.item("lbl_network_ied_count"); QVERIFY(count); QVERIFY(count->isVisible());
        const int selected = savedSubset ? 1 : iedCount;
        QCOMPARE(page.network->fields().value("selectedCount").toInt(), selected);
        QCOMPARE(count->property("text").toString(), QString::number(selected) + " 台");
        auto *details = page.item("btn_network_ieds"); QVERIFY(details); QVERIFY(details->isEnabled());
        auto *search = page.item("le_network_ied_search"); QVERIFY(search); QVERIFY(!search->isVisible());
        const auto scope = page.network->ieds();
        QVERIFY(page.click(details)); QTRY_VERIFY(details->property("expanded").toBool());
        QTRY_VERIFY(search->isVisible()); QTRY_VERIFY(page.item("chk_network_ied_0"));
        QCOMPARE(page.network->ieds(), scope);
        QVERIFY(details->property("text").toString().contains("单网"));
        for (int index = 0; index < qMin(2, iedCount); ++index) {
            auto *ied = page.item(QString("chk_network_ied_%1").arg(index)); QVERIFY(ied);
            QCOMPARE(ied->property("checked").toBool(), scope[index].toMap().value("selected").toBool());
        }
        page.network->setField("dual", true);
        QCOMPARE(page.network->fields().value("selectedCount").toInt(), selected);
        QCOMPARE(page.network->ieds(), scope);
        QCOMPARE(count->property("text").toString(), QString::number(selected) + " 台");
        QVERIFY(details->property("text").toString().contains("双网"));
        page.network->setField("dual", false);
        QCOMPARE(page.network->fields().value("selectedCount").toInt(), selected);
        QCOMPARE(page.network->ieds(), scope);
        QVERIFY(page.click(details)); QTRY_VERIFY(!search->isVisible());
        QCOMPARE(page.network->ieds(), scope);
        for (const auto &ied : scope) page.network->selectIed(ied.toMap().value("name").toString(), false);
        QCOMPARE(page.network->fields().value("selectedCount").toInt(), 0);
        auto *restore = page.item("btn_network_restore_ieds"); QVERIFY(restore); QTRY_VERIFY(restore->isVisible());
        QVERIFY(restore->isEnabled()); QVERIFY(page.reveal(restore));
        QTest::mouseClick(page.window, Qt::LeftButton, Qt::NoModifier,
            restore->mapToScene(QPointF(restore->width() / 2, restore->height() / 2)).toPoint());
        QTRY_COMPARE(page.network->fields().value("selectedCount").toInt(), iedCount);
        QTRY_VERIFY(!restore->isVisible());
        QCOMPARE(count->property("text").toString(), QString::number(iedCount) + " 台");
        QVERIFY(page.capture(QString(".iedcount.%1x%2").arg(iedCount).arg(width))); QVERIFY(page.warnings.isEmpty());
    }

    void iedSearchAndSelection_data()
    {
        QTest::addColumn<int>("width");
        QTest::newRow("wide") << 1800; QTest::newRow("narrow") << 820;
    }

    void iedSearchAndSelection()
    {
        QFETCH(int, width);
        NetworkInputPage page; QVERIFY(page.open("station_remote_check", width, 1000));
        auto *details = page.item("btn_network_ieds"); QVERIFY(details); QVERIFY(page.click(details));
        QTRY_VERIFY(page.item("chk_network_ied_0"));
        const auto first = page.network->ieds().first().toMap();
        const auto second = page.network->ieds().last().toMap();
        auto *a = page.item("lbl_network_ied_a_0"); auto *b = page.item("lbl_network_ied_b_0");
        QVERIFY(a); QVERIFY(b); QVERIFY(a->isVisible()); QVERIFY(!b->isVisible());
        QCOMPARE(a->property("text").toString(), QString("A 网 ") + first.value("ip").toString());
        QVERIFY(page.click(page.item("chk_network_ied_0")));
        QTRY_COMPARE(page.network->fields().value("selectedCount").toInt(), 1);
        QVERIFY(!page.network->ieds().first().toMap().value("selected").toBool());
        const auto selectedScope = page.network->ieds();
        auto *search = page.item("le_network_ied_search"); QVERIFY(search);
        QVERIFY(page.type(search, " " + second.value("name").toString().toLower() + " "));
        QTRY_VERIFY(page.item("chk_network_ied_1") && page.item("chk_network_ied_1")->isVisible());
        QTRY_VERIFY(!page.item("chk_network_ied_0") || !page.item("chk_network_ied_0")->isVisible());
        QCOMPARE(page.network->ieds(), selectedScope);
        QVERIFY(page.type(search, first.value("ip").toString()));
        QTRY_VERIFY(page.item("chk_network_ied_0") && page.item("chk_network_ied_0")->isVisible());
        QVERIFY(!page.item("chk_network_ied_0")->property("checked").toBool());
        page.network->setField("dual", true);
        QTRY_VERIFY(page.item("lbl_network_ied_b_0") && page.item("lbl_network_ied_b_0")->isVisible());
        QCOMPARE(page.item("lbl_network_ied_a_0")->property("text").toString(), first.value("ip").toString());
        QCOMPARE(page.item("lbl_network_ied_b_0")->property("text").toString(),
                 first.value("ipB").toString());
        QVERIFY(page.type(search, first.value("ipB").toString()));
        QTRY_VERIFY(page.item("chk_network_ied_0") && page.item("chk_network_ied_0")->isVisible());
        QCOMPARE(page.network->ieds(), selectedScope);
        page.network->setField("dual", false);
        QTRY_VERIFY(page.item("lbl_network_ied_empty") && page.item("lbl_network_ied_empty")->isVisible());
        QCOMPARE(page.network->ieds(), selectedScope);
        QVERIFY(page.type(search, "does-not-match"));
        QTRY_VERIFY(page.item("lbl_network_ied_empty")->isVisible());
        auto *all = page.item("btn_network_ied_all"); QVERIFY(all); QVERIFY(all->isEnabled());
        QCOMPARE(all->property("checkState").toInt(), int(Qt::PartiallyChecked));
        QVERIFY(page.click(all)); QTRY_COMPARE(page.network->fields().value("selectedCount").toInt(), 2);
        for (const auto &ied : page.network->ieds()) QVERIFY(ied.toMap().value("selected").toBool());
        QCOMPARE(all->property("checkState").toInt(), int(Qt::Checked));
        QVERIFY(page.click(all)); QTRY_COMPARE(page.network->fields().value("selectedCount").toInt(), 0);
        for (const auto &ied : page.network->ieds()) QVERIFY(!ied.toMap().value("selected").toBool());
        QCOMPARE(all->property("checkState").toInt(), int(Qt::Unchecked));
        QVERIFY(page.type(search, ""));
        QTRY_VERIFY(page.item("chk_network_ied_0") && page.item("chk_network_ied_1"));
        QVERIFY(!page.item("lbl_network_ied_empty")->isVisible());
        QVERIFY(!page.item("chk_network_ied_0")->property("checked").toBool());
        QVERIFY(!page.item("chk_network_ied_1")->property("checked").toBool());
        QVERIFY(page.click(page.item("chk_network_ied_1")));
        QTRY_COMPARE(page.network->fields().value("selectedCount").toInt(), 1);
        QVERIFY(page.network->ieds().last().toMap().value("selected").toBool());
        QVERIFY(!page.network->ieds().first().toMap().value("selected").toBool());
        QVERIFY(page.capture(QString(".ieds.%1").arg(width))); QVERIFY(page.warnings.isEmpty());
    }

    void iedModelSelectionUpdatesOnlyChangedRows()
    {
        NetworkIedModel model;
        QAbstractItemModelTester tester(&model, QAbstractItemModelTester::FailureReportingMode::QtTest);
        QCOMPARE(model.rowCount(), 0); QVERIFY(model.snapshot().isEmpty());
        QVERIFY(!model.data({}, NetworkIedModel::NameRole).isValid());
        QVERIFY(!model.setSelected(0, true)); QVERIFY(!model.setAllSelected(true));
        model.replace({QVariantMap{{"name", "IED1"}, {"ip", "192.0.2.1"}, {"ip_b", "198.51.100.1"}},
                       QVariantMap{{"name", "IED2"}, {"ip", "192.0.2.2"}},
                       QVariantMap{{"name", "IED3"}, {"ip", "192.0.2.3"}}}, {"IED2"});
        QCOMPARE(model.rowCount(), 3); QCOMPARE(model.rowCount(model.index(0)), 0);
        QCOMPARE(model.rowForName("IED2"), 1); QCOMPARE(model.rowForName("missing"), -1);
        QVERIFY(model.isSelected(1)); QVERIFY(!model.isSelected(-1));
        QVERIFY(!model.snapshot()[0].toMap().value("selected").toBool());
        QCOMPARE(model.data(model.index(0), NetworkIedModel::IpBRole).toString(), QString("198.51.100.1"));
        QVERIFY(!model.data(model.index(0), -1).isValid());
        QSignalSpy changes(&model, &QAbstractItemModel::dataChanged);
        QSignalSpy resets(&model, &QAbstractItemModel::modelReset);
        QVERIFY(model.setSelected(0, true)); QCOMPARE(changes.size(), 1);
        QVERIFY(model.snapshot()[0].toMap().value("selected").toBool());
        QCOMPARE(changes.first()[0].value<QModelIndex>(), model.index(0));
        QCOMPARE(changes.first()[1].value<QModelIndex>(), model.index(0));
        QCOMPARE(changes.first()[2].value<QList<int>>(), QList<int>{NetworkIedModel::SelectedRole});
        QVERIFY(!model.setSelected(0, true)); QVERIFY(!model.setSelected(-1, true));
        QVERIFY(!model.setSelected(3, true)); QCOMPARE(changes.size(), 1);
        QVERIFY(model.setAllSelected(true)); QCOMPARE(changes.size(), 2);
        QVERIFY(!model.setAllSelected(true)); QCOMPARE(changes.size(), 2);
        QVERIFY(model.setAllSelected(false)); QCOMPARE(changes.size(), 3);
        QCOMPARE(resets.size(), 0);
        for (const auto &row : model.snapshot()) QVERIFY(!row.toMap().value("selected").toBool());
        model.replace({}, {}); QCOMPARE(resets.size(), 1);
        QCOMPARE(model.rowCount(), 0); QCOMPARE(model.rowForName("IED1"), -1);
        QVERIFY(!model.setSelected(0, true)); QVERIFY(!model.setAllSelected(false));
    }

    void iedSelectionAvoidsCommunicationRefresh()
    {
        NetworkInputPage page; QVERIFY(page.open("station_remote_check", 1800, 1000, {}, 50));
        QVERIFY(page.click(page.item("btn_network_ieds")));
        QTRY_VERIFY(page.item("chk_network_ied_0"));
        const QPointer<QQuickItem> first = page.item("chk_network_ied_0");
        auto *automatic = page.imports.simulation()->property("automatic").value<QObject *>(); QVERIFY(automatic);
        auto *table = automatic->property("table").value<QAbstractItemModel *>(); QVERIFY(table);
        QSignalSpy resets(table, &QAbstractItemModel::modelReset);
        QSignalSpy communication(page.network, &NetworkPageState::changed);
        QSignalSpy navigation(&page.imports, &ImportPageState::workflowNavigationChanged);
        auto *iedModel = page.network->iedModel();
        QSignalSpy iedResets(iedModel, &QAbstractItemModel::modelReset);
        QSignalSpy rowChanges(iedModel, &QAbstractItemModel::dataChanged);
        QVERIFY(page.click(first));
        QCOMPARE(page.network->fields().value("selectedCount").toInt(), 49);
        QVERIFY(!page.network->ieds().first().toMap().value("selected").toBool());
        QCOMPARE(communication.size(), 0);
        QCOMPARE(navigation.size(), 0);
        QCOMPARE(resets.size(), 0);
        QCOMPARE(iedResets.size(), 0); QCOMPARE(rowChanges.size(), 1);
        QCOMPARE(rowChanges.first()[0].value<QModelIndex>(), iedModel->index(0, 0));
        QCOMPARE(rowChanges.first()[1].value<QModelIndex>(), iedModel->index(0, 0));
        QCOMPARE(rowChanges.first()[2].value<QList<int>>(), QList<int>{NetworkIedModel::SelectedRole});
        QVERIFY(first); QCOMPARE(page.item("chk_network_ied_0"), first.data());
        QVERIFY(!first->property("checked").toBool());
        page.network->selectIed("missing", true);
        page.network->selectIed(page.network->ieds().first().toMap().value("name").toString(), false);
        QCOMPARE(rowChanges.size(), 1);

        const auto last = page.network->ieds().last().toMap();
        QVERIFY(page.type(page.item("le_network_ied_search"), " " + last.value("name").toString().toLower() + " "));
        QTRY_COMPARE(iedModel->rowCount(), 1);
        QTRY_VERIFY(page.item("chk_network_ied_49"));
        const QPointer<QQuickItem> filtered = page.item("chk_network_ied_49"); QVERIFY(filtered);
        rowChanges.clear();
        QVERIFY(page.click(filtered));
        QCOMPARE(page.network->fields().value("selectedCount").toInt(), 48);
        QCOMPARE(rowChanges.size(), 1);
        QCOMPARE(rowChanges.first()[0].value<QModelIndex>(), iedModel->index(0, 0));
        QCOMPARE(rowChanges.first()[1].value<QModelIndex>(), iedModel->index(0, 0));
        QVERIFY(!filtered->property("checked").toBool());
        QVERIFY(page.click(page.item("btn_network_ied_all")));
        QCOMPARE(page.network->fields().value("selectedCount").toInt(), 50);
        QVERIFY(filtered->property("checked").toBool());
        QVERIFY(page.click(page.item("btn_network_ied_all")));
        QCOMPARE(page.network->fields().value("selectedCount").toInt(), 0);
        for (const auto &row : page.network->ieds()) QVERIFY(!row.toMap().value("selected").toBool());
        QVERIFY(page.click(page.item("btn_network_restore_ieds")));
        QCOMPARE(page.network->fields().value("selectedCount").toInt(), 50);
        QVERIFY(filtered); QVERIFY(filtered->property("checked").toBool());
        QCOMPARE(iedModel->rowCount(), 1);
        QCOMPARE(iedResets.size(), 0); QCOMPARE(resets.size(), 0);
        QCOMPARE(communication.size(), 0); QCOMPARE(navigation.size(), 0);
        QVERIFY(page.type(page.item("le_network_ied_search"), ""));
        QTRY_COMPARE(iedModel->rowCount(), 50);
        QCOMPARE(page.network->iedCount(), 50);
        QVERIFY(page.warnings.isEmpty());
    }

    void configurationEditsPreserveIedList()
    {
        NetworkInputPage page; QVERIFY(page.open("station_remote_check", 1800, 1000, {}, 50));
        QVERIFY(page.click(page.item("btn_network_ieds")));
        QTRY_VERIFY(page.item("chk_network_ied_0"));
        const QPointer<QQuickItem> firstIed = page.item("chk_network_ied_0");
        const auto scope = page.network->ieds();
        auto receivers = page.network->receivers();
        const auto *meta = page.network->metaObject();
        QSignalSpy iedNotifications(page.network, meta->property(meta->indexOfProperty("ieds")).notifySignal());
        QSignalSpy receiverNotifications(page.network, meta->property(meta->indexOfProperty("receivers")).notifySignal());
        QVERIFY(iedNotifications.isValid()); QVERIFY(receiverNotifications.isValid());
        // Keep one large project open while exercising successive edits, including removal to zero receivers.
        for (const auto &action : {QString("sync-on"), QString("sync-off"), QString("remove-first"), QString("remove-last")}) {
            iedNotifications.clear(); receiverNotifications.clear();
            if (action.startsWith("sync-")) {
                QVERIFY(page.click(page.item("chk_network_sntp")));
                QCOMPARE(page.network->fields().value("sync").toBool(), action == "sync-on");
                QCOMPARE(page.network->receivers(), receivers);
                QCOMPARE(receiverNotifications.size(), 0);
            } else {
                const int index = action == "remove-first" ? 0 : receivers.size() - 1;
                QVERIFY(page.click(page.item(QString("btn_network_remove_receiver_%1").arg(index))));
                receivers.removeAt(index);
                QCOMPARE(page.network->receivers(), receivers);
                QCOMPARE(receiverNotifications.size(), 1);
            }
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
            QCoreApplication::processEvents();
            // Unrelated edits must not invalidate the potentially large IED snapshot.
            QCOMPARE(iedNotifications.size(), 0);
            QVERIFY2(firstIed, qPrintable(action));
            QCOMPARE(page.item("chk_network_ied_0"), firstIed.data());
            QCOMPARE(page.network->ieds(), scope);
        }
        QVERIFY(page.network->receivers().isEmpty());
        page.imports.closeProject();
        QVERIFY(page.network->ieds().isEmpty());
        QVERIFY(page.warnings.isEmpty());
    }

    void iedSearchFindsLastRow()
    {
        NetworkInputPage page; QVERIFY(page.open("station_remote_check", 1800, 1000, {}, 50));
        auto *details = page.item("btn_network_ieds"); QVERIFY(details); QVERIFY(page.click(details));
        const auto original = page.network->ieds(); QCOMPARE(original.size(), 50);
        auto *search = page.item("le_network_ied_search"); QVERIFY(search);
        // Name sorting puts IED9 last; both the final delegate and IED50 must be searchable.
        for (const auto &name : {original.last().toMap().value("name").toString(), QString("IED50")}) {
            int index = -1;
            for (int row = 0; row < original.size(); ++row)
                if (original[row].toMap().value("name").toString() == name) index = row;
            QVERIFY(index >= 0);
            QVERIFY(page.type(search, name));
            const auto objectName = QString("chk_network_ied_%1").arg(index);
            QTRY_VERIFY(page.item(objectName) && page.item(objectName)->isVisible());
            QVERIFY(page.reveal(page.item(objectName)));
            QCOMPARE(page.network->ieds(), original);
        }
        const auto target = page.network->ieds();
        int targetIndex = -1;
        for (int index = 0; index < target.size(); ++index)
            if (target[index].toMap().value("name").toString() == "IED50") targetIndex = index;
        QVERIFY(targetIndex >= 0);
        QVERIFY(page.click(page.item(QString("chk_network_ied_%1").arg(targetIndex))));
        QTRY_COMPARE(page.network->fields().value("selectedCount").toInt(), 49);
        QVERIFY(!page.network->ieds()[targetIndex].toMap().value("selected").toBool());
        for (int index = 0; index < target.size(); ++index)
            if (index != targetIndex) QVERIFY(page.network->ieds()[index].toMap().value("selected").toBool());
        QVERIFY(page.warnings.isEmpty());
    }

    void iedInspectionWhileLocked_data()
    {
        QTest::addColumn<bool>("preview");
        QTest::newRow("network-preview") << true;
        QTest::newRow("import-freeze") << false;
    }

    void iedInspectionWhileLocked()
    {
        QFETCH(bool, preview);
        NetworkInputPage page; QVERIFY(page.open("station_remote_check"));
        auto *details = page.item("btn_network_ieds"); QVERIFY(details); QVERIFY(page.click(details));
        QTRY_VERIFY(page.item("chk_network_ied_0"));
        const auto scope = page.network->ieds();
        if (preview) {
            page.network->setField("netcard", "eth0");
            page.network->setReceiver(0, "ip", "192.0.2.21");
            page.network->setReceiver(1, "ip", "203.0.113.30");
            page.network->startServer(); QVERIFY(page.network->busy());
            QVERIFY(!page.item("btn_network_ied_all")->isEnabled());
            QVERIFY(!page.item("chk_network_ied_0")->isEnabled());
            QVERIFY(page.item("le_network_ied_search")->isEnabled());
            QTRY_VERIFY(!page.network->busy());
            QVERIFY2(!page.network->preview().isEmpty(), qPrintable(page.network->serverMessage()));
        } else {
            page.imports.prepareImport(1, QUrl::fromLocalFile(page.fixture.scd()));
            QVERIFY(page.network->parametersFrozen());
        }
        QVERIFY(details->isEnabled());
        auto *search = page.item("le_network_ied_search"); QVERIFY(search); QVERIFY(search->isEnabled());
        QVERIFY(!page.item("btn_network_ied_all")->isEnabled());
        QVERIFY(!page.item("chk_network_ied_0")->isEnabled());
        // The preview is modal: inspect the underlying control state without dismissing its network plan.
        QVERIFY(QMetaObject::invokeMethod(details, "clicked")); QVERIFY(!details->property("expanded").toBool());
        QVERIFY(QMetaObject::invokeMethod(details, "clicked")); QVERIFY(details->property("expanded").toBool());
        QVERIFY(search->setProperty("text", scope.last().toMap().value("name").toString()));
        QTRY_VERIFY(page.item("chk_network_ied_1") && page.item("chk_network_ied_1")->isVisible());
        QVERIFY(!page.item("chk_network_ied_1")->isEnabled());
        QCOMPARE(page.network->ieds(), scope);
        page.network->selectIed(scope.first().toMap().value("name").toString(), false);
        page.network->toggleAllIeds(); QCOMPARE(page.network->ieds(), scope);
        if (preview) page.network->confirmNetwork(false);
        else { QTRY_VERIFY(page.imports.awaitingConfirmation()); page.imports.cancelImport(); }
        QTRY_VERIFY(!page.network->parametersFrozen() && page.network->preview().isEmpty());
        QTRY_VERIFY(page.item("btn_network_ied_all")->isEnabled());
        QVERIFY(page.warnings.isEmpty());
    }
    void inactiveChannelReuse()
    {
        NetworkInputPage page; QVERIFY(page.open("master_station_simulation"));
        auto *n = page.network; n->setChannel(0, true, "192.0.2.10"); n->addChannel(); n->setChannel(1, true, "192.0.2.20");
        auto *second = page.item("le_network_104_1"); QVERIFY(second); QVERIFY(second->isVisible());
        n->setField("activeChannel", 1); n->setChannel(1, false, "192.0.2.20");
        QTRY_VERIFY(!second->isVisible()); QCOMPARE(n->fields().value("activeChannel").toInt(), 0);
        QTRY_COMPARE(page.item("cmb_network_active")->property("count").toInt(), 1);
        QVERIFY(!page.item("grp_network_active")->isVisible());
        QVERIFY(QMetaObject::invokeMethod(page.item("btn_network_add_channel"), "clicked"));
        QCOMPARE(n->channelCount(), 2); QTRY_VERIFY(second->isVisible());
        QCOMPARE(second->property("text").toString(), QString("192.0.2.20"));
        QTRY_COMPARE(page.item("cmb_network_active")->property("count").toInt(), 2);
        QVERIFY(page.item("grp_network_active")->isVisible()); QVERIFY(page.warnings.isEmpty());
    }

    void receiverDefaults_data()
    {
        QTest::addColumn<QString>("mode"); QTest::addColumn<int>("count");
        QTest::newRow("station") << QString("station_remote_check") << 2;
        QTest::newRow("master-simulation") << QString("master_station_simulation") << 2;
        QTest::newRow("master-match") << QString("master_station_point_match") << 1;
        QTest::newRow("sequence") << QString("sequence_forwarding") << 2;
    }

    void receiverDefaults()
    {
        QFETCH(QString, mode); QFETCH(int, count);
        NetworkInputPage page; QVERIFY(page.open(mode));
        const auto rows = page.network->receivers(); QCOMPARE(rows.size(), count);
        QCOMPARE(rows[0].toMap().value("role").toString(), QString("remote"));
        QVERIFY(rows[0].toMap().value("enabled").toBool());
        if (count == 2) {
            QCOMPARE(rows[1].toMap().value("role").toString(), QString("backend"));
            QVERIFY(rows[1].toMap().value("enabled").toBool());
        } else QVERIFY(!page.item("le_network_receiver_a_1"));
        QVERIFY2(page.warnings.isEmpty(), page.warnings.isEmpty() ? "" : qPrintable(page.warnings.first().toString()));
    }

    void masterDefaultSaveAndAddedBackend()
    {
        NetworkInputPage page; QVERIFY(page.open("master_station_point_match"));
        auto *network = page.network;
        QCOMPARE(network->receivers().size(), 1);
        QCOMPARE(network->receivers()[0].toMap().value("role").toString(), QString("remote"));
        network->setField("netcard", "eth0"); network->setField("ip", "192.0.2.10");
        network->setField("mask", "255.255.255.0"); network->setReceiver(0, "ip", "192.0.2.21");
        network->setChannel(0, true, "127.0.0.1");
        auto *button = page.item("btn_network_establish"); QVERIFY(button);
        QSignalSpy clicked(button, SIGNAL(clicked())); QVERIFY(clicked.isValid());
        QTRY_VERIFY(button->isEnabled() && page.reveal(button));
        QTest::mouseClick(page.window, Qt::LeftButton, Qt::NoModifier,
                          button->mapToScene(QPointF(button->width() / 2, button->height() / 2)).toPoint());
        QTRY_COMPARE(clicked.size(), 1); QTRY_VERIFY(!network->busy());
        QVERIFY2(!network->preview().isEmpty(), qPrintable(network->serverMessage()));
        QVERIFY(network->serverMessage().contains("配置已保存")); QVERIFY(!network->activeServer());
        auto saved = ChannelConfigRepository::read(page.fixture.directory.path()); QVERIFY(saved.error.isEmpty());
        Iec61850ReceiverConfig config;
        QVERIFY(Iec61850ReceiverConfigPolicy::decode(saved.server.receiverNetworkJson, &config));
        QCOMPARE(config.receivers.size(), 1); QCOMPARE(config.receivers[0].role, QString("remote"));
        QCOMPARE(config.receivers[0].ip, QString("192.0.2.21"));
        QVERIFY(saved.server.monitoringBackendClientIp.isEmpty());
        network->confirmNetwork(false); QVERIFY(network->preview().isEmpty()); QVERIFY(!network->activeServer());
        page.imports.closeProject(); QVERIFY(!page.imports.hasProject());
        page.imports.openProject(QUrl::fromLocalFile(page.fixture.directory.path()));
        QTRY_VERIFY(network->ready() && !page.imports.busy()); QCOMPARE(network->receivers().size(), 1);
        QCOMPARE(network->receivers()[0].toMap().value("ip").toString(), QString("192.0.2.21"));
        network->addReceiver(); QCOMPARE(network->receivers().size(), 2);
        network->setReceiver(1, "role", "backend"); network->setReceiver(1, "ip", "203.0.113.30");
        const auto customRows = network->receivers();
        network->startServer(); QTRY_VERIFY(!network->busy());
        QVERIFY2(!network->preview().isEmpty(), qPrintable(network->serverMessage()));
        QVERIFY(!network->activeServer());
        saved = ChannelConfigRepository::read(page.fixture.directory.path()); QVERIFY(saved.error.isEmpty());
        QVERIFY(Iec61850ReceiverConfigPolicy::decode(saved.server.receiverNetworkJson, &config));
        QCOMPARE(config.receivers.size(), 2); QCOMPARE(config.receivers[1].role, QString("backend"));
        QCOMPARE(config.receivers[1].ip, QString("203.0.113.30"));
        QCOMPARE(saved.server.monitoringBackendClientIp, QString("203.0.113.30"));
        network->confirmNetwork(false); QVERIFY(network->preview().isEmpty()); QVERIFY(!network->activeServer());
        page.imports.closeProject(); QVERIFY(!page.imports.hasProject());
        page.imports.openProject(QUrl::fromLocalFile(page.fixture.directory.path()));
        QTRY_VERIFY(network->ready() && !page.imports.busy()); QCOMPARE(network->receivers(), customRows);
        QVERIFY2(page.warnings.isEmpty(), page.warnings.isEmpty() ? "" : qPrintable(page.warnings.first().toString()));
    }

    void refreshInterfacesAcrossAccessModes()
    {
        NetworkInputPage page; QVERIFY(page.open("master_station_point_match"));
        auto *localHeading = page.item("grp_network_local_heading"); QVERIFY(localHeading);
        auto *accessHeading = page.item("grp_network_access_heading"); QVERIFY(accessHeading);
        auto *refresh = page.item("btn_network_refresh"); QVERIFY(refresh);
        auto *single = page.item("btn_network_single"); QVERIFY(single);
        auto *dual = page.item("btn_network_dual"); QVERIFY(dual);
        auto *direct = page.item("btn_network_access_direct"); QVERIFY(direct);
        auto *switchAccess = page.item("btn_network_access_switch"); QVERIFY(switchAccess);
        QSignalSpy changed(page.network, &NetworkPageState::changed);
        QVERIFY(changed.isValid());
        auto verifyRefresh = [&] {
            QVERIFY(accessHeading->isVisible()); QVERIFY(refresh->isVisible()); QVERIFY(refresh->isEnabled());
            changed.clear(); QVERIFY(page.click(refresh)); QVERIFY(!changed.isEmpty());
        };
        QVERIFY(localHeading->isVisible()); QVERIFY(single->isVisible()); QVERIFY(dual->isVisible());
        verifyRefresh();

#ifdef Q_OS_LINUX
        QVERIFY(page.click(direct)); QTRY_VERIFY(page.network->fields().value("directLink").toBool());
        QVERIFY(!localHeading->isVisible()); QVERIFY(!single->isVisible()); QVERIFY(!dual->isVisible());
        QVERIFY(page.capture(".direct-headings"));
        verifyRefresh();
        QVERIFY(page.click(switchAccess)); QTRY_VERIFY(!page.network->fields().value("directLink").toBool());
        QVERIFY(localHeading->isVisible()); QVERIFY(single->isVisible()); QVERIFY(dual->isVisible());
#else
        QVERIFY(!direct->isVisible()); QVERIFY(!switchAccess->isVisible());
#endif
        QVERIFY(page.click(dual)); QTRY_VERIFY(page.network->fields().value("dual").toBool());
        QVERIFY(localHeading->isVisible()); QVERIFY(!direct->isVisible()); QVERIFY(!switchAccess->isVisible());
        verifyRefresh();
        QVERIFY(page.click(single)); QTRY_VERIFY(!page.network->fields().value("dual").toBool());
        QVERIFY(localHeading->isVisible()); verifyRefresh();
        page.window->resize(page.window->minimumWidth(), 1000);
        QTRY_COMPARE(page.window->width(), page.window->minimumWidth());
        verifyRefresh();
        QVERIFY2(page.warnings.isEmpty(), page.warnings.isEmpty() ? "" : qPrintable(page.warnings.first().toString()));
    }

#ifdef Q_OS_LINUX
    void accessModeChangesOnlyNotifyAffectedConfiguration()
    {
        NetworkInputPage page; QVERIFY(page.open("master_station_point_match", 1800, 1000, {}, 50));
        auto *direct = page.item("btn_network_access_direct"); QVERIFY(direct);
        auto *switched = page.item("btn_network_access_switch"); QVERIFY(switched);
        const auto initialReceivers = page.network->receivers();
        QCOMPARE(initialReceivers.size(), 1);
        QSignalSpy changed(page.network, &NetworkPageState::changed);
        QSignalSpy fields(page.network, &NetworkPageState::fieldsChanged);
        QSignalSpy receivers(page.network, &NetworkPageState::receiversChanged);
        QVERIFY(page.click(direct));
        QVERIFY(page.network->fields().value("directLink").toBool());
        QCOMPARE(page.network->receivers().size(), 2);
        QCOMPARE(page.network->receivers().first(), initialReceivers.first());
        QCOMPARE(changed.size(), 0); QCOMPARE(fields.size(), 1); QCOMPARE(receivers.size(), 1);
        QVERIFY(page.click(direct));
        QVERIFY(direct->property("checked").toBool());
        QCOMPARE(changed.size(), 0); QCOMPARE(fields.size(), 2); QCOMPARE(receivers.size(), 1);
        QVERIFY(page.click(switched));
        QVERIFY(!page.network->fields().value("directLink").toBool());
        QCOMPARE(changed.size(), 0); QCOMPARE(fields.size(), 3); QCOMPARE(receivers.size(), 1);
        QVERIFY(page.click(direct));
        QVERIFY(page.network->fields().value("directLink").toBool());
        QCOMPARE(page.network->receivers().size(), 2);
        QCOMPARE(changed.size(), 0); QCOMPARE(fields.size(), 4); QCOMPARE(receivers.size(), 1);
        QVERIFY(page.warnings.isEmpty());
    }
#endif

    void directAccessPlatformPolicy()
    {
        NetworkInputPage page; QVERIFY(page.open("master_station_point_match"));
        auto *direct = page.item("btn_network_access_direct"); QVERIFY(direct);
#ifdef Q_OS_LINUX
        QVERIFY(page.network->fields().value("directLinkSupported").toBool());
        QVERIFY(direct->isVisible());
        page.network->setField("directLink", true);
        QVERIFY(page.network->fields().value("directLink").toBool());
#elif defined(Q_OS_WIN)
        QVERIFY(!page.network->fields().value("directLinkSupported").toBool());
        QVERIFY(!direct->isVisible());
        auto *switchAccess = page.item("btn_network_access_switch"); QVERIFY(switchAccess);
        QVERIFY(!switchAccess->isVisible());
        page.network->setField("directLink", true);
        QVERIFY(!page.network->fields().value("directLink").toBool());
        auto *sntp = page.item("grp_network_sntp"); QVERIFY(sntp); QVERIFY(sntp->isVisible());
        page.network->setField("sync", true); QVERIFY(page.network->fields().value("sync").toBool());
#endif
    }

#ifdef Q_OS_LINUX
    void directCardSelectionSurvivesFailedEstablish()
    {
        NetworkInputPage page;
        NetworkInterfaceInfo first; first.name = "eth1";
        NetworkInterfaceInfo second; second.name = "eth2";
        QVector<NetworkInterfaceInfo> interfaces{first, second};
        NetworkPageState state(&page.imports, [] { return ManagedNetworkRecoverySnapshot{}; }, {},
                               [&interfaces] { return interfaces; });
        QVERIFY(page.open("station_remote_check"));
        QTRY_VERIFY(state.ready());
        auto *root = page.item("scv_network_page");
        while (root && root->metaObject()->indexOfProperty("network") < 0) root = root->parentItem();
        QVERIFY(root); QVERIFY(root->setProperty("network", QVariant::fromValue(static_cast<QObject *>(&state))));
        const auto restore = qScopeGuard([&] { root->setProperty("network", QVariant::fromValue(static_cast<QObject *>(page.network))); });
        state.setChannel(0, true, "192.0.2.21");
        state.setField("directLink", true);
        state.setReceiver(0, "ip", "192.0.2.21");
        state.setReceiver(1, "ip", "192.0.2.22");
        auto *role1 = page.item("cmb_network_receiver_type_1"); QVERIFY(role1);
        QVERIFY(QMetaObject::invokeMethod(role1, "activated", Q_ARG(int, 0)));
        QCOMPARE(state.receivers()[0].toMap().value("role").toString(), QString("remote"));
        QCOMPARE(state.receivers()[1].toMap().value("role").toString(), QString("remote"));
        auto *card0 = page.item("cmb_network_receiver_card_0"); QVERIFY(card0);
        auto *card1 = page.item("cmb_network_receiver_card_1"); QVERIFY(card1);
        QVERIFY(page.focus(card0));
        QTest::keyClick(page.window, Qt::Key_Space);
        QTest::keyClick(page.window, Qt::Key_Down);
        QTest::keyClick(page.window, Qt::Key_Return);
        QTRY_COMPARE(state.receivers()[0].toMap().value("directInterface").toString(), QString("eth1"));
        QVERIFY(page.focus(card1));
        QTest::keyClick(page.window, Qt::Key_Space);
        QTest::keyClick(page.window, Qt::Key_Down);
        QTest::keyClick(page.window, Qt::Key_Down);
        QTest::keyClick(page.window, Qt::Key_Return);
        QTRY_COMPARE(state.receivers()[1].toMap().value("directInterface").toString(), QString("eth2"));
        NetworkInterfaceInfo added; added.name = "eth0";
        interfaces.prepend(added); state.refreshInterfaces();
        QCOMPARE(state.interfaces().size(), 3);
        QTRY_COMPARE(card0->property("count").toInt(), 3);
        QTRY_COMPARE(card0->property("currentIndex").toInt(), 1);
        QTRY_COMPARE(card1->property("currentIndex").toInt(), 2);
        interfaces.removeAt(1); state.refreshInterfaces();
        QTRY_COMPARE(card0->property("currentIndex").toInt(), -1);
        QCOMPARE(card0->property("displayText").toString(), QString("eth1"));
        QTRY_COMPARE(card1->property("currentIndex").toInt(), 1);
        interfaces = {second, first}; state.refreshInterfaces();
        QTRY_COMPARE(card0->property("currentIndex").toInt(), 1);
        QTRY_COMPARE(card1->property("currentIndex").toInt(), 0);
        interfaces = {first, second}; state.refreshInterfaces();
        QTRY_COMPARE(card0->property("currentIndex").toInt(), 0);
        QTRY_COMPARE(card1->property("currentIndex").toInt(), 1);
        auto *establish = page.item("btn_network_establish"); QVERIFY(establish);
        QVERIFY(page.click(establish));
        QTRY_VERIFY(state.serverMessage().contains("本机 IPv4 地址不能为空"));
        QCOMPARE(state.receivers()[0].toMap().value("directInterface").toString(), QString("eth1"));
        QCOMPARE(state.receivers()[1].toMap().value("directInterface").toString(), QString("eth2"));
        QCOMPARE(card0->property("displayText").toString(), QString("eth1"));
        QCOMPARE(card1->property("displayText").toString(), QString("eth2"));
        QVERIFY2(page.warnings.isEmpty(), page.warnings.isEmpty() ? "" : qPrintable(page.warnings.first().toString()));
    }
    void directAccessAddsSecondReceiverOnce()
    {
        NetworkInputPage page; QVERIFY(page.open("master_station_point_match"));
        auto *direct = page.item("btn_network_access_direct"); QVERIFY(direct);
        auto *switched = page.item("btn_network_access_switch"); QVERIFY(switched);
        QCOMPARE(page.network->receivers().size(), 1);
        QVERIFY(page.click(direct));
        QTRY_COMPARE(page.network->receivers().size(), 2);
        auto *second = page.item("le_network_receiver_a_1"); QVERIFY(second);
        QVERIFY(second->isVisible()); QVERIFY(second->property("text").toString().isEmpty());
        auto *remove = page.item("btn_network_remove_receiver_1"); QVERIFY(remove);
        QVERIFY(page.click(remove)); QCOMPARE(page.network->receivers().size(), 1);
        QVERIFY(page.click(switched)); QVERIFY(page.click(direct));
        QCOMPARE(page.network->receivers().size(), 1);
        QVERIFY2(page.warnings.isEmpty(), page.warnings.isEmpty() ? "" : qPrintable(page.warnings.first().toString()));
    }

    void singleNetworkDirectReceivers()
    {
        NetworkInputPage page; QVERIFY(page.open("master_station_point_match"));
        auto *network = page.network;
        network->setField("netcard", "eth0"); network->setField("ip", "192.0.2.10");
        network->setField("mask", "255.255.255.0");
        network->setReceiver(0, "ip", "192.0.2.21");
        network->setReceiver(0, "directInterface", "eth0");
        network->addReceiver(); network->setReceiver(1, "ip", "192.0.2.22");
        network->setReceiver(1, "directInterface", "eth1");
        network->setField("sync", true); network->setField("sntpIp", "192.0.2.90");
        network->setField("sntpCard", "eth1");

        auto *direct = page.item("btn_network_access_direct"); QVERIFY(direct);
        auto *sntp = page.item("grp_network_sntp"); QVERIFY(sntp);
        auto *serviceCard = page.item("cmb_network_card_a"); QVERIFY(serviceCard);
        auto *serverProtocol = page.item("btn_network_server_protocol"); QVERIFY(serverProtocol);
        QVERIFY(QMetaObject::invokeMethod(serverProtocol, "clicked"));
        auto *mask = page.item("le_network_mask"); QVERIFY(mask);
        auto *card0 = page.item("cmb_network_receiver_card_0"); QVERIFY(card0);
        auto *card1 = page.item("cmb_network_receiver_card_1"); QVERIFY(card1);
        QVERIFY(!network->fields().value("directLink").toBool());
        QVERIFY(sntp->isVisible()); QVERIFY(serviceCard->isVisible()); QVERIFY(mask->isVisible()); QVERIFY(!card0->isVisible());
        QVERIFY(QMetaObject::invokeMethod(direct, "clicked"));
        QTRY_VERIFY(network->fields().value("directLink").toBool());
        QTRY_VERIFY(!sntp->isVisible()); QTRY_VERIFY(!serviceCard->isVisible()); QTRY_VERIFY(!mask->isVisible());
        QTRY_VERIFY(card0->isVisible()); QTRY_VERIFY(card1->isVisible());
        network->setField("sync", false);
        QVERIFY(network->fields().value("sync").toBool());
        network->setField("dual", true);
        QVERIFY(!network->fields().value("dual").toBool());

        network->setField("directLink", false);
        QVERIFY(network->fields().value("sync").toBool()); QTRY_VERIFY(sntp->isVisible());
        QTRY_VERIFY(serviceCard->isVisible()); QTRY_VERIFY(mask->isVisible());
        network->setField("directLink", true);
        QTRY_VERIFY(!serviceCard->isVisible());
        QCOMPARE(network->receivers()[1].toMap().value("directInterface").toString(), QString("eth1"));
        network->setField("directLink", false);
        QVERIFY(network->fields().value("sync").toBool());
        network->setField("dual", true); QVERIFY(network->fields().value("dual").toBool());
        network->setField("directLink", true); QVERIFY(!network->fields().value("directLink").toBool());
        network->setField("dual", false); network->setField("directLink", true);
        QCOMPARE(network->receivers()[1].toMap().value("directInterface").toString(), QString("eth1"));
        QVERIFY2(page.warnings.isEmpty(), page.warnings.isEmpty() ? "" : qPrintable(page.warnings.first().toString()));
    }
#endif

    void savedReceiverConfigurations_data()
    {
        QTest::addColumn<QString>("mode"); QTest::addColumn<int>("count");
        QTest::newRow("master-single-backend") << QString("master_station_point_match") << 1;
        QTest::newRow("master-multiple") << QString("master_station_point_match") << 3;
        QTest::newRow("master-empty-list") << QString("master_station_point_match") << 0;
        QTest::newRow("station-single-backend") << QString("station_remote_check") << 1;
        QTest::newRow("sequence-empty-list") << QString("sequence_forwarding") << 0;
    }

    void savedReceiverConfigurations()
    {
        QFETCH(QString, mode); QFETCH(int, count);
        NetworkInputPage page; QVERIFY(page.open(mode));
        page.imports.closeProject(); QVERIFY(!page.imports.hasProject());
        const auto snapshot = ChannelConfigRepository::read(page.fixture.directory.path()); QVERIFY(snapshot.error.isEmpty());
        Iec61850ReceiverConfig config; config.switchInterface = "eth0";
        QVariantList expected;
        for (int i = 0; i < count; ++i) {
            const auto name = QString("custom receiver %1").arg(i);
            const QString role = i == 1 ? "remote" : "backend";
            const auto ip = QString("192.0.2.%1").arg(30 + i), ipB = QString("198.51.100.%1").arg(30 + i);
            const bool enabled = i != 2;
            config.receivers.append({name, role, ip, ipB, {}, enabled});
            expected.append(QVariantMap{{"name", name}, {"role", role}, {"ip", ip}, {"ipB", ipB}, {"directInterface", QString()}, {"enabled", enabled}});
        }
        auto server = snapshot.server;
        server.netcard = "eth0"; server.localIp = "192.0.2.10"; server.localMask = "255.255.255.0";
        server.receiverNetworkJson = Iec61850ReceiverConfigPolicy::encode(config);
        server.remoteDeviceClientIp = "192.0.2.201"; server.monitoringBackendClientIp = "203.0.113.202";
        ChannelConfigStore store; store.setDatabase(page.fixture.db);
        QString saveError; QVERIFY2(store.saveProtocol61850Config(1, server, &saveError), qPrintable(saveError));
        page.imports.openProject(QUrl::fromLocalFile(page.fixture.directory.path()));
        QTRY_VERIFY(page.network->ready() && !page.imports.busy());
        QCOMPARE(page.network->receivers(), expected);
        QCOMPARE(page.fixture.scalar("SELECT receiver_network_json FROM protocol_61850_config").toString(), server.receiverNetworkJson);
        if (count == 0) {
            page.network->startServer(); QVERIFY(page.network->serverMessage().contains("请至少启用一个接收方"));
            QVERIFY(!page.network->busy()); QVERIFY(page.network->preview().isEmpty()); QVERIFY(!page.network->activeServer());
            QCOMPARE(page.network->receivers(), expected);
        }
        QVERIFY2(page.warnings.isEmpty(), page.warnings.isEmpty() ? "" : qPrintable(page.warnings.first().toString()));
    }

    void legacyReceiverDefaults_data()
    {
        QTest::addColumn<QString>("backend"); QTest::addColumn<int>("count");
        QTest::newRow("empty") << QString() << 1;
        QTest::newRow("whitespace") << QString(" \t ") << 1;
        QTest::newRow("explicit-backend") << QString("203.0.113.30") << 2;
    }

    void legacyReceiverDefaults()
    {
        QFETCH(QString, backend); QFETCH(int, count);
        NetworkInputPage page; QVERIFY(page.open("master_station_point_match"));
        page.imports.closeProject(); QVERIFY(!page.imports.hasProject());
        const auto snapshot = ChannelConfigRepository::read(page.fixture.directory.path()); QVERIFY(snapshot.error.isEmpty());
        auto server = snapshot.server; server.receiverNetworkJson.clear();
        server.remoteDeviceClientIp = "192.0.2.21"; server.monitoringBackendClientIp = backend;
        ChannelConfigStore store; store.setDatabase(page.fixture.db);
        QString saveError; QVERIFY2(store.saveProtocol61850Config(1, server, &saveError), qPrintable(saveError));
        page.imports.openProject(QUrl::fromLocalFile(page.fixture.directory.path()));
        QTRY_VERIFY(page.network->ready() && !page.imports.busy());
        const auto rows = page.network->receivers(); QCOMPARE(rows.size(), count);
        QCOMPARE(rows[0].toMap().value("role").toString(), QString("remote"));
        QCOMPARE(rows[0].toMap().value("ip").toString(), QString("192.0.2.21"));
        if (count == 2) {
            QCOMPARE(rows[1].toMap().value("role").toString(), QString("backend"));
            QCOMPARE(rows[1].toMap().value("ip").toString(), backend);
        } else QVERIFY(!page.item("le_network_receiver_a_1"));
        QVERIFY(page.fixture.scalar("SELECT receiver_network_json FROM protocol_61850_config").toString().isEmpty());
        QVERIFY2(page.warnings.isEmpty(), page.warnings.isEmpty() ? "" : qPrintable(page.warnings.first().toString()));
    }
};

int main(int argc, char **argv)
{
    QGuiApplication application(argc, argv);
    auto arguments = application.arguments();
    if (arguments.removeAll("--dataflow") > 0) {
        QmlNetworkDataFlowTest test;
        return QTest::qExec(&test, arguments);
    }
    QmlNetworkInputTest test;
    return QTest::qExec(&test, arguments);
}
#include "qmlnetworkinputtest.moc"
