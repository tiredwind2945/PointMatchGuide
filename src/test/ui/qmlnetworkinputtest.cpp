#include "test/projectdata/qmlimportfixture.h"
#include "pointmatch/masterstationpointmatch/store/masterstationpointmatchstore.h"
#include "store/configuration/channelconfigstore.h"
#include "ui/qml/states/importpagestate.h"
#include "ui/qml/states/networkpagestate.h"
#include "ui/qml/states/workflowstate.h"
#include "ui/qml/states/masterstationmonitor.h"
#include "ui/qml/states/preacceptancestate.h"
#include "ui/qml/states/masterstationpointmatchstate.h"
#include "test/ui/networktestfixture.h"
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
#include <QJsonDocument>
#include <QProcess>

namespace {
QQuickItem *find(QQuickItem *root, const QString &name)
{
    if (root->objectName() == name) return root;
    for (auto *child : root->childItems())
        if (auto *item = find(child, name)) return item;
    return nullptr;
}

QQuickItem *findVisible(QQuickItem *root, const QString &name)
{
    if (root->objectName() == name && root->isVisible()) return root;
    for (auto *child : root->childItems())
        if (auto *item = findVisible(child, name)) return item;
    return nullptr;
}

struct NetworkInputPage
{
    ProjectFixture fixture;
    QList<QJsonObject> networkRequests;
    ImportPageState imports;
    WorkflowState workflow;
    QList<QQmlError> warnings;
    QQmlApplicationEngine engine;
    NetworkPageState *network = nullptr;
    QQuickWindow *window = nullptr;
    bool controlledNetwork = false;

    explicit NetworkInputPage(bool controlled = false, ImportPageState::NetworkFactory factory = {})
        : imports(nullptr, nullptr, nullptr, nullptr, nullptr,
                  controlled ? NetworkTestFixture::factory(&networkRequests) : std::move(factory)),
          controlledNetwork(controlled) {}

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
            QJsonArray devices;
            devices.append(QJsonObject{{"id", "remote-1"}, {"role", "remote"}, {"enabled", true}});
            devices.append(QJsonObject{{"id", "backend-1"}, {"role", "backend"}, {"enabled", true}});
            saved.client.deviceConfigJson = QString::fromUtf8(QJsonDocument(QJsonObject{
                {"version", 1}, {"devices", devices}, {"currentDeviceId", "remote-1"}, {"sntpSide", "other"}
            }).toJson(QJsonDocument::Compact));
            if (!ChannelConfigRepository::saveUnified(fixture.directory.path(), saved.client, saved.server, true).isEmpty()) return false;
        }
        if (controlledNetwork && NetworkTestFixture::localAddress().isEmpty()) return false;
        network = qobject_cast<NetworkPageState *>(imports.network());
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        if (!network || !QTest::qWaitFor([&] { return network->ready() && !imports.busy(); })) return false;
        if (controlledNetwork) NetworkTestFixture::selectSeparateCards(network);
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
        return QTest::qWaitFor([&] { return item("scv_network_devices") && item("scv_network_devices")->isVisible()
            && item("scv_network_devices")->height() > 0; });
    }

    QQuickItem *item(const QString &name) const
    {
        if (auto *dialog = window->findChild<QObject *>("dlg_network_settings")) {
            auto *content = dialog->property("contentItem").value<QQuickItem *>();
            if (content) {
                if (auto *result = findVisible(content, name)) return result;
                if (auto *result = find(content, name)) return result;
            }
        }
        if (auto *result = findVisible(window->contentItem(), name)) return result;
        return find(window->contentItem(), name);
    }

    bool open104Settings()
    {
        if (!click(item("btn_network_settings"))) return false;
        return QTest::qWaitFor([&] { auto *input = item("le_network_settings_port104"); return input && input->isVisible(); });
    }

    bool openIedSettings()
    {
        if (!click(item("btn_network_settings"))) return false;
        if (!QTest::qWaitFor([&] { auto *tab = item("btn_network_settings_61850"); return tab && tab->isVisible(); })) return false;
        return click(item("btn_network_settings_61850"));
    }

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
        if (!input) return false;
        QList<QQuickItem *> ancestors;
        for (auto *item = input; item; item = item->parentItem()) ancestors.prepend(item);
        // Newly visible layouts can still have overlapping pre-polish geometry.
        for (auto *item : ancestors) item->ensurePolished();
        if (!input->isEnabled() || !QTest::qWaitFor([&] { return reveal(input); })) return false;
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
        const QString devicePrefix = "le_network_device_104_";
        if (name.startsWith(devicePrefix))
            return network->devices().at(name.mid(devicePrefix.size()).toInt()).toMap().value("ip104").toString();
        for (const auto &leg : {QString("a"), QString("b")}) {
            const QString prefix = "le_network_device_" + leg + "_";
            if (name.startsWith(prefix))
                return network->devices().at(name.mid(prefix.size()).toInt()).toMap().value(leg == "a" ? "ip" : "ipB").toString();
        }
        if (name == "le_network_shared_ip") return network->fields().value("ip").toString();
        if (name == "le_network_shared_ip_b") return network->fields().value("ipB").toString();
        if (name == "le_network_device_sntp_ip") return network->fields().value("sntpIp").toString();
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
            for (const int width : {1800, 1440, 820})
                QTest::newRow(qPrintable(mode + QString::number(width))) << mode << width;
        }
        QTest::newRow("unsupported") << QString("unknown_mode") << 820;
    }

    void dataFlowPreview()
    {
        QFETCH(QString, mode); QFETCH(int, width);
        const bool supported = mode != "unknown_mode";
        NetworkInputPage page; QVERIFY(page.open(supported ? mode : QString("station_remote_check"), width, width == 820 ? 720 : width == 1440 ? 900 : 1000));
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
        if (!qEnvironmentVariableIsEmpty("PMG_QML_NETWORK_INPUT_CAPTURE_DIR")) QTest::qWait(300);
        QVERIFY(page.capture(QString(".page.%1").arg(width)));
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
        const auto buttonTop = button->mapToScene(QPointF()).y();
        const auto buttonBottom = button->mapToScene(QPointF(0, button->height())).y();
        const bool above = bounds.bottom() < buttonTop;
        QVERIFY(above || bounds.top() > buttonBottom);
        QTRY_VERIFY(loader->width() >= 250 && loader->height() >= 150);
        // Crossing the gap and reading the illustration keeps it open without stealing focus.
        QVERIFY(!popup->property("activeFocus").toBool());
        QTest::mouseMove(page.window, QPoint(buttonCenter.x(), above ? int(buttonTop - 4) : int(buttonBottom + 4)));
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
            page.window->resize(1440, 900);
            QTRY_VERIFY(QRectF(0, 0, 1440, 900).contains(QRectF(button->mapToScene({}), QSizeF(button->width(), button->height()))));
            QTRY_VERIFY(QRectF(0, 0, 1440, 900).contains(QRectF(preview->mapToScene({}), QSizeF(preview->width(), preview->height()))));
            QTRY_VERIFY(preview->mapToScene({}).y() >= page.item("frm_window_titlebar")->height());
            QTRY_VERIFY(preview->mapToScene(QPointF(0, preview->height())).y() < button->mapToScene({}).y()
                        || preview->mapToScene({}).y() > button->mapToScene(QPointF(0, button->height())).y());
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

class QmlNetworkDeviceInteractionTest : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QQuickStyle::setStyle("Basic");
    }

    void currentChannelFollowsEnabledDevices()
    {
        NetworkInputPage page; QVERIFY(page.open("master_station_simulation"));
        QVERIFY(page.click(page.item("btn_network_add_remote")));
        QCOMPARE(page.network->devices().size(), 2);
        QVERIFY(page.click(page.item("chk_network_device_enabled_1")));
        QVERIFY(page.click(page.item("chk_network_device_enabled_0")));
        QVERIFY(page.click(page.item("chk_network_device_enabled_1")));
        QTRY_VERIFY(page.network->devices().at(1).toMap().value("current").toBool());
        QCOMPARE(page.network->fields().value("activeChannel").toInt(), 1);

        QVERIFY(page.click(page.item("chk_network_device_enabled_0")));
        auto *selected = page.item("chk_network_device_current_1"); QVERIFY(selected && selected->isVisible());
        QVERIFY(selected->property("checked").toBool());
        QVERIFY(page.click(selected));
        QVERIFY(page.item("chk_network_device_current_1")->property("checked").toBool());
        QVERIFY(page.click(page.item("chk_network_device_current_0")));
        QCOMPARE(page.network->fields().value("activeChannel").toInt(), 0);
        QVERIFY(page.item("chk_network_device_current_0")->property("checked").toBool());
        QVERIFY(!page.item("chk_network_device_current_1")->property("checked").toBool());
        QVERIFY(page.warnings.isEmpty());
    }

    void runningCurrentChannelCannotBeSwitched()
    {
        NetworkInputPage page(true); QVERIFY(page.open("master_station_simulation"));
        QTcpServer server; QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        page.network->addDevice("remote");
        const auto devices = page.network->devices();
        page.network->setDeviceField(devices.at(0).toMap().value("id").toString(), "ip104", "127.0.0.1");
        page.network->setDeviceField(devices.at(1).toMap().value("id").toString(), "ip104", "127.0.0.2");
        page.network->setField("port104", server.serverPort());
        page.network->connect104();
        QTRY_VERIFY(server.hasPendingConnections());
        auto *peer = server.nextPendingConnection(); QVERIFY(peer);
        QTRY_VERIFY(peer->bytesAvailable() >= 6);
        QCOMPARE(peer->read(6), QByteArray::fromHex("680407000000"));
        peer->write(QByteArray::fromHex("68040b000000")); peer->flush();
        QTRY_VERIFY(page.network->channels().first().toMap().value("connected").toBool());
        auto *other = page.item("chk_network_device_current_1"); QVERIFY(other && other->isVisible());
        QVERIFY(!other->isEnabled()); QVERIFY(page.reveal(other));
        QTest::mouseClick(page.window, Qt::LeftButton, Qt::NoModifier,
                          other->mapToScene(QPointF(other->width() / 2, other->height() / 2)).toPoint());
        QVERIFY(!other->property("checked").toBool());
        QVERIFY(page.item("chk_network_device_current_0")->property("checked").toBool());
        QCOMPARE(page.network->fields().value("activeChannel").toInt(), 0);
        page.network->finishStopServices();
        QTRY_VERIFY(!page.network->active104() && page.item("chk_network_device_current_1")->isEnabled());
        QVERIFY(page.warnings.isEmpty());
    }

    void commandFormatSettings_data()
    {
        QTest::addColumn<QString>("mode");
        QTest::newRow("station") << QString("station_remote_check");
        QTest::newRow("simulation") << QString("master_station_simulation");
    }

    void commandFormatSettings()
    {
        QFETCH(QString, mode);
        NetworkInputPage page; QVERIFY(page.open(mode));
        QVERIFY(page.open104Settings());
        const auto formatName = QStringLiteral("cmb_network_settings_command_format");
        auto *format = page.item(formatName);
        QVERIFY(format && format->isVisible() && format->isEnabled());
        QCOMPARE(format->property("count").toInt(), 3);
        QCOMPARE(format->property("currentIndex").toInt(), 0);
        format->forceActiveFocus();
        QTest::keyClick(page.window, Qt::Key_Down);
        QTRY_COMPARE(format->property("currentIndex").toInt(), 1);
        QVERIFY(page.click(page.item("btn_network_settings_cancel")));
        QCOMPARE(page.network->fields().value("format").toInt(), 0);

        QVERIFY(page.open104Settings());
        format = page.item(formatName); QVERIFY(format);
        QCOMPARE(format->property("currentIndex").toInt(), 0);
        format->forceActiveFocus();
        QTest::keyClick(page.window, Qt::Key_Down);
        QTest::keyClick(page.window, Qt::Key_Down);
        QTRY_COMPARE(format->property("currentIndex").toInt(), 2);
        QVERIFY(page.click(page.item("btn_network_settings_save")));
        auto *result = page.window->findChild<QObject *>("dlg_network_settings_result"); QVERIFY(result);
        QTRY_VERIFY(result->property("visible").toBool());
        QCOMPARE(result->property("title").toString(), QString("通道设置已保存"));
        const auto saved = ChannelConfigRepository::readUnified(page.fixture.directory.path());
        QVERIFY(saved.error.isEmpty()); QCOMPARE(saved.client.scoFormat, 2);
        QVERIFY(page.click(page.item("btn_network_settings_result_confirm")));
        page.imports.closeProject(); QVERIFY(!page.imports.hasProject());
        page.imports.openProject(QUrl::fromLocalFile(page.fixture.directory.path()));
        QTRY_VERIFY(page.network->ready() && !page.imports.busy());
        page.workflow.setCurrentPage(2);
        QVERIFY(page.open104Settings());
        format = page.item(formatName); QVERIFY(format && format->isVisible());
        QCOMPARE(format->property("currentIndex").toInt(), 2);
        QVERIFY(page.warnings.isEmpty());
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

    void deviceLayout_data()
    {
        QTest::addColumn<QString>("mode");
        QTest::addColumn<int>("width");
        for (const auto &mode : {QString("station_remote_check"), QString("master_station_simulation"),
                                 QString("master_station_point_match"), QString("sequence_forwarding")}) {
            for (int width : {1800, 1440, 820})
                QTest::newRow(qPrintable(mode + QString::number(width))) << mode << width;
        }
    }

    void deviceLayout()
    {
        QFETCH(QString, mode); QFETCH(int, width);
        NetworkInputPage page; QVERIFY(page.open(mode, width, width == 820 ? 720 : width == 1440 ? 900 : 1000));
        // Simulation starts with one device; add another to exercise its grid.
        if (mode == "master_station_simulation") {
            QVERIFY(QMetaObject::invokeMethod(page.item("btn_network_add_remote"), "clicked"));
            QTRY_COMPARE(page.network->devices().size(), 2);
        }

        auto *grid = page.item("grid_network_devices"); QVERIFY(grid);
        QTRY_COMPARE(grid->property("columns").toInt(), width >= 1440 ? 2 : 1);
        const auto firstName = mode == "sequence_forwarding" ? "le_network_device_a_0" : "le_network_device_104_0";
        const auto secondName = mode == "master_station_simulation" ? "le_network_device_104_1" : "le_network_device_a_1";
        QTRY_VERIFY(page.item(firstName) && page.item(secondName));
        auto cardFor = [grid](QQuickItem *item) {
            while (item && item->parentItem() != grid) item = item->parentItem();
            return item;
        };
        auto *firstCard = cardFor(page.item(firstName));
        auto *secondCard = cardFor(page.item(secondName));
        QVERIFY(firstCard && secondCard && firstCard != secondCard);
        QTRY_VERIFY(firstCard->width() > 0 && secondCard->width() > 0);
        const QRectF first(firstCard->mapToScene({}), QSizeF(firstCard->width(), firstCard->height()));
        const QRectF second(secondCard->mapToScene({}), QSizeF(secondCard->width(), secondCard->height()));
        if (width >= 1440) {
            QVERIFY2(first.right() <= second.left() + 1, "Device cards should be in separate columns");
            QVERIFY(qAbs(first.top() - second.top()) <= 1);
        } else {
            QVERIFY2(first.bottom() <= second.top() + 1, "Device cards should stack in a narrow window");
            QVERIFY(qAbs(first.left() - second.left()) <= 1);
        }

        if (mode == "station_remote_check") {
            auto *uplink = page.item("le_network_device_104_0");
            auto *downlink = page.item("le_network_device_a_0");
            QVERIFY(uplink && downlink && cardFor(uplink) == cardFor(downlink));
            // GridLayout completes its polish after the outer device grid has been sized.
            // Re-read coordinates while waiting; a captured QRectF would stay stale.
            QTRY_VERIFY2(uplink->width() > 0 && downlink->width() > 0
                         && uplink->mapToScene({}).x() + uplink->width() <= downlink->mapToScene({}).x() + 1,
                         "104 uplink and 61850 downlink must have distinct groups");
            QTRY_VERIFY(qAbs(uplink->mapToScene({}).y() - downlink->mapToScene({}).y()) <= 1);
        }

        auto *scroll = page.item("scv_network_devices");
        auto *toolbar = page.item("bar_network_startup");
        auto *button = page.item("btn_network_establish");
        QVERIFY(scroll && toolbar && button && button->isVisible());
        const QRectF viewport(scroll->mapToScene({}), QSizeF(scroll->width(), scroll->height()));
        const QRectF toolbarBounds(toolbar->mapToScene({}), QSizeF(toolbar->width(), toolbar->height()));
        const QRectF buttonBounds(button->mapToScene({}), QSizeF(button->width(), button->height()));
        QVERIFY(toolbarBounds.bottom() <= viewport.top() + 1);
        QVERIFY(QRectF(0, 0, page.window->width(), page.window->height()).contains(toolbarBounds));
        QVERIFY(toolbarBounds.contains(buttonBounds));
        auto *lastControl = mode == "master_station_point_match" ? page.item(secondName) : page.item("btn_network_add_remote");
        QVERIFY(page.reveal(lastControl));
        const QRectF lastBounds(lastControl->mapToScene({}), QSizeF(lastControl->width(), lastControl->height()));
        QVERIFY2(lastBounds.top() >= viewport.top() - 1 && lastBounds.bottom() <= viewport.bottom() + 1,
                 "Scrolled content must remain within the device viewport");
        QVERIFY(page.warnings.isEmpty());
    }

    void clientNetworkControls()
    {
        NetworkInputPage page; QVERIFY(page.open("master_station_simulation"));
        QVERIFY(page.click(page.item("btn_network_shared_advanced")));
        for (const auto &name : {QString("cmb_network_uplink_card"), QString("le_network_uplink_ip"),
                                 QString("le_network_uplink_mask"), QString("le_network_uplink_gateway")}) {
            auto *input = page.item(name); QVERIFY2(input && input->isVisible(), qPrintable(name));
        }
        auto *gateway = page.item("le_network_uplink_gateway");
        QVERIFY(!gateway->property("requiredValueMissing").toBool());
        QVERIFY2(page.warnings.isEmpty(), page.warnings.isEmpty() ? "" : qPrintable(page.warnings.first().toString()));
    }

    void static104Startup_data()
    {
        QTest::addColumn<bool>("helperSucceeds");
        QTest::newRow("network-failure") << false;
        QTest::newRow("network-success") << true;
    }
    void static104Startup()
    {
        QFETCH(bool, helperSucceeds);
        ProjectFixture f; QVERIFY(f.init());
        ChannelConfigStore store; store.setDatabase(f.db); QVERIFY(store.createTables());
        QSqlQuery query(f.db); QVERIFY(query.exec("UPDATE project SET point_match_mode='master_station_simulation'"));
        ImportPageState imports;
        NetworkInterfaceInfo adapter; adapter.name = "test-ethernet"; adapter.ip = "192.0.2.10";
        adapter.netmask = "255.255.255.0"; adapter.gateway = "192.0.2.1"; adapter.valid = true;
        QJsonObject request; int attempts = 0;
        NetworkPageState network(&imports, [] { return ManagedNetworkRecoverySnapshot{}; },
            [&](QProcess *process, const QString &path) {
                ++attempts; QFile file(path);
                if (file.open(QIODevice::ReadOnly)) request = QJsonDocument::fromJson(file.readAll()).object();
                process->start(helperSucceeds ? "/bin/true" : "/bin/false", {});
            }, [adapter] { return QVector<NetworkInterfaceInfo>{adapter}; });
        imports.openProject(QUrl::fromLocalFile(f.directory.path()));
        QTRY_VERIFY(network.ready());
        QVERIFY(network.fields().value("clientCard").toString().isEmpty());
        network.setField("clientCard", adapter.name);
        QCOMPARE(network.fields().value("clientGateway").toString(), adapter.gateway);
        network.setDeviceField(network.devices().first().toMap().value("id").toString(), "ip104", "192.0.2.50");
        QSignalSpy aborted(&network, &NetworkPageState::serviceStartupAborted);
        QSignalSpy networkFailures(&network, &NetworkPageState::networkOperationFailed);
        network.setField("clientMask", "255.0.255.0"); network.establishChannels();
        QCOMPARE(attempts, 0); QVERIFY(network.clientMessage().contains("掩码"));
        network.setField("clientMask", adapter.netmask);
        network.establishChannels();
        QVERIFY2(QTest::qWaitFor([&] { return attempts == 1; }, 5000),
                 qPrintable(QStringLiteral("message=%1; status=%2; ready=%3; busy=%4; startup=%5; canOperate=%6; channel=%7")
                     .arg(network.message(), network.startupStatus()).arg(network.ready()).arg(network.busy())
                     .arg(network.startupInProgress()).arg(network.canOperate())
                     .arg(network.channels().value(0).toMap().value("ip").toString())));
        QTRY_VERIFY(!network.busy());
        const auto batch = request.value("static104Batch").toArray();
        QCOMPARE(batch.size(), 1);
        const auto staticRequest = batch.first().toObject();
        QCOMPARE(staticRequest.value("interface").toString(), adapter.name);
        QCOMPARE(staticRequest.value("ip").toString(), adapter.ip);
        QCOMPARE(staticRequest.value("mask").toString(), adapter.netmask);
        QCOMPARE(staticRequest.value("gateway").toString(), adapter.gateway);
        const auto saved = ChannelConfigRepository::read(f.directory.path());
        QVERIFY(saved.error.isEmpty()); QCOMPARE(saved.client.netcard, adapter.name);
        QCOMPARE(saved.client.ip, adapter.ip); QCOMPARE(saved.client.gateway, adapter.gateway);
        if (!helperSucceeds) {
            QVERIFY(aborted.size() >= 2); QVERIFY(!network.currentClient());
            QVERIFY(!network.startupInProgress());
            QCOMPARE(networkFailures.size(), 1);
            QCOMPARE(networkFailures.first().at(0).toString(), QString("104 网络配置失败"));
            QCOMPARE(networkFailures.first().at(1).toString(), network.clientMessage());
        } else {
            QTRY_VERIFY(network.currentClient());
            QVERIFY(networkFailures.isEmpty());
        }
    }

    void networkFailureDialog_data()
    {
        QTest::addColumn<QString>("mode");
        QTest::newRow("104") << QString("master_station_simulation");
        QTest::newRow("61850") << QString("sequence_forwarding");
    }
    void networkFailureDialog()
    {
        QFETCH(QString, mode);
        NetworkInputPage page; QVERIFY(page.open(mode, 1440, 900));
        NetworkInterfaceInfo adapter; adapter.name = "test-card"; adapter.ip = "192.0.2.10";
        adapter.netmask = "255.255.255.0"; adapter.valid = true;
        const QString portFailure = QStringLiteral("端口预绑定失败：绑定 61850 监听地址 0.0.0.0:102失败: Address already in use");
        int attempts = 0;
        ImportPageState testImports;
        NetworkPageState state(&testImports, [] { return ManagedNetworkRecoverySnapshot{}; },
            [&](QProcess *process, const QString &) {
                ++attempts;
                if (mode == "sequence_forwarding")
                    process->start("/bin/sh", {"-c", "printf '%s' \"$1\" >&2; exit 1", "helper", portFailure});
                else process->start("/bin/false", {});
            },
            [adapter] { return QVector<NetworkInterfaceInfo>{adapter}; });
        testImports.openProject(QUrl::fromLocalFile(page.fixture.directory.path()));
        QTRY_VERIFY(state.ready());
        auto *root = page.item("bar_network_startup");
        while (root && root->metaObject()->indexOfProperty("network") < 0) root = root->parentItem();
        QVERIFY(root); QVERIFY(root->setProperty("network", QVariant::fromValue(static_cast<QObject *>(&state))));
        const auto restore = qScopeGuard([&] { root->setProperty("network", QVariant::fromValue(static_cast<QObject *>(page.network))); });
        state.setField("sync", false);
        if (state.channel104Supported()) {
            state.setField("clientCard", adapter.name);
            state.setDeviceField(state.devices().first().toMap().value("id").toString(), "ip104", "192.0.2.50");
        } else {
            state.setField("netcard", adapter.name);
            const auto devices = state.devices();
            for (int i = 0; i < devices.size(); ++i)
                state.setDeviceField(devices[i].toMap().value("id").toString(), "ip", QString("192.0.2.%1").arg(20 + i));
        }
        auto *dialog = page.window->findChild<QObject *>("dlg_network_operation_failure"); QVERIFY(dialog);
        auto *detail = page.item("lbl_network_startup_detail"); QVERIFY(detail);
        auto *title = page.item("lbl_network_startup_title"); QVERIFY(title);
        auto *retry = page.item("btn_network_retry_failed"); QVERIFY(retry);
        auto *edit = page.item("btn_network_edit_failed"); QVERIFY(edit);
        QSignalSpy failures(&state, &NetworkPageState::networkOperationFailed);
        for (int attempt = 1; attempt <= 2; ++attempt) {
            state.establishChannels();
            QTRY_COMPARE(attempts, attempt); QTRY_VERIFY(!state.busy());
            QTRY_COMPARE(failures.size(), attempt);
            QTRY_VERIFY(dialog->property("visible").toBool());
            QCOMPARE(dialog->property("title").toString(), mode == "master_station_simulation"
                         ? QString("104 网络配置失败") : QString("61850 网络配置失败"));
            QCOMPARE(dialog->property("message").toString(), state.message());
            if (state.serverSupported()) QCOMPARE(dialog->property("message").toString(), portFailure);
            QVERIFY(!page.item("lbl_network_configuration_message"));
            QVERIFY(!detail->isVisible());
            QVERIFY(!title->isVisible());
            if (state.serverSupported()) {
                auto *serverStatus = page.item("lbl_network_server_status"); QVERIFY(serverStatus);
                QCOMPARE(serverStatus->property("text").toString(), QString("未启动"));
            }
            auto *confirm = page.item("btn_network_operation_failure_confirm"); QVERIFY(confirm && confirm->isVisible());
            QVERIFY(page.click(confirm)); QTRY_VERIFY(!dialog->property("visible").toBool());
            QTest::qWait(50); QVERIFY(!dialog->property("visible").toBool());
        }
        QVERIFY2(page.warnings.isEmpty(), page.warnings.isEmpty() ? "" : qPrintable(page.warnings.first().toString()));
    }

    void static104RecoveryIsAccessible()
    {
        ProjectFixture f; QVERIFY(f.init());
        ChannelConfigStore store; store.setDatabase(f.db); QVERIFY(store.createTables());
        QSqlQuery query(f.db); QVERIFY(query.exec("UPDATE project SET point_match_mode='master_station_simulation'"));
        ImportPageState imports;
        NetworkInterfaceInfo adapter; adapter.name = "test-ethernet"; adapter.ip = "192.0.2.10";
        adapter.netmask = "255.255.255.0"; adapter.valid = true;
        int attempts = 0;
        NetworkPageState network(&imports,
            [] { ManagedNetworkRecoverySnapshot result; result.resources << "残留网络地址"; return result; },
            [&](QProcess *process, const QString &) { ++attempts; process->start("/bin/false", {}); },
            [adapter] { return QVector<NetworkInterfaceInfo>{adapter}; });
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); QTRY_VERIFY(network.ready());
        QVERIFY(!network.serverSupported()); network.setField("clientCard", adapter.name);
        network.setDeviceField(network.devices().first().toMap().value("id").toString(), "ip104", "192.0.2.50");
        QSignalSpy failures(&network, &NetworkPageState::networkOperationFailed);
        network.establishChannels();
        QTRY_VERIFY(network.startupFailed());
        QCOMPARE(attempts, 1); QVERIFY(!network.currentClient());
        network.restoreNetwork(); QVERIFY(network.recoveryPreview());
        network.confirmNetwork(false); QVERIFY(network.preview().isEmpty());
        QCOMPARE(failures.size(), 1);
        network.restoreNetwork(); QVERIFY(network.recoveryPreview());
        network.confirmNetwork(true);
        QTRY_COMPARE(attempts, 2); QTRY_VERIFY(!network.busy());
        QCOMPARE(failures.size(), 2);
        QCOMPARE(failures.last().at(0).toString(), QString("网络清理失败"));
    }

    void canceledNetworkDoesNotNotifyFailure()
    {
        ProjectFixture f; QVERIFY(f.init());
        ChannelConfigStore store; store.setDatabase(f.db); QVERIFY(store.createTables());
        QSqlQuery query(f.db); QVERIFY(query.exec("UPDATE project SET point_match_mode='master_station_simulation'"));
        ImportPageState imports;
        NetworkInterfaceInfo adapter; adapter.name = "test-ethernet"; adapter.ip = "192.0.2.10";
        adapter.netmask = "255.255.255.0"; adapter.valid = true;
        int attempts = 0;
        NetworkPageState network(&imports, [] { return ManagedNetworkRecoverySnapshot{}; },
            [&](QProcess *process, const QString &) { ++attempts; process->start("/bin/sh", {"-c", "sleep 0.3; exit 1"}); },
            [adapter] { return QVector<NetworkInterfaceInfo>{adapter}; });
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); QTRY_VERIFY(network.ready());
        network.setField("clientCard", adapter.name);
        network.setDeviceField(network.devices().first().toMap().value("id").toString(), "ip104", "192.0.2.50");
        QSignalSpy failures(&network, &NetworkPageState::networkOperationFailed);
        network.establishChannels(); QTRY_COMPARE(attempts, 1); QVERIFY(network.busy());
        network.cancelEstablishChannels();
        QTRY_VERIFY(!network.cancelingStartup() && !network.busy());
        QVERIFY(failures.isEmpty());
    }

    void conflictingCardsBlockBothStartPaths()
    {
        ProjectFixture f; QVERIFY(f.init()); QVERIFY(f.importScd());
        ChannelConfigStore store; store.setDatabase(f.db); QVERIFY(store.createTables());
        QSqlQuery query(f.db); QVERIFY(query.exec("UPDATE project SET point_match_mode='station_remote_check'"));
        ImportPageState imports;
        NetworkInterfaceInfo a; a.name = "test-a"; a.ip = "192.0.2.10";
        a.netmask = "255.255.255.0"; a.valid = true;
        NetworkInterfaceInfo b; b.name = "test-b"; b.ip = "198.51.100.10";
        b.netmask = "255.255.255.0"; b.valid = true;
        int attempts = 0;
        NetworkPageState network(&imports, [] { return ManagedNetworkRecoverySnapshot{}; },
            [&](QProcess *, const QString &) { ++attempts; }, [a, b] { return QVector<NetworkInterfaceInfo>{a, b}; });
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); QTRY_VERIFY(network.ready());
        network.setField("sync", false);
        network.setField("directLink", true);
        const auto devices = network.devices();
        const auto remoteId = devices.at(0).toMap().value("id").toString();
        const auto backendId = devices.at(1).toMap().value("id").toString();
        network.setDeviceField(remoteId, "clientCard", a.name);
        network.setDeviceField(remoteId, "ip104", "192.0.2.50");
        network.setDeviceField(remoteId, "directInterface", b.name);
        network.setDeviceField(backendId, "directInterface", a.name);
        network.establishChannels();
        QVERIFY(network.clientMessage().contains("不能共用网卡"));
        QVERIFY(!network.busy()); QVERIFY(!network.startupInProgress()); QCOMPARE(attempts, 0);
        network.startServer();
        QVERIFY(network.serverMessage().contains("不能共用网卡"));
        QVERIFY(!network.busy()); QCOMPARE(attempts, 0);
    }

    void static104PrecedesServerNetwork_data()
    {
        QTest::addColumn<bool>("helperSucceeds");
        QTest::newRow("success") << true;
        QTest::newRow("failure") << false;
    }
    void static104PrecedesServerNetwork()
    {
        QFETCH(bool, helperSucceeds);
        ProjectFixture f; QVERIFY(f.init()); QVERIFY(f.importScd());
        ChannelConfigStore store; store.setDatabase(f.db); QVERIFY(store.createTables());
        QSqlQuery query(f.db);
        QVERIFY(query.exec("UPDATE project SET point_match_mode='station_remote_check'"));
        QVERIFY(query.exec("UPDATE ied SET ip='192.0.2.'||(id+10)"));
        ImportPageState imports;
        NetworkInterfaceInfo adapter; adapter.name = "test-ethernet"; adapter.ip = "192.0.2.10";
        adapter.netmask = "255.255.255.0"; adapter.valid = true;
        NetworkInterfaceInfo serverAdapter = adapter; serverAdapter.name = "test-server"; serverAdapter.ip = "192.0.2.9";
        QVector<QJsonObject> requests; int attempts = 0;
        NetworkPageState network(&imports, [] { return ManagedNetworkRecoverySnapshot{}; },
            [&](QProcess *process, const QString &path) {
                ++attempts; QFile file(path);
                if (file.open(QIODevice::ReadOnly)) requests.append(QJsonDocument::fromJson(file.readAll()).object());
                if (helperSucceeds)
                    process->start("/bin/sh", {"-c", "printf '%s\\n' '{\"event\":\"combinedStage\",\"stage\":\"104\"}'; read reply; test \"$reply\" = continue || exit 2; exit 1"});
                else process->start("/bin/false", {});
            }, [adapter, serverAdapter] { return QVector<NetworkInterfaceInfo>{adapter, serverAdapter}; });
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); QTRY_VERIFY(network.ready());
        network.setField("sync", false); network.setField("netcard", serverAdapter.name);
        network.setField("ip", serverAdapter.ip); network.setField("mask", serverAdapter.netmask);
        const auto devices = network.devices();
        const auto remoteId = devices.at(0).toMap().value("id").toString();
        network.setDeviceField(remoteId, "ip", "192.0.2.21");
        if (devices.size() > 1) network.setDeviceField(devices.at(1).toMap().value("id").toString(), "ip", "192.0.2.22");
        network.setDeviceField(remoteId, "ip104", "192.0.2.50");
        network.establishChannels();
        QVERIFY2(QTest::qWaitFor([&] { return attempts == 1 && !network.busy(); }, 5000), qPrintable(network.message()));
        QCOMPARE(attempts, 1);
        const auto batch = requests.first().value("static104Batch").toArray();
        QCOMPARE(batch.size(), 1);
        const auto request104 = batch.first().toObject();
        QCOMPARE(request104.value("interface").toString(), serverAdapter.name);
        QCOMPARE(request104.value("ip").toString(), serverAdapter.ip);
        QCOMPARE(request104.value("mask").toString(), serverAdapter.netmask);
        QCOMPARE(request104.value("gateway").toString(), serverAdapter.gateway);
        QVERIFY(!network.currentClient());
        if (helperSucceeds) {
            QVERIFY(network.preview().isEmpty());
            QVERIFY(requests.first().value("combined").toBool());
            QCOMPARE(requests.first().value("plan").toObject().value("version").toInt(), 4);
            QVERIFY(network.startupFailed());
        } else {
            QVERIFY(network.preview().isEmpty());
            QVERIFY(network.startupFailed());
        }
        QVERIFY(!network.startupInProgress());
    }

    void protocolInputHelp()
    {
        for (const auto &mode : {QString("station_remote_check"), QString("master_station_point_match")}) {
            NetworkInputPage page; QVERIFY(page.open(mode)); QVERIFY(page.open104Settings());
            auto *asdu = page.item("le_network_settings_asdu"); QVERIFY(asdu);
            auto *asduTip = asdu->findChild<QObject *>("tip_le_network_settings_asdu_help"); QVERIFY(asduTip);
            const QString asduText = mode == "master_station_point_match"
                ? QString("公共地址（CA）应与主站对点模块发送的测试数据一致。")
                : QString("公共地址（CA）应与对端设备配置一致。");
            QCOMPARE(asduTip->property("text").toString(), asduText);
            QQmlExpression description(QQmlEngine::contextForObject(asdu), asdu, "Accessible.description");
            QCOMPARE(description.evaluate().toString(), asduText);
            QVERIFY2(!description.hasError(), qPrintable(description.error().toString()));
            QVERIFY(page.focus(asdu)); QTRY_VERIFY(asduTip->property("visible").toBool());
            if (mode == "master_station_point_match") {
                auto *offset = page.item("le_network_settings_receiveIoaOffset"); QVERIFY(offset);
                auto *offsetTip = offset->findChild<QObject *>("tip_le_network_settings_receiveIoaOffset_help"); QVERIFY(offsetTip);
                const QString offsetText("匹配地址 = 报文 IOA + 偏移。点表地址比报文大 1 时填 1。");
                QCOMPARE(offsetTip->property("text").toString(), offsetText);
                QQmlExpression offsetDescription(QQmlEngine::contextForObject(offset), offset, "Accessible.description");
                QCOMPARE(offsetDescription.evaluate().toString(), offsetText);
                QVERIFY2(!offsetDescription.hasError(), qPrintable(offsetDescription.error().toString()));
                QVERIFY(page.focus(offset)); QTRY_VERIFY(offsetTip->property("visible").toBool());
                QTRY_VERIFY(!asduTip->property("visible").toBool());
            }
            QVERIFY(page.click(page.item("btn_network_settings_cancel")));
            QTRY_VERIFY(!asduTip->property("visible").toBool());
            QVERIFY2(page.warnings.isEmpty(), page.warnings.isEmpty() ? "" : qPrintable(page.warnings.first().toString()));
        }
    }

    void masterReceiveIoaOffsetInput()
    {
        NetworkInputPage page(true); QVERIFY(page.open("master_station_point_match")); QVERIFY(page.open104Settings());
        auto *input = page.item("le_network_settings_receiveIoaOffset"); QVERIFY(input && input->isVisible());
        QCOMPARE(page.network->fields().value("receiveIoaOffset").toInt(), 0);
        for (const auto &test : {qMakePair(QString("0"), 0), qMakePair(QString("+1"), 1),
                                 qMakePair(QString("-1"), -1), qMakePair(QString("16777215"), 16777215),
                                 qMakePair(QString("-16777215"), -16777215)}) {
            QVERIFY(page.paste(input, test.first)); QCOMPARE(input->property("text").toString(), test.first);
            QCOMPARE(page.network->fields().value("receiveIoaOffset").toInt(), 0);
        }
        QVERIFY(page.type(input, "12")); QTest::keyClick(page.window, Qt::Key_A); QTest::keyClick(page.window, Qt::Key_Period);
        QCOMPARE(input->property("text").toString(), QString("12"));
        for (const auto &invalid : {QString("abc"), QString("1.5"), QString("1,000"), QString("167772159")}) {
            QVERIFY(page.paste(input, invalid)); QCOMPARE(input->property("text").toString(), QString("12"));
        }
        const auto saved = page.fixture.rows("SELECT * FROM iec104_config");
        for (const auto &invalid : {QString(), QString("+"), QString("-"), QString("16777216"), QString("-16777216")}) {
            QVERIFY(invalid.isEmpty() ? page.type(input, invalid) : page.paste(input, invalid));
            QCOMPARE(input->property("text").toString(), invalid);
            QVERIFY(page.click(page.item("btn_network_settings_save")));
            auto *dialog = page.window->findChild<QObject *>("dlg_network_settings"); QVERIFY(dialog && dialog->property("visible").toBool());
            auto *result = page.window->findChild<QObject *>("dlg_network_settings_result"); QVERIFY(result);
            QTRY_VERIFY(result->property("visible").toBool());
            QCOMPARE(result->property("title").toString(), QString("无法保存通道设置"));
            QVERIFY(page.click(page.item("btn_network_settings_result_confirm")));
            QCOMPARE(page.fixture.rows("SELECT * FROM iec104_config"), saved);
            QCOMPARE(page.network->fields().value("receiveIoaOffset").toInt(), 0);
        }
        QVERIFY(page.paste(input, "-1")); QVERIFY(page.click(page.item("btn_network_settings_save")));
        QTRY_VERIFY(!page.network->busy()); QCOMPARE(page.network->fields().value("receiveIoaOffset").toInt(), -1);
    }

    void otherModesCannotSetReceiveIoaOffset()
    {
        for (const auto &mode : {QString("station_remote_check"), QString("master_station_simulation"), QString("sequence_forwarding")}) {
            NetworkInputPage page; QVERIFY(page.open(mode));
            const int before = page.network->fields().value("receiveIoaOffset").toInt();
            QVERIFY(page.click(page.item("btn_network_settings")));
            auto *input = page.item("le_network_settings_receiveIoaOffset"); QVERIFY(input && !input->isVisible());
            page.network->setField("receiveIoaOffset", 1); QCOMPARE(page.network->fields().value("receiveIoaOffset").toInt(), before);
            page.network->setFieldDraft("receiveIoaOffset", "-1"); QCOMPARE(page.network->fields().value("receiveIoaOffset").toInt(), before);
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
        NetworkInputPage page(true); QVERIFY(page.open("master_station_point_match"));
        // The shared switch IP also binds the 104 Client; use the real local address
        // exposed by the controlled interface instead of the fixture's example IP.
        page.network->setField("ip", NetworkTestFixture::localAddress());
        page.network->setField("receiveIoaOffset", -1); page.network->setField("format", 1);
        QTcpServer server; QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        page.network->setField("port104", server.serverPort());
        const auto id = page.network->devices().first().toMap().value("id").toString();
        page.network->setDeviceField(id, "ip104", "127.0.0.1");
        QVERIFY(page.open104Settings());
        auto *length = page.item("cmb_network_settings_ca_length"); QVERIFY(length && length->isVisible());
        QCOMPARE(length->property("count").toInt(), 2); QCOMPARE(length->property("currentIndex").toInt(), 1);
        QVERIFY(length->setProperty("currentIndex", 0)); QVERIFY(QMetaObject::invokeMethod(length, "activated", Q_ARG(int, 0)));
        QVERIFY(page.type(page.item("le_network_settings_asdu"), "255"));
        const auto beforeInvalid = page.fixture.rows("SELECT * FROM iec104_config");
        QVERIFY(page.click(page.item("btn_network_settings_save")));
        auto *dialog = page.window->findChild<QObject *>("dlg_network_settings"); QVERIFY(dialog && dialog->property("visible").toBool());
        auto *result = page.window->findChild<QObject *>("dlg_network_settings_result"); QVERIFY(result);
        QTRY_VERIFY(result->property("visible").toBool());
        QVERIFY(page.click(page.item("btn_network_settings_result_confirm")));
        QCOMPARE(page.network->fields().value("commonAddressSize").toInt(), 2);
        QCOMPARE(page.fixture.rows("SELECT * FROM iec104_config"), beforeInvalid);
        QVERIFY(page.type(page.item("le_network_settings_asdu"), "254"));
        QVERIFY(page.click(page.item("btn_network_settings_save"))); QTRY_VERIFY(!page.network->busy());
        QCOMPARE(page.network->fields().value("commonAddressSize").toInt(), 1);
        QTRY_VERIFY(result->property("visible").toBool());
        QCOMPARE(result->property("title").toString(), QString("通道设置已保存"));
        QVERIFY(page.click(page.item("btn_network_settings_result_confirm")));
        page.network->connect104(); QTRY_VERIFY(server.hasPendingConnections()); QTRY_VERIFY(!page.network->busy());
        auto saved = ChannelConfigRepository::read(page.fixture.directory.path()); QVERIFY(saved.error.isEmpty());
        QCOMPARE(saved.client.commonAddressSize, 1); QCOMPARE(saved.client.asdu, 254);
        QCOMPARE(saved.client.receiveIoaOffset, -1); QCOMPARE(saved.client.scoFormat, 1);
        page.network->finishStopServices(); QTRY_VERIFY(!page.network->active104());
        QVERIFY(page.open104Settings()); length = page.item("cmb_network_settings_ca_length"); QVERIFY(length);
        QVERIFY(length->setProperty("currentIndex", 1)); QVERIFY(QMetaObject::invokeMethod(length, "activated", Q_ARG(int, 1)));
        QVERIFY(page.type(page.item("le_network_settings_asdu"), "255"));
        QVERIFY(page.click(page.item("btn_network_settings_save"))); QTRY_VERIFY(!page.network->busy());
        QCOMPARE(page.network->fields().value("commonAddressSize").toInt(), 2);
        while (server.hasPendingConnections()) server.nextPendingConnection()->deleteLater();
        page.network->connect104(); QTRY_VERIFY(server.hasPendingConnections()); QTRY_VERIFY(!page.network->busy());
        saved = ChannelConfigRepository::read(page.fixture.directory.path()); QVERIFY(saved.error.isEmpty());
        QCOMPARE(saved.client.commonAddressSize, 2); QCOMPARE(saved.client.asdu, 255);
        QCOMPARE(saved.client.receiveIoaOffset, -1); QCOMPARE(saved.client.scoFormat, 1);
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
        auto *input = page.item("le_network_device_104_0"); QVERIFY(input);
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
        QTRY_VERIFY(page.item("le_network_device_104_0"));
        input = page.item("le_network_device_104_0");
        QTRY_VERIFY(!input->hasActiveFocus()); QTRY_VERIFY(!error(input).isEmpty());
        QVERIFY(page.focus(input)); QVERIFY(!error(input).isEmpty());
        QVERIFY(page.type(input, "203.0.113.42")); QTRY_VERIFY(error(input).isEmpty());
        QVERIFY2(page.warnings.isEmpty(), page.warnings.isEmpty() ? "" : qPrintable(page.warnings.first().toString()));
    }

    void protocolFocusChangesDoNotRefreshThePage()
    {
        NetworkInputPage page; QVERIFY(page.open("station_remote_check", 1800, 1000, {}, 50)); QVERIFY(page.open104Settings());
        QSignalSpy changed(page.network, &NetworkPageState::changed); QVERIFY(changed.isValid());
        for (const auto &name : {QString("le_network_settings_port104"), QString("le_network_settings_asdu"),
                                 QString("le_network_settings_timeout"), QString("le_network_settings_port104")}) {
            auto *input = page.item(name); QVERIFY2(input, qPrintable(name));
            QVERIFY2(page.focus(input), qPrintable(name)); QCOMPARE(changed.size(), 0);
        }
        auto *length = page.item("cmb_network_settings_ca_length"); QVERIFY(length && page.reveal(length));
        QVERIFY(page.type(page.item("le_network_settings_port104"), "2405"));
        QVERIFY(page.focus(page.item("le_network_settings_asdu")));
        QCOMPARE(page.network->fields().value("port104").toInt(), 2404); QCOMPARE(changed.size(), 0);
        QVERIFY(page.click(page.item("btn_network_settings_cancel")));
        QCOMPARE(page.network->fields().value("port104").toInt(), 2404); QCOMPARE(changed.size(), 0);
        QVERIFY(page.open104Settings()); QVERIFY(page.type(page.item("le_network_settings_port104"), "2405"));
        QVERIFY(page.click(page.item("btn_network_settings_save"))); QTRY_VERIFY(!page.network->busy());
        QCOMPARE(page.network->fields().value("port104").toInt(), 2405); QVERIFY(changed.size() > 0);
        QVERIFY(page.warnings.isEmpty());
    }

    void addressDraftsDoNotRefreshThePagePerKeystroke()
    {
        NetworkInputPage page; QVERIFY(page.open("station_remote_check"));
        for (const auto &name : {QString("le_network_device_104_0"), QString("le_network_device_a_0")}) {
            auto *input = page.item(name); QVERIFY2(input, qPrintable(name)); QVERIFY2(page.focus(input), qPrintable(name));
            QSignalSpy changed(page.network, &NetworkPageState::changed); QVERIFY(changed.isValid());
            QTest::keyClick(page.window, Qt::Key_A, Qt::ControlModifier); QTest::keyClick(page.window, Qt::Key_Backspace);
            QTest::keyClick(page.window, Qt::Key_1); QCOMPARE(page.draft(input), QString("1"));
            QTest::keyClick(page.window, Qt::Key_Backspace); QCOMPARE(page.draft(input), QString());
            for (const auto character : QString("192.0.2.10")) QTest::keyClick(page.window, character.toLatin1());
            QCOMPARE(page.draft(input), QString("192.0.2.10")); QCOMPARE(changed.size(), 0);
            QTest::keyClick(page.window, Qt::Key_Tab); QTRY_COMPARE(changed.size(), 1);
            input = page.item(name); QVERIFY(input); QVERIFY(!input->hasActiveFocus());
        }
        QVERIFY2(page.warnings.isEmpty(), page.warnings.isEmpty() ? "" : qPrintable(page.warnings.first().toString()));
    }

    void addressFocusChangesDoNotRefreshThePage()
    {
        NetworkInputPage page; QVERIFY(page.open("station_remote_check"));
        const auto id = page.network->devices().first().toMap().value("id").toString();
        page.network->setDeviceField(id, "ip104", "192.0.2.10"); page.network->setDeviceField(id, "ip", "192.0.2.21");
        auto *channel = page.item("le_network_device_104_0"); QVERIFY(channel);
        auto *receiver = page.item("le_network_device_a_0"); QVERIFY(receiver);
        QSignalSpy changed(page.network, &NetworkPageState::changed);
        QSignalSpy receivers(page.network, &NetworkPageState::receiversChanged);
        QVERIFY(page.focus(channel)); QVERIFY(page.focus(receiver)); QVERIFY(page.focus(channel));
        QCOMPARE(changed.size(), 0); QCOMPARE(receivers.size(), 0);
        QVERIFY(page.type(receiver, "192.0.2.22"));
        QTest::keyClick(page.window, Qt::Key_Tab); QTRY_COMPARE(changed.size(), 1);
        QCOMPARE(page.item("le_network_device_104_0"), channel); QVERIFY(page.focus(channel));
        QCOMPARE(page.network->receivers().first().toMap().value("ip").toString(), QString("192.0.2.22"));
        QCOMPARE(receivers.size(), 1); QVERIFY(page.warnings.isEmpty());
    }

    void iedSearchCoalescesInputAndUsesCurrentNetwork()
    {
        NetworkInputPage page; QVERIFY(page.open("station_remote_check", 1800, 1000, {}, 50));
        QVERIFY(page.openIedSettings());
        auto *search = page.item("le_network_settings_ied_search"); QVERIFY(search);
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
        if (page.network->channel104Supported()) names << "le_network_device_104_0";
        if (page.network->serverSupported()) {
            page.network->setField("dual", true); page.network->setField("sync", true);
            page.network->setField("sntpSide", "other");
            const int remote = mode == "master_station_point_match" ? 1 : 0;
            names << "le_network_shared_ip" << "le_network_shared_ip_b" << "le_network_device_sntp_ip"
                  << QString("le_network_device_a_%1").arg(remote) << QString("le_network_device_b_%1").arg(remote);
            auto *card = page.item("cmb_network_shared_card"); QVERIFY(card && card->isVisible());
        }
        for (const auto &name : names) {
            auto *input = page.item(name); QVERIFY2(input, qPrintable(name));
            const auto kind = input->property("addressKind").toString();
            QVERIFY(!kind.isEmpty()); QCOMPARE(input->property("maximumLength").toInt(), 15);
            QVERIFY(errorTip(input)); QVERIFY(!input->property("placeholderText").toString().isEmpty());
            const QString invalid = "192.0.2.999", valid = "192.0.2.23";
            QVERIFY2(page.type(input, invalid), qPrintable(name)); QCOMPARE(page.draft(input), invalid);
            QTest::keyClick(page.window, Qt::Key_Tab);
            input = page.item(name); QTRY_VERIFY(input); QTRY_VERIFY(!error(input).isEmpty());
            QCOMPARE(error(input), page.network->addressInputError(kind, invalid));
            QVERIFY(page.focus(input)); QTRY_VERIFY(errorTip(input)->property("visible").toBool());
            QVERIFY(page.type(input, valid)); QCOMPARE(page.draft(input), valid); QTRY_VERIFY(error(input).isEmpty());
            QVERIFY(page.type(input, "192.0")); QCOMPARE(page.draft(input), QString("192.0"));
            QTest::keyClick(page.window, Qt::Key_Tab); input = page.item(name); QTRY_VERIFY(input); QTRY_VERIFY(!error(input).isEmpty());
            QVERIFY(page.type(input, "")); QCOMPARE(page.draft(input), QString());
            QTest::keyClick(page.window, Qt::Key_Tab); input = page.item(name); QTRY_VERIFY(input); QTRY_VERIFY(!error(input).isEmpty());
            QVERIFY(page.type(input, valid)); QTRY_VERIFY(error(input).isEmpty()); QTest::keyClick(page.window, Qt::Key_Tab);
        }
        if (page.network->serverSupported()) {
            QVERIFY(page.openIedSettings());
            auto *maskA = page.item("le_network_settings_mask"); auto *maskB = page.item("le_network_settings_maskB");
            QVERIFY(maskA && maskB);
            QList<QQuickItem *> maskAncestors;
            for (auto *item = maskA; item; item = item->parentItem()) maskAncestors.prepend(item);
            for (auto *item : maskAncestors) item->ensurePolished();
            QTRY_VERIFY(!QRectF(maskA->mapToScene({}), maskA->size()).intersects(QRectF(maskB->mapToScene({}), maskB->size())));
            for (const auto &name : {QString("le_network_settings_mask"), QString("le_network_settings_maskB")}) {
                auto *input = page.item(name); QVERIFY(input && input->isVisible());
                QCOMPARE(input->property("maximumLength").toInt(), 15); QVERIFY(errorTip(input));
                const auto saved = page.network->fields().value(name.endsWith("maskB") ? "maskB" : "mask").toString();
                const auto point = input->mapToScene(QPointF());
                const auto geometry = QString("%1 visible=%2 enabled=%3 size=%4x%5 position=%6,%7 window=%8x%9")
                    .arg(name).arg(input->isVisible()).arg(input->isEnabled()).arg(input->width()).arg(input->height())
                    .arg(point.x()).arg(point.y()).arg(page.window->width()).arg(page.window->height());
                QVERIFY2(page.type(input, "255.0.255.0"), qPrintable(geometry));
                QTest::keyClick(page.window, Qt::Key_Tab);
                QTRY_VERIFY(!error(input).isEmpty());
                QCOMPARE(page.network->fields().value(name.endsWith("maskB") ? "maskB" : "mask").toString(), saved);
                QVERIFY(page.type(input, "255.255.255.0")); QTRY_VERIFY(error(input).isEmpty());
            }
            QVERIFY(page.click(page.item("btn_network_settings_cancel")));
        }
        QVERIFY2(page.warnings.isEmpty(), page.warnings.isEmpty() ? "" : qPrintable(page.warnings.first().toString()));
    }

    void suppressedValidation()
    {
        NetworkInputPage page; QVERIFY(page.open("station_remote_check"));
        const auto id = page.network->devices().first().toMap().value("id").toString();
        page.network->setDeviceField(id, "ip", "192.0.2.999");
        auto *receiver = page.item("le_network_device_a_0"); QVERIFY(receiver); QTRY_VERIFY(!error(receiver).isEmpty());
        page.network->setDeviceField(id, "enabled", false);
        receiver = page.item("le_network_device_a_0"); QVERIFY(receiver && !receiver->isEnabled());
        QVERIFY(error(receiver).isEmpty()); QVERIFY(!errorTip(receiver)->property("visible").toBool());
        page.network->setDeviceField(id, "enabled", true);
        receiver = page.item("le_network_device_a_0"); QVERIFY(receiver); QTRY_VERIFY(!error(receiver).isEmpty());
        page.network->setField("sntpIp", "192.0.2.999");
        auto *sntp = page.item("le_network_device_sntp_ip"); QVERIFY(sntp); QVERIFY(!sntp->isVisible()); QVERIFY(error(sntp).isEmpty());
        page.network->setField("sync", true); sntp = page.item("le_network_device_sntp_ip"); QVERIFY(sntp); QTRY_VERIFY(!error(sntp).isEmpty());
        page.network->setField("sync", false); QTRY_VERIFY(error(sntp).isEmpty());
        page.network->setDeviceField(id, "ip104", "192.0.2.999");
        auto *channel = page.item("le_network_device_104_0"); QVERIFY(channel); QTRY_VERIFY(!error(channel).isEmpty());
        page.network->setDeviceField(id, "enabled", false);
        channel = page.item("le_network_device_104_0"); QVERIFY(channel && !channel->isEnabled());
        QVERIFY(error(channel).isEmpty()); QVERIFY(!errorTip(channel)->property("visible").toBool());
        page.network->setDeviceField(id, "enabled", true);
        channel = page.item("le_network_device_104_0"); QVERIFY(channel); QTRY_VERIFY(!error(channel).isEmpty());
        QVERIFY2(page.warnings.isEmpty(), page.warnings.isEmpty() ? "" : qPrintable(page.warnings.first().toString()));
    }

    void legacyInvalidConfiguration()
    {
        NetworkInputPage page; QVERIFY(page.open("station_remote_check"));
        const QString saved = "legacy-invalid-address-that-must-not-be-truncated";
        const auto id = page.network->devices().first().toMap().value("id").toString();
        page.network->setDeviceField(id, "ip104", saved);
        auto *input = page.item("le_network_device_104_0"); QVERIFY(input);
        QTRY_COMPARE(input->property("text").toString(), saved);
        QCOMPARE(input->property("maximumLength").toInt(), saved.size()); QTRY_VERIFY(!error(input).isEmpty());
        QVERIFY(page.focus(input)); QTRY_VERIFY(errorTip(input)->property("visible").toBool());
        QVERIFY(page.type(input, "192.0.2.10")); QCOMPARE(page.draft(input), QString("192.0.2.10"));
        QTRY_COMPARE(input->property("maximumLength").toInt(), 15); QVERIFY(error(input).isEmpty());
        QTest::keyClick(page.window, Qt::Key_Tab);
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
        NetworkInputPage page(true); QVERIFY(page.open(mode));
        if (server) {
            page.network->setField("netcard", "test61850");
            page.network->setField("ip", "192.0.2.10"); page.network->setField("mask", "255.255.255.0");
            const auto devices = page.network->devices();
            page.network->setDeviceField(devices.at(0).toMap().value("id").toString(), "ip", "192.0.2.21");
            page.network->setDeviceField(devices.at(1).toMap().value("id").toString(), "ip", "203.0.113.30");
        } else page.network->setDeviceField(page.network->devices().first().toMap().value("id").toString(), "ip104", "192.0.2.10");
        const QString name = server ? "le_network_shared_ip" : "le_network_device_104_0";
        auto *input = page.item(name); QVERIFY(input);
        auto *button = page.item("btn_network_establish"); QVERIFY(button);
        const auto saved = page.fixture.rows(server ? "SELECT * FROM protocol_61850_config" : "SELECT * FROM iec104_config");
        QVERIFY(page.type(input, "")); QCOMPARE(page.draft(input), QString()); QVERIFY(input->hasActiveFocus());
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
        QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
        input = page.item(name); QVERIFY(input); QTRY_VERIFY(input->hasActiveFocus());
        QVERIFY(page.draft(input).isEmpty()); QTRY_VERIFY(!error(input).isEmpty());
        QVERIFY(!(server ? page.network->serverMessage() : page.network->clientMessage()).isEmpty());
        QVERIFY(!page.network->busy()); QVERIFY(!page.network->active104()); QVERIFY(!page.network->activeServer());
        QVERIFY(page.network->preview().isEmpty());
        QCOMPARE(page.fixture.rows(server ? "SELECT * FROM protocol_61850_config" : "SELECT * FROM iec104_config"), saved);
        QVERIFY2(page.warnings.isEmpty(), page.warnings.isEmpty() ? "" : qPrintable(page.warnings.first().toString()));
    }

    void iedSummaryOpensSettings_data()
    {
        QTest::addColumn<QString>("mode");
        QTest::addColumn<int>("width");
        for (const auto &mode : {QString("station_remote_check"), QString("master_station_simulation"),
                                 QString("master_station_point_match"), QString("sequence_forwarding")}) {
            for (const int width : {820, 1800})
                QTest::newRow(qPrintable(mode + QString::number(width))) << mode << width;
        }
    }
    void iedSummaryOpensSettings()
    {
        QFETCH(QString, mode); QFETCH(int, width);
        NetworkInputPage page; QVERIFY(page.open(mode, width));
        auto *summary = page.item("btn_network_ied_summary");
        auto *settingsButton = page.item("btn_network_settings");
        QVERIFY(settingsButton && settingsButton->isVisible());
        QTRY_VERIFY(settingsButton->width() >= 30 && settingsButton->width() <= 44);
        QTRY_VERIFY(settingsButton->height() >= 30 && settingsButton->height() <= 44);
        if (page.network->serverSupported()) {
            QVERIFY(summary && summary->isVisible());
            auto *separator = page.item("sep_network_access_settings"); QVERIFY(separator && separator->isVisible());
            auto *access = page.item("btn_network_access_switch_new"); QVERIFY(access && access->isVisible());
            QTRY_VERIFY(summary->width() > 0 && summary->height() > 0);
            QTRY_VERIFY(summary->mapToScene(QPointF(summary->width(), 0)).x()
                        <= settingsButton->mapToScene(QPointF()).x());
            QTRY_VERIFY(settingsButton->mapToScene(QPointF(settingsButton->width(), 0)).x()
                        <= separator->mapToScene(QPointF()).x());
            QTRY_VERIFY(separator->mapToScene(QPointF(separator->width(), 0)).x()
                        <= access->mapToScene(QPointF()).x());
            QTRY_VERIFY(qAbs(summary->mapToScene(QPointF(0, summary->height() / 2)).y()
                             - access->mapToScene(QPointF(0, access->height() / 2)).y()) < 1);
            QVERIFY(page.click(summary));
            QTRY_VERIFY(page.item("le_network_settings_ied_search")
                        && page.item("le_network_settings_ied_search")->isVisible());
            QVERIFY(page.item("btn_network_settings_61850")->property("checked").toBool());
            auto *port104 = page.item("le_network_settings_port104");
            QVERIFY(!port104 || !port104->isVisible());
            QVERIFY(page.click(page.item("btn_network_settings_cancel")));
        } else {
            QVERIFY(!summary || !summary->isVisible());
        }
        QVERIFY(page.click(settingsButton));
        if (page.network->channel104Supported()) {
            QTRY_VERIFY(page.item("le_network_settings_port104")
                        && page.item("le_network_settings_port104")->isVisible());
            QVERIFY(page.item("btn_network_settings_104")->property("checked").toBool());
            auto *search = page.item("le_network_settings_ied_search");
            QVERIFY(!search || !search->isVisible());
        } else {
            QTRY_VERIFY(page.item("le_network_settings_ied_search")
                        && page.item("le_network_settings_ied_search")->isVisible());
            QVERIFY(page.item("btn_network_settings_61850")->property("checked").toBool());
        }
        QVERIFY(page.click(page.item("btn_network_settings_cancel")));
        QVERIFY(page.warnings.isEmpty());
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
        const int selected = savedSubset ? 1 : iedCount;
        QCOMPARE(page.network->fields().value("selectedCount").toInt(), selected);
        const auto scope = page.network->ieds();
        QVERIFY(page.openIedSettings());
        auto *count = page.item("lbl_network_settings_ied_count"); QVERIFY(count && count->isVisible());
        QQuickItem *heading = nullptr;
        for (auto *item : count->parentItem()->childItems())
            if (item->property("text").toString() == QString("模拟 IED")) heading = item;
        QVERIFY(heading && heading->isVisible());
        QTRY_VERIFY(heading->width() >= heading->implicitWidth());
        QTRY_VERIFY(count->width() >= count->implicitWidth());
        QTRY_VERIFY(!QRectF(heading->mapToScene({}), heading->size()).intersects(QRectF(count->mapToScene({}), count->size())));
        QCOMPARE(count->property("text").toString(), QString("已选 %1 / %2").arg(selected).arg(iedCount));
        for (int index = 0; index < qMin(2, iedCount); ++index) {
            QTRY_VERIFY(page.item(QString("chk_network_settings_ied_%1").arg(index)));
            auto *ied = page.item(QString("chk_network_settings_ied_%1").arg(index)); QVERIFY(ied);
            QCOMPARE(ied->property("checked").toBool(), scope[index].toMap().value("selected").toBool());
        }
        page.network->setField("dual", true);
        QCOMPARE(page.network->ieds(), scope);
        QCOMPARE(count->property("text").toString(), QString("已选 %1 / %2").arg(selected).arg(iedCount));
        page.network->setField("dual", false);
        QCOMPARE(page.network->ieds(), scope);
        QVERIFY(page.click(page.item("btn_network_settings_cancel")));
        QCOMPARE(page.network->ieds(), scope);
        QVERIFY(page.openIedSettings());
        auto *all = page.item("chk_network_settings_ied_all"); QVERIFY(all && all->isEnabled());
        if (!savedSubset) QVERIFY(page.click(all));
        QVERIFY(page.click(all));
        QCOMPARE(page.network->ieds(), scope);
        count = page.item("lbl_network_settings_ied_count"); QVERIFY(count);
        QCOMPARE(count->property("text").toString(), QString("已选 %1 / %1").arg(iedCount));
        QVERIFY(page.click(page.item("btn_network_settings_save")));
        QTRY_VERIFY(!page.network->busy());
        QCOMPARE(page.network->fields().value("selectedCount").toInt(), iedCount);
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
        QVERIFY(page.openIedSettings());
        QTRY_VERIFY(page.item("chk_network_settings_ied_0"));
        if (!qEnvironmentVariableIsEmpty("PMG_QML_NETWORK_INPUT_CAPTURE_DIR")) QTest::qWait(300);
        QVERIFY(page.capture(QString(".settings.%1").arg(width)));
        const auto original = page.network->ieds(); QCOMPARE(original.size(), 2);
        QVERIFY(page.click(page.item("chk_network_settings_ied_0")));
        QCOMPARE(page.network->ieds(), original); // Dialog edits remain a draft.
        auto *search = page.item("le_network_settings_ied_search"); QVERIFY(search);
        QVERIFY(page.type(search, " " + original.last().toMap().value("name").toString().toLower() + " "));
        QTRY_VERIFY(page.item("chk_network_settings_ied_1") && page.item("chk_network_settings_ied_1")->isVisible());
        QCOMPARE(page.network->ieds(), original);
        QVERIFY(page.type(search, original.first().toMap().value("ip").toString()));
        QTRY_VERIFY(page.item("chk_network_settings_ied_0"));
        QVERIFY(!page.item("chk_network_settings_ied_0")->property("checked").toBool());
        page.network->setField("dual", true);
        QVERIFY(page.type(search, original.first().toMap().value("ipB").toString()));
        QTRY_VERIFY(page.item("chk_network_settings_ied_0"));
        QCOMPARE(page.network->ieds(), original);
        QVERIFY(page.type(search, "does-not-match")); QTRY_COMPARE(page.network->iedModel()->rowCount(), 0);
        auto *all = page.item("chk_network_settings_ied_all"); QVERIFY(all && all->isEnabled());
        QCOMPARE(all->property("checkState").toInt(), int(Qt::PartiallyChecked));
        QVERIFY(page.click(all)); QTRY_COMPARE(all->property("checkState").toInt(), int(Qt::Checked));
        QVERIFY(page.click(all)); QTRY_COMPARE(all->property("checkState").toInt(), int(Qt::Unchecked));
        QCOMPARE(page.network->ieds(), original);
        QVERIFY(page.type(search, "")); QTRY_VERIFY(page.item("chk_network_settings_ied_1"));
        QVERIFY(page.click(page.item("chk_network_settings_ied_1")));
        QVERIFY(page.click(page.item("btn_network_settings_cancel")));
        QCOMPARE(page.network->ieds(), original);
        QVERIFY(page.openIedSettings());
        QVERIFY(page.click(page.item("chk_network_settings_ied_0")));
        QVERIFY(page.click(page.item("btn_network_settings_save")));
        QTRY_VERIFY(!page.network->busy());
        QCOMPARE(page.network->fields().value("selectedCount").toInt(), 1);
        QVERIFY(!page.network->ieds().first().toMap().value("selected").toBool());
        QVERIFY(page.network->ieds().last().toMap().value("selected").toBool());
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
        QVERIFY(page.openIedSettings());
        QTRY_VERIFY(page.item("chk_network_settings_ied_0"));
        const QPointer<QQuickItem> first = page.item("chk_network_settings_ied_0");
        const auto scope = page.network->ieds();
        auto *automatic = page.imports.simulation()->property("automatic").value<QObject *>(); QVERIFY(automatic);
        auto *table = automatic->property("table").value<QAbstractItemModel *>(); QVERIFY(table);
        QSignalSpy resets(table, &QAbstractItemModel::modelReset);
        QSignalSpy communication(page.network, &NetworkPageState::changed);
        QSignalSpy navigation(&page.imports, &ImportPageState::workflowNavigationChanged);
        auto *iedModel = page.network->iedModel();
        QSignalSpy iedResets(iedModel, &QAbstractItemModel::modelReset);
        QSignalSpy rowChanges(iedModel, &QAbstractItemModel::dataChanged);
        QVERIFY(page.click(first));
        QCOMPARE(page.network->ieds(), scope);
        QCOMPARE(communication.size(), 0); QCOMPARE(navigation.size(), 0); QCOMPARE(resets.size(), 0);
        QCOMPARE(iedResets.size(), 0); QCOMPARE(rowChanges.size(), 0);
        QVERIFY(first); QCOMPARE(page.item("chk_network_settings_ied_0"), first.data());
        QVERIFY(!first->property("checked").toBool());
        const auto last = scope.last().toMap();
        QVERIFY(page.type(page.item("le_network_settings_ied_search"), " " + last.value("name").toString().toLower() + " "));
        QTRY_COMPARE(iedModel->rowCount(), 1);
        QTRY_VERIFY(page.item("chk_network_settings_ied_49"));
        const QPointer<QQuickItem> filtered = page.item("chk_network_settings_ied_49"); QVERIFY(filtered);
        QVERIFY(page.click(filtered)); QVERIFY(filtered); QVERIFY(!filtered->property("checked").toBool());
        auto *all = page.item("chk_network_settings_ied_all"); QVERIFY(all);
        QVERIFY(page.click(all)); QVERIFY(filtered && filtered->property("checked").toBool());
        QVERIFY(page.click(all)); QVERIFY(filtered && !filtered->property("checked").toBool());
        QVERIFY(page.click(all)); QVERIFY(filtered && filtered->property("checked").toBool());
        QCOMPARE(page.network->ieds(), scope); QCOMPARE(iedModel->rowCount(), 1);
        QCOMPARE(iedResets.size(), 0); QCOMPARE(rowChanges.size(), 0); QCOMPARE(resets.size(), 0);
        QCOMPARE(communication.size(), 0); QCOMPARE(navigation.size(), 0);
        QVERIFY(page.type(page.item("le_network_settings_ied_search"), ""));
        QTRY_COMPARE(iedModel->rowCount(), 50); QCOMPARE(page.network->iedCount(), 50);
        QVERIFY(page.click(page.item("btn_network_settings_cancel")));
        QCOMPARE(page.network->ieds(), scope); QVERIFY(page.warnings.isEmpty());
    }

    void configurationEditsPreserveIedList()
    {
        NetworkInputPage page; QVERIFY(page.open("station_remote_check", 1800, 1000, {}, 50));
        QVERIFY(page.openIedSettings());
        QTRY_VERIFY(page.item("chk_network_settings_ied_0"));
        const QPointer<QQuickItem> firstIed = page.item("chk_network_settings_ied_0");
        const auto scope = page.network->ieds();
        const auto *meta = page.network->metaObject();
        QSignalSpy iedNotifications(page.network, meta->property(meta->indexOfProperty("ieds")).notifySignal());
        QSignalSpy receiverNotifications(page.network, meta->property(meta->indexOfProperty("receivers")).notifySignal());
        QVERIFY(iedNotifications.isValid()); QVERIFY(receiverNotifications.isValid());
        for (const auto &action : {QString("sync-on"), QString("sync-off"), QString("add-remote"), QString("remove-added"), QString("remove-backend")}) {
            iedNotifications.clear(); receiverNotifications.clear();
            const auto before = page.network->receivers();
            if (action.startsWith("sync-")) {
                page.network->setField("sync", action == "sync-on");
                QCOMPARE(page.network->fields().value("sync").toBool(), action == "sync-on");
                QCOMPARE(page.network->receivers(), before); QCOMPARE(receiverNotifications.size(), 0);
            } else {
                if (action == "add-remote") page.network->addDevice("remote");
                else {
                    const auto devices = page.network->devices();
                    const int index = action == "remove-added" ? devices.size() - 1 : 1;
                    page.network->removeDevice(devices.at(index).toMap().value("id").toString());
                }
                QCOMPARE(receiverNotifications.size(), 1);
            }
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
            QCoreApplication::processEvents();
            QCOMPARE(iedNotifications.size(), 0); QVERIFY2(firstIed, qPrintable(action));
            QCOMPARE(page.item("chk_network_settings_ied_0"), firstIed.data());
            QCOMPARE(page.network->ieds(), scope);
        }
        QCOMPARE(page.network->receivers().size(), 1);
        page.imports.closeProject(); QVERIFY(page.network->ieds().isEmpty());
        QVERIFY(page.warnings.isEmpty());
    }

    void iedSearchFindsLastRow()
    {
        NetworkInputPage page; QVERIFY(page.open("station_remote_check", 1800, 1000, {}, 50));
        QVERIFY(page.openIedSettings());
        const auto original = page.network->ieds(); QCOMPARE(original.size(), 50);
        auto *search = page.item("le_network_settings_ied_search"); QVERIFY(search);
        for (const auto &name : {original.last().toMap().value("name").toString(), QString("IED50")}) {
            int index = -1;
            for (int row = 0; row < original.size(); ++row)
                if (original[row].toMap().value("name").toString() == name) index = row;
            QVERIFY(index >= 0); QVERIFY(page.type(search, name));
            const auto objectName = QString("chk_network_settings_ied_%1").arg(index);
            QTRY_VERIFY(page.item(objectName) && page.item(objectName)->isVisible());
            QCOMPARE(page.network->ieds(), original);
        }
        int targetIndex = -1;
        for (int index = 0; index < original.size(); ++index)
            if (original[index].toMap().value("name").toString() == "IED50") targetIndex = index;
        QVERIFY(targetIndex >= 0);
        QVERIFY(page.click(page.item(QString("chk_network_settings_ied_%1").arg(targetIndex))));
        QCOMPARE(page.network->ieds(), original);
        QVERIFY(page.click(page.item("btn_network_settings_save")));
        QTRY_VERIFY(!page.network->busy());
        QCOMPARE(page.network->fields().value("selectedCount").toInt(), 49);
        QVERIFY(!page.network->ieds()[targetIndex].toMap().value("selected").toBool());
        for (int index = 0; index < original.size(); ++index)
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
        QVERIFY(page.openIedSettings());
        QTRY_VERIFY(page.item("chk_network_settings_ied_0"));
        const auto scope = page.network->ieds();
        if (preview) {
            page.network->setField("netcard", "eth0");
            const auto devices = page.network->devices();
            page.network->setDeviceField(devices.at(0).toMap().value("id").toString(), "ip", "192.0.2.21");
            page.network->setDeviceField(devices.at(1).toMap().value("id").toString(), "ip", "203.0.113.30");
            page.network->startServer(); QVERIFY(page.network->busy());
            QVERIFY(!page.item("chk_network_settings_ied_all")->isEnabled());
            QVERIFY(!page.item("chk_network_settings_ied_0")->isEnabled());
            QTRY_VERIFY(!page.network->busy());
            QVERIFY2(!page.network->preview().isEmpty(), qPrintable(page.network->serverMessage()));
        } else {
            page.imports.prepareImport(1, QUrl::fromLocalFile(page.fixture.scd()));
            QVERIFY(page.network->parametersFrozen());
        }
        auto *search = page.item("le_network_settings_ied_search"); QVERIFY(search && search->isEnabled());
        QVERIFY(!page.item("chk_network_settings_ied_all")->isEnabled());
        QVERIFY(!page.item("chk_network_settings_ied_0")->isEnabled());
        QVERIFY(search->setProperty("text", scope.last().toMap().value("name").toString()));
        QVERIFY(QMetaObject::invokeMethod(search, "textEdited"));
        QTRY_VERIFY(page.item("chk_network_settings_ied_1") && page.item("chk_network_settings_ied_1")->isVisible());
        QVERIFY(!page.item("chk_network_settings_ied_1")->isEnabled());
        QCOMPARE(page.network->ieds(), scope);
        page.network->selectIed(scope.first().toMap().value("name").toString(), false);
        page.network->toggleAllIeds(); QCOMPARE(page.network->ieds(), scope);
        if (preview) page.network->confirmNetwork(false);
        else { QTRY_VERIFY(page.imports.awaitingConfirmation()); page.imports.cancelImport(); }
        QTRY_VERIFY(!page.network->parametersFrozen() && page.network->preview().isEmpty());
        QTRY_VERIFY(page.item("chk_network_settings_ied_all")->isEnabled());
        QVERIFY(page.warnings.isEmpty());
    }
    void inactiveChannelReuse()
    {
        NetworkInputPage page; QVERIFY(page.open("master_station_simulation"));
        auto *n = page.network;
        const auto firstId = n->devices().first().toMap().value("id").toString();
        n->setDeviceField(firstId, "ip104", "192.0.2.10"); n->addDevice("remote");
        QCOMPARE(n->devices().size(), 2);
        const auto secondId = n->devices().at(1).toMap().value("id").toString();
        n->setDeviceField(secondId, "ip104", "192.0.2.20"); n->setCurrentDevice(secondId);
        QCOMPARE(n->fields().value("activeChannel").toInt(), 1);
        n->setDeviceField(secondId, "enabled", false);
        QCOMPARE(n->fields().value("activeChannel").toInt(), 0);
        auto *second = page.item("le_network_device_104_1"); QVERIFY(second && second->isVisible() && !second->isEnabled());
        QCOMPARE(second->property("text").toString(), QString("192.0.2.20"));
        n->setDeviceField(secondId, "enabled", true);
        second = page.item("le_network_device_104_1"); QVERIFY(second && second->isVisible() && second->isEnabled());
        QCOMPARE(second->property("text").toString(), QString("192.0.2.20"));
        n->setCurrentDevice(secondId); QCOMPARE(n->fields().value("activeChannel").toInt(), 1);
        QVERIFY(page.warnings.isEmpty());
    }

    void receiverDefaults_data()
    {
        QTest::addColumn<QString>("mode"); QTest::addColumn<int>("count");
        QTest::newRow("station") << QString("station_remote_check") << 2;
        QTest::newRow("master-simulation") << QString("master_station_simulation") << 0;
        QTest::newRow("master-match") << QString("master_station_point_match") << 1;
        QTest::newRow("sequence") << QString("sequence_forwarding") << 2;
    }

    void receiverDefaults()
    {
        QFETCH(QString, mode); QFETCH(int, count);
        NetworkInputPage page; QVERIFY(page.open(mode));
        const auto rows = page.network->receivers(); QCOMPARE(rows.size(), count);
        if (count > 0) {
            QCOMPARE(rows[0].toMap().value("role").toString(), QString("remote"));
            QVERIFY(rows[0].toMap().value("enabled").toBool());
        }
        if (count == 2) {
            QCOMPARE(rows[1].toMap().value("role").toString(), QString("backend"));
            QVERIFY(rows[1].toMap().value("enabled").toBool());
        } else if (count == 0) QVERIFY(!page.item("le_network_device_a_0") || !page.item("le_network_device_a_0")->isVisible());
        QVERIFY2(page.warnings.isEmpty(), page.warnings.isEmpty() ? "" : qPrintable(page.warnings.first().toString()));
    }

    void masterDefaultSavePreservesDevices()
    {
        NetworkInputPage page(true); QVERIFY(page.open("master_station_point_match"));
        auto *network = page.network;
        const auto devices = network->devices(); QCOMPARE(devices.size(), 2);
        QCOMPARE(devices[0].toMap().value("role").toString(), QString("master"));
        QCOMPARE(devices[1].toMap().value("role").toString(), QString("remote"));
        const auto masterId = devices[0].toMap().value("id").toString();
        const auto remoteId = devices[1].toMap().value("id").toString();
        network->setField("netcard", "test61850"); network->setField("ip", "192.0.2.10");
        network->setField("mask", "255.255.255.0"); network->setDeviceField(remoteId, "ip", "192.0.2.21");
        network->setDeviceField(masterId, "ip104", "127.0.0.1");
        auto *button = page.item("btn_network_establish"); QVERIFY(button); QVERIFY(page.click(button));
        QTRY_COMPARE(page.networkRequests.size(), 1); QTRY_VERIFY(!network->busy());
        QVERIFY(page.networkRequests[0].value("combined").toBool());
        QVERIFY(page.networkRequests[0].contains("static104Batch")); QVERIFY(page.networkRequests[0].contains("plan"));
        QVERIFY(network->preview().isEmpty()); QVERIFY(network->startupFailed()); QVERIFY(!network->activeServer());
        auto saved = ChannelConfigRepository::readUnified(page.fixture.directory.path()); QVERIFY(saved.error.isEmpty());
        Iec61850ReceiverConfig config; QVERIFY(Iec61850ReceiverConfigPolicy::decode(saved.server.receiverNetworkJson, &config));
        QCOMPARE(config.receivers.size(), 1); QCOMPARE(config.receivers[0].role, QString("remote"));
        QCOMPARE(config.receivers[0].ip, QString("192.0.2.21"));
        page.imports.closeProject(); QVERIFY(!page.imports.hasProject());
        page.imports.openProject(QUrl::fromLocalFile(page.fixture.directory.path()));
        QTRY_VERIFY(network->ready() && !page.imports.busy());
        const auto reloaded = network->devices(); QCOMPARE(reloaded.size(), 2);
        QCOMPARE(reloaded[0].toMap().value("id").toString(), masterId);
        QCOMPARE(reloaded[1].toMap().value("id").toString(), remoteId);
        QCOMPARE(reloaded[0].toMap().value("ip104").toString(), QString("127.0.0.1"));
        QCOMPARE(reloaded[1].toMap().value("ip").toString(), QString("192.0.2.21"));
        network->addDevice("backend"); QCOMPARE(network->devices().size(), 2);
        QVERIFY2(page.warnings.isEmpty(), page.warnings.isEmpty() ? "" : qPrintable(page.warnings.first().toString()));
    }

    void directAccessUsesSelectedInterfaceAddresses()
    {
        NetworkInputPage page; QVERIFY(page.open("station_remote_check"));
        auto *direct = page.item("btn_network_access_direct_new"); QVERIFY(direct);
        QVERIFY(page.click(direct)); QTRY_VERIFY(page.network->fields().value("directLink").toBool());
        for (int index = 0; index < 2; ++index) {
            auto *card = page.item(QString("cmb_network_device_card_%1").arg(index));
            auto *deviceIp = page.item(QString("le_network_device_a_%1").arg(index));
            QVERIFY(card && card->isVisible()); QVERIFY(deviceIp && deviceIp->isVisible());
            QVERIFY(!page.item(QString("le_network_device_local_ip_%1").arg(index)));
        }
        auto *uplinkIp = page.item("le_network_device_uplink_ip_0");
        QVERIFY(uplinkIp && uplinkIp->isVisible());
        auto *grid = page.item("grid_network_devices"); QVERIFY(grid);
        auto cardFor = [grid](QQuickItem *item) {
            while (item && item->parentItem() != grid) item = item->parentItem();
            return item;
        };
        auto *remoteCard = cardFor(uplinkIp);
        auto *backendInput = page.item("le_network_device_a_1"); QVERIFY(backendInput);
        auto *backendCard = cardFor(backendInput);
        QVERIFY(remoteCard && backendCard && remoteCard != backendCard);
        QTRY_VERIFY(qAbs(remoteCard->height() - backendCard->height()) <= 1);
        const auto backendInputY = backendInput->mapToItem(backendCard, QPointF()).y();
        QVERIFY(page.click(page.item("btn_network_device_advanced104_0")));
        QTRY_VERIFY(page.item("le_network_device_uplink_mask_0")->isVisible());
        QTRY_VERIFY(remoteCard->height() > 400);
        QTRY_VERIFY(qAbs(remoteCard->height() - backendCard->height()) <= 1);
        QTRY_VERIFY(qAbs(backendInput->mapToItem(backendCard, QPointF()).y() - backendInputY) <= 1);
        QVERIFY2(page.warnings.isEmpty(), page.warnings.isEmpty() ? "" : qPrintable(page.warnings.first().toString()));
    }

    void interfaceChoicesShowLinkStatus()
    {
        NetworkInputPage page;
        NetworkInterfaceInfo disconnected; disconnected.name = "eth-off"; disconnected.linkState = NetworkLinkState::Disconnected;
        NetworkInterfaceInfo unknown; unknown.name = "eth-unknown";
        NetworkInterfaceInfo connected; connected.name = "eth-on"; connected.ip = "192.0.2.10";
        connected.netmask = "255.255.255.0"; connected.linkState = NetworkLinkState::Connected;
        QVector<NetworkInterfaceInfo> interfaces{disconnected, unknown, connected};
        NetworkPageState state(&page.imports, [] { return ManagedNetworkRecoverySnapshot{}; }, {}, [&] { return interfaces; });
        QVERIFY(page.open("station_remote_check")); QTRY_VERIFY(state.ready());
        auto *root = page.item("bar_network_startup");
        while (root && root->metaObject()->indexOfProperty("network") < 0) root = root->parentItem();
        QVERIFY(root); QVERIFY(root->setProperty("network", QVariant::fromValue(static_cast<QObject *>(&state))));
        const auto restore = qScopeGuard([&] { root->setProperty("network", QVariant::fromValue(static_cast<QObject *>(page.network))); });
        auto *card = page.item("cmb_network_shared_card"); QVERIFY(card);
        auto model = [&] { return card->property("model").toList(); };
        QTRY_COMPARE(model().size(), 3);
        QVERIFY(!page.item("chk_network_show_inactive_interfaces"));
        QCOMPARE(model()[0].toMap().value("name").toString(), QString("eth-on"));
        QVERIFY(model()[0].toMap().value("title").toString().contains("已连接 · 192.0.2.10"));
        QCOMPARE(model()[1].toMap().value("name").toString(), QString("eth-unknown"));
        QVERIFY(model()[1].toMap().value("title").toString().contains("状态未知 · 无 IPv4"));
        QCOMPARE(model()[2].toMap().value("name").toString(), QString("eth-off"));
        QVERIFY(model()[2].toMap().value("title").toString().contains("未连接或未启用 · 无 IPv4"));
        QVERIFY(card->setProperty("currentIndex", 2));
        QVERIFY(QMetaObject::invokeMethod(card, "activated", Q_ARG(int, 2)));
        QTRY_COMPARE(state.fields().value("netcard").toString(), QString("eth-off"));
        QVERIFY(card->property("displayText").toString().contains("未连接或未启用"));
        interfaces[0].linkState = NetworkLinkState::Connected;
        QVERIFY(page.click(page.item("btn_network_refresh_devices")));
        QTRY_COMPARE(state.fields().value("netcard").toString(), QString("eth-off"));
        QTRY_VERIFY(card->property("displayText").toString().contains("已连接"));
        QVERIFY(page.click(page.item("btn_network_interfaces_refreshed_confirm")));
        interfaces.removeFirst(); state.refreshInterfaces();
        QTRY_COMPARE(card->property("displayText").toString(), QString("eth-off · 网卡未找到"));
        QCOMPARE(state.fields().value("netcard").toString(), QString("eth-off"));
        interfaces = {disconnected}; state.refreshInterfaces(); state.setField("netcard", "");
        QTRY_COMPARE(model().size(), 1);
        QTRY_COMPARE(card->property("displayText").toString(), QString("请选择网卡"));
        interfaces.clear(); state.refreshInterfaces();
        QTRY_COMPARE(model().size(), 0);
        QTRY_COMPARE(card->property("displayText").toString(), QString("无可选网卡"));
        QVERIFY2(page.warnings.isEmpty(), page.warnings.isEmpty() ? "" : qPrintable(page.warnings.first().toString()));
    }

    void refreshInterfacesAcrossAccessModes()
    {
        NetworkInputPage page; QVERIFY(page.open("master_station_point_match"));
        auto *refresh = page.item("btn_network_refresh_devices"); QVERIFY(refresh);
        auto *direct = page.item("btn_network_access_direct_new"); QVERIFY(direct);
        auto *switchAccess = page.item("btn_network_access_switch_new"); QVERIFY(switchAccess);
        QVERIFY(page.item("btn_network_single_new")); QVERIFY(page.item("btn_network_dual_new"));
        auto *dialog = page.window->findChild<QObject *>("dlg_network_interfaces_refreshed");
        QVERIFY(!dialog || !dialog->property("visible").toBool());
        auto verifyRefresh = [&] {
            if (QTest::currentTestFailed()) return;
            QVERIFY(refresh->isVisible() && refresh->isEnabled());
            const auto before = page.network->devices(); QVERIFY(page.click(refresh));
            QVERIFY(dialog);
            QTRY_VERIFY(dialog->property("opened").toBool());
            auto *message = page.item("lbl_network_interfaces_refreshed"); QVERIFY(message && message->isVisible());
            QCOMPARE(message->property("text").toString(), QString("网卡列表已刷新。"));
            auto *confirm = page.item("btn_network_interfaces_refreshed_confirm"); QVERIFY(confirm && confirm->isVisible());
            QCOMPARE(confirm->property("text").toString(), QString("确定"));
            QTRY_VERIFY(confirm->hasActiveFocus());
            QTest::keyClick(page.window, Qt::Key_Escape);
            QVERIFY(dialog->property("opened").toBool());
            QTest::mouseClick(page.window, Qt::LeftButton, Qt::NoModifier, QPoint(4, page.window->height() / 2));
            QVERIFY(dialog->property("opened").toBool());
            QVERIFY(page.click(confirm));
            QTRY_VERIFY(!dialog->property("visible").toBool());
            QCOMPARE(page.network->devices(), before);
        };
        QVERIFY(page.item("btn_network_single_new")->isVisible() && page.item("btn_network_dual_new")->isVisible()); verifyRefresh();
        QVERIFY(page.click(direct)); QTRY_VERIFY(page.network->fields().value("directLink").toBool());
        QTRY_VERIFY(page.item("btn_network_single_new") && page.item("btn_network_dual_new"));
        QVERIFY(page.item("btn_network_single_new")->isVisible() && !page.item("btn_network_single_new")->isEnabled());
        QVERIFY(page.item("btn_network_dual_new")->isVisible() && !page.item("btn_network_dual_new")->isEnabled()); verifyRefresh();
        QVERIFY(page.click(switchAccess)); QTRY_VERIFY(!page.network->fields().value("directLink").toBool());
        QTRY_VERIFY(page.item("btn_network_single_new") && page.item("btn_network_dual_new"));
        QVERIFY(page.item("btn_network_single_new")->isVisible() && page.item("btn_network_dual_new")->isVisible());
        QVERIFY(page.click(page.item("btn_network_dual_new"))); QTRY_VERIFY(page.network->fields().value("dual").toBool());
        QVERIFY(!direct->isEnabled()); verifyRefresh();
        QVERIFY(page.click(page.item("btn_network_single_new"))); QTRY_VERIFY(!page.network->fields().value("dual").toBool()); verifyRefresh();
        page.window->resize(page.window->minimumWidth(), 1000); QTRY_COMPARE(page.window->width(), page.window->minimumWidth());
        verifyRefresh(); QVERIFY2(page.warnings.isEmpty(), page.warnings.isEmpty() ? "" : qPrintable(page.warnings.first().toString()));
    }

    void accessModeChangesOnlyNotifyAffectedConfiguration()
    {
        NetworkInputPage page; QVERIFY(page.open("master_station_point_match", 1800, 1000, {}, 50));
        auto *direct = page.item("btn_network_access_direct_new"); QVERIFY(direct);
        auto *switched = page.item("btn_network_access_switch_new"); QVERIFY(switched);
        const auto initialDevices = page.network->devices(); const auto initialIeds = page.network->ieds();
        QSignalSpy iedChanges(page.network, &NetworkPageState::iedsChanged);
        QVERIFY(page.click(direct)); QVERIFY(page.network->fields().value("directLink").toBool());
        QCOMPARE(page.network->devices(), initialDevices); QCOMPARE(page.network->ieds(), initialIeds); QCOMPARE(iedChanges.size(), 0);
        QVERIFY(page.click(switched)); QVERIFY(!page.network->fields().value("directLink").toBool());
        QCOMPARE(page.network->devices(), initialDevices); QCOMPARE(page.network->ieds(), initialIeds); QCOMPARE(iedChanges.size(), 0);
        QVERIFY(page.click(direct)); QVERIFY(page.network->fields().value("directLink").toBool());
        QCOMPARE(page.network->devices(), initialDevices); QCOMPARE(page.network->ieds(), initialIeds); QCOMPARE(iedChanges.size(), 0);
        QVERIFY(page.warnings.isEmpty());
    }

    void masterCardPopupSurvivesAddressCommit_data()
    {
        QTest::addColumn<bool>("direct");
        QTest::newRow("shared") << false;
        QTest::newRow("direct") << true;
    }

    void masterCardPopupSurvivesAddressCommit()
    {
        QFETCH(bool, direct);
        NetworkInputPage page(false, [](ImportPageState *imports) {
            return new NetworkPageState(imports, [] { return ManagedNetworkRecoverySnapshot{}; }, {}, [] {
                NetworkInterfaceInfo first; first.name = "eth1"; first.ip = "192.0.2.10";
                NetworkInterfaceInfo second; second.name = "eth2"; second.ip = "192.0.2.11";
                return QVector<NetworkInterfaceInfo>{first, second};
            });
        });
        QVERIFY(page.open("master_station_point_match"));
        MasterStationPointMatchStore store; store.setDatabase(page.fixture.db);
        QVERIFY(store.createTables());
        QSqlQuery rows(page.fixture.db);
        QVERIFY(rows.exec("INSERT INTO master_point(project_id, master_point_no, name, point_type, ioa, asdu) "
                          "VALUES (1, 1, 'probe', 1, 1, 1)"));
        auto *master = qobject_cast<MasterStationPointMatchState *>(page.imports.masterPointMatch());
        QVERIFY(master);
        master->reload();
        QTRY_VERIFY(master->ready() && master->table()->rowCount() == 1);

        const auto deviceId = page.network->devices().first().toMap().value("id").toString();
        if (direct) {
            page.network->setField("directLink", true);
            page.network->setDeviceField(deviceId, "clientCard", "eth1");
        } else {
            page.network->setField("netcard", "eth1");
        }
        const QString cardName = direct ? "cmb_network_device_uplink_card_0" : "cmb_network_shared_card";
        const QString addressName = direct ? "le_network_device_uplink_ip_0" : "le_network_shared_ip";
        const QString addressField = direct ? "clientIp" : "ip";
        const QPointer<QQuickItem> card = page.item(cardName);
        QVERIFY(card && card->isVisible());
        const QPointer<QObject> popup = card->property("popup").value<QObject *>();
        QVERIFY(popup);
        QSignalSpy resets(master->table(), &QAbstractItemModel::modelReset);
        QSignalSpy changed(page.network, &NetworkPageState::changed);
        auto openCard = [&] {
            const QPoint center = card->mapToScene(QPointF(card->width() / 2, card->height() / 2)).toPoint();
            QTest::mouseClick(page.window, Qt::LeftButton, Qt::NoModifier, center);
        };
        QVERIFY(page.type(page.item(addressName), "192.0.2.30"));
        QVERIFY(page.reveal(card));
        openCard();
        QVERIFY(card && popup);
        QTRY_VERIFY(popup->property("opened").toBool());
        QCOMPARE(page.item(cardName), card.data());
        QCOMPARE(page.network->fields().value(addressField).toString(), QString("192.0.2.30"));
        QCOMPARE(changed.size(), 0);
        QCOMPARE(resets.size(), 0);

        QTest::keyClick(page.window, Qt::Key_Down);
        QTest::keyClick(page.window, Qt::Key_Return);
        QTRY_COMPARE(page.network->fields().value(direct ? "clientCard" : "netcard").toString(), QString("eth2"));
        QCOMPARE(page.network->fields().value(addressField).toString(), QString("192.0.2.11"));
        QCOMPARE(page.item(cardName), card.data());
        QCOMPARE(changed.size(), 0);
        QCOMPARE(resets.size(), 0);

        // Endpoint edits still notify the channel, but unchanged CA must not reset the point table.
        QVERIFY(page.type(page.item("le_network_device_104_0"), "192.0.2.50"));
        QVERIFY(page.reveal(card));
        openCard();
        QVERIFY(card && popup);
        QTRY_VERIFY(popup->property("opened").toBool());
        QCOMPARE(page.network->channels().first().toMap().value("ip").toString(), QString("192.0.2.50"));
        QCOMPARE(changed.size(), 1);
        QCOMPARE(resets.size(), 0);
        page.network->setField("asdu", 2);
        QTRY_COMPARE(resets.size(), 1);
        QVERIFY2(page.warnings.isEmpty(), page.warnings.isEmpty() ? "" : qPrintable(page.warnings.first().toString()));
    }

    void directAccessPlatformPolicy()
    {
        NetworkInputPage page; QVERIFY(page.open("master_station_point_match"));
        auto *direct = page.item("btn_network_access_direct_new"); QVERIFY(direct);
        QVERIFY(page.network->fields().value("directLinkSupported").toBool()); QVERIFY(direct->isVisible());
        page.network->setField("directLink", true); QVERIFY(page.network->fields().value("directLink").toBool());
    }

    void directPerInterfaceConfigurationBuildsRebuildPlan()
    {
        ProjectFixture f; QVERIFY(f.init()); QVERIFY(f.importScd());
        ChannelConfigStore store; store.setDatabase(f.db); QVERIFY(store.createTables());
        QSqlQuery query(f.db);
        QVERIFY(query.exec("UPDATE project SET point_match_mode='sequence_forwarding'"));
        QVERIFY(query.exec("UPDATE ied SET ip='192.0.2.'||(id+10)"));
        ImportPageState imports;
        NetworkInterfaceInfo first; first.name = "test-a";
        NetworkInterfaceInfo second; second.name = "test-b";
        int attempts = 0;
        NetworkPageState network(&imports, [] { return ManagedNetworkRecoverySnapshot{}; },
            [&](QProcess *, const QString &) { ++attempts; },
            [first, second] { return QVector<NetworkInterfaceInfo>{first, second}; });
        imports.openProject(QUrl::fromLocalFile(f.directory.path())); QTRY_VERIFY(network.ready());
        network.setField("directLink", true);
        const auto devices = network.devices();
        const auto firstId = devices.at(0).toMap().value("id").toString();
        const auto secondId = devices.at(1).toMap().value("id").toString();
        network.setDeviceField(firstId, "ip", "192.0.2.21"); network.setDeviceField(firstId, "directInterface", first.name);
        network.setDeviceField(firstId, "iedCarrier", true);
        network.setDeviceField(secondId, "ip", "198.51.100.21"); network.setDeviceField(secondId, "directInterface", second.name);
        network.startServer();
        QTRY_VERIFY(!network.busy());
        QVERIFY2(network.preview().contains("原有 IPv4 地址和路由将被替换"), qPrintable(network.serverMessage()));
        QCOMPARE(attempts, 0);
        const auto saved = ChannelConfigRepository::read(f.directory.path());
        QVERIFY(saved.error.isEmpty());
        Iec61850ReceiverConfig decoded;
        QVERIFY(Iec61850ReceiverConfigPolicy::decode(saved.server.receiverNetworkJson, &decoded));
        QCOMPARE(decoded.receivers[0].directInterface, first.name);
        QCOMPARE(decoded.receivers[1].directInterface, second.name);
        QVERIFY(decoded.receivers[0].localIp.isEmpty() && decoded.receivers[1].localIp.isEmpty());
        QVERIFY(network.preview().contains("198.51.100.21/32 → 直达 test-b"));
        network.confirmNetwork(false);
    }
    void directCardSelectionSurvivesFailedEstablish()
    {
        NetworkInputPage page;
        NetworkInterfaceInfo first; first.name = "eth1";
        NetworkInterfaceInfo second; second.name = "eth2";
        NetworkInterfaceInfo client; client.name = "eth9"; client.ip = "203.0.113.50"; client.netmask = "255.255.255.0";
        QVector<NetworkInterfaceInfo> interfaces{first, second, client};
        NetworkPageState state(&page.imports, [] { return ManagedNetworkRecoverySnapshot{}; }, {}, [&interfaces] { return interfaces; });
        QVERIFY(page.open("station_remote_check")); QTRY_VERIFY(state.ready());
        auto *root = page.item("bar_network_startup");
        while (root && root->metaObject()->indexOfProperty("network") < 0) root = root->parentItem();
        QVERIFY(root); QVERIFY(root->setProperty("network", QVariant::fromValue(static_cast<QObject *>(&state))));
        const auto restore = qScopeGuard([&] { root->setProperty("network", QVariant::fromValue(static_cast<QObject *>(page.network))); });
        const auto devices = state.devices(); const auto firstId = devices[0].toMap().value("id").toString();
        const auto secondId = devices[1].toMap().value("id").toString();
        state.setField("directLink", true); state.setField("sync", false);
        state.setDeviceField(firstId, "ip104", "192.0.2.21"); state.setDeviceField(firstId, "clientCard", "eth9");
        state.setDeviceField(firstId, "ip", "192.0.2.21"); state.setDeviceField(secondId, "ip", "192.0.2.22");
        auto select = [&](const QString &name, int index) {
            auto *card = page.item(name); QVERIFY(card && card->isVisible());
            QVERIFY(card->setProperty("currentIndex", index)); QVERIFY(QMetaObject::invokeMethod(card, "activated", Q_ARG(int, index)));
        };
        select("cmb_network_device_card_0", 0); select("cmb_network_device_card_1", 1);
        QCOMPARE(state.devices()[0].toMap().value("directInterface").toString(), QString("eth1"));
        QCOMPARE(state.devices()[1].toMap().value("directInterface").toString(), QString("eth2"));
        QVERIFY(!page.item("btn_network_device_advanced61850_0"));
        QVERIFY(!page.item("le_network_device_local_mask_0"));
        QVERIFY(page.item("le_network_device_uplink_ip_0")->isVisible());
        QVERIFY(page.click(page.item("btn_network_device_advanced104_0")));
        QTRY_VERIFY(page.item("le_network_device_uplink_mask_0") && page.item("le_network_device_uplink_mask_0")->isVisible());
        state.setDeviceField(firstId, "ip104", "192.0.2.23");
        QTRY_VERIFY(page.item("le_network_device_uplink_mask_0") && page.item("le_network_device_uplink_mask_0")->isVisible());
        NetworkInterfaceInfo added; added.name = "eth0"; interfaces.prepend(added); state.refreshInterfaces();
        auto *card0 = page.item("cmb_network_device_card_0"); auto *card1 = page.item("cmb_network_device_card_1"); QVERIFY(card0 && card1);
        QTRY_COMPARE(card0->property("currentIndex").toInt(), 1); QTRY_COMPARE(card1->property("currentIndex").toInt(), 2);
        interfaces.removeAt(1); state.refreshInterfaces();
        QTRY_COMPARE(card0->property("currentIndex").toInt(), -1); QCOMPARE(card0->property("displayText").toString(), QString("eth1 · 网卡未找到"));
        QTRY_COMPARE(card1->property("currentIndex").toInt(), 1);
        interfaces = {second, first, client}; state.refreshInterfaces();
        QTRY_COMPARE(card0->property("currentIndex").toInt(), 1); QTRY_COMPARE(card1->property("currentIndex").toInt(), 0);
        interfaces = {first, second, client}; state.refreshInterfaces();
        QTRY_COMPARE(card0->property("currentIndex").toInt(), 0); QTRY_COMPARE(card1->property("currentIndex").toInt(), 1);
        state.setDeviceField(secondId, "ip", "192.0.2.21");
        state.startServer();
        QTRY_VERIFY2(state.serverMessage().contains("重复"), qPrintable(state.serverMessage()));
        QCOMPARE(state.devices()[0].toMap().value("directInterface").toString(), QString("eth1"));
        QCOMPARE(state.devices()[1].toMap().value("directInterface").toString(), QString("eth2"));
        QVERIFY(card0->property("displayText").toString().startsWith(QString("eth1 · ")));
        QVERIFY(card1->property("displayText").toString().startsWith(QString("eth2 · ")));
        QVERIFY2(page.warnings.isEmpty(), page.warnings.isEmpty() ? "" : qPrintable(page.warnings.first().toString()));
    }
    void directAccessAddsSecondReceiverOnce()
    {
        NetworkInputPage page; QVERIFY(page.open("station_remote_check"));
        auto *direct = page.item("btn_network_access_direct_new"); QVERIFY(direct);
        auto *switched = page.item("btn_network_access_switch_new"); QVERIFY(switched);
        QCOMPARE(page.network->devices().size(), 2);
        QVERIFY(page.click(direct)); QTRY_VERIFY(page.network->fields().value("directLink").toBool());
        QCOMPARE(page.network->devices().size(), 2);
        QVERIFY(page.click(page.item("btn_network_add_remote"))); QTRY_COMPARE(page.network->devices().size(), 3);
        auto *added = page.item("le_network_device_a_2"); QVERIFY(added && added->isVisible());
        QVERIFY(added->property("text").toString().isEmpty());
        QVERIFY(page.click(page.item("btn_network_remove_device_2"))); QCOMPARE(page.network->devices().size(), 2);
        QVERIFY(page.click(switched)); QVERIFY(page.click(direct)); QCOMPARE(page.network->devices().size(), 2);
        QVERIFY2(page.warnings.isEmpty(), page.warnings.isEmpty() ? "" : qPrintable(page.warnings.first().toString()));
    }

    void singleNetworkDirectReceivers()
    {
        NetworkInputPage page; QVERIFY(page.open("station_remote_check")); auto *network = page.network;
        const auto devices = network->devices(); const auto firstId = devices[0].toMap().value("id").toString();
        const auto secondId = devices[1].toMap().value("id").toString();
        network->setField("netcard", "eth0"); network->setField("ip", "192.0.2.10"); network->setField("mask", "255.255.255.0");
        network->setDeviceField(firstId, "ip", "192.0.2.21"); network->setDeviceField(firstId, "directInterface", "eth0");
        network->setDeviceField(secondId, "ip", "192.0.2.22"); network->setDeviceField(secondId, "directInterface", "eth1");
        network->setField("sync", true); network->setField("sntpIp", "192.0.2.90"); network->setField("sntpCard", "eth1");
        auto *direct = page.item("btn_network_access_direct_new"); QVERIFY(direct);
        QVERIFY(page.item("cmb_network_shared_card")->isVisible());
        QVERIFY(page.item("le_network_device_sntp_ip")->isVisible());
        QVERIFY(page.click(direct)); QTRY_VERIFY(network->fields().value("directLink").toBool());
        QVERIFY(!page.item("cmb_network_shared_card")->isVisible());
        QVERIFY(page.item("cmb_network_device_card_0")->isVisible()); QVERIFY(page.item("cmb_network_device_card_1")->isVisible());
        QVERIFY(page.item("le_network_device_sntp_ip")->isVisible());
        network->setField("dual", true); QVERIFY(!network->fields().value("dual").toBool());
        network->setField("directLink", false); QVERIFY(network->fields().value("sync").toBool());
        QCOMPARE(network->devices()[1].toMap().value("directInterface").toString(), QString("eth1"));
        network->setField("dual", true); QVERIFY(network->fields().value("dual").toBool());
        network->setField("directLink", true); QVERIFY(!network->fields().value("directLink").toBool());
        network->setField("dual", false); network->setField("directLink", true);
        QCOMPARE(network->devices()[1].toMap().value("directInterface").toString(), QString("eth1"));
        QVERIFY2(page.warnings.isEmpty(), page.warnings.isEmpty() ? "" : qPrintable(page.warnings.first().toString()));
    }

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
        NetworkInputPage page; QVERIFY(page.open(mode)); page.imports.closeProject(); QVERIFY(!page.imports.hasProject());
        const auto snapshot = ChannelConfigRepository::read(page.fixture.directory.path()); QVERIFY(snapshot.error.isEmpty());
        Iec61850ReceiverConfig config; config.switchInterface = "eth0";
        for (int i = 0; i < count; ++i) {
            const auto name = QString("custom receiver %1").arg(i);
            const QString role = i == 1 ? "remote" : "backend";
            const auto ip = QString("192.0.2.%1").arg(30 + i), ipB = QString("198.51.100.%1").arg(30 + i);
            config.receivers.append({name, role, ip, ipB, {}, i != 2, QString("192.0.2.%1").arg(50 + i), "255.255.255.0"});
        }
        auto server = snapshot.server;
        server.netcard = "eth0"; server.localIp = "192.0.2.10"; server.localMask = "255.255.255.0";
        server.receiverNetworkJson = Iec61850ReceiverConfigPolicy::encode(config);
        server.remoteDeviceClientIp = "192.0.2.201"; server.monitoringBackendClientIp = "203.0.113.202";
        ChannelConfigStore store; store.setDatabase(page.fixture.db); QString saveError;
        QVERIFY2(store.saveProtocol61850Config(1, server, &saveError), qPrintable(saveError));
        const auto beforeServer = page.fixture.rows("SELECT * FROM protocol_61850_config");
        const auto beforeClient = page.fixture.rows("SELECT * FROM iec104_config");
        page.imports.openProject(QUrl::fromLocalFile(page.fixture.directory.path()));
        QTRY_VERIFY(page.network->ready() && !page.imports.busy());
        const auto rows = page.network->receivers();
        QCOMPARE(rows.size(), mode == "master_station_point_match" ? 1 : 2);
        for (const auto &value : rows) {
            const auto row = value.toMap(); QVERIFY(row.value("ip").toString().isEmpty());
            QVERIFY(row.value("ipB").toString().isEmpty()); QVERIFY(row.value("directInterface").toString().isEmpty());
        }
        QVERIFY(page.network->fields().value("netcard").toString().isEmpty());
        QCOMPARE(page.fixture.rows("SELECT * FROM protocol_61850_config"), beforeServer);
        QCOMPARE(page.fixture.rows("SELECT * FROM iec104_config"), beforeClient);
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
        QFETCH(QString, backend); QFETCH(int, count); Q_UNUSED(count);
        NetworkInputPage page; QVERIFY(page.open("master_station_point_match"));
        page.imports.closeProject(); QVERIFY(!page.imports.hasProject());
        const auto snapshot = ChannelConfigRepository::read(page.fixture.directory.path()); QVERIFY(snapshot.error.isEmpty());
        auto server = snapshot.server; server.receiverNetworkJson.clear();
        server.remoteDeviceClientIp = "192.0.2.21"; server.monitoringBackendClientIp = backend;
        ChannelConfigStore store; store.setDatabase(page.fixture.db); QString saveError;
        QVERIFY2(store.saveProtocol61850Config(1, server, &saveError), qPrintable(saveError));
        const auto before = page.fixture.rows("SELECT * FROM protocol_61850_config");
        page.imports.openProject(QUrl::fromLocalFile(page.fixture.directory.path()));
        QTRY_VERIFY(page.network->ready() && !page.imports.busy());
        const auto rows = page.network->receivers(); QCOMPARE(rows.size(), 1);
        QCOMPARE(rows[0].toMap().value("role").toString(), QString("remote"));
        QVERIFY(rows[0].toMap().value("ip").toString().isEmpty());
        QCOMPARE(page.fixture.rows("SELECT * FROM protocol_61850_config"), before);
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
    if (arguments.removeAll("--device-interaction") > 0) {
        QmlNetworkDeviceInteractionTest test;
        return QTest::qExec(&test, arguments);
    }
    QmlNetworkInputTest test;
    return QTest::qExec(&test, arguments);
}
#include "qmlnetworkinputtest.moc"
