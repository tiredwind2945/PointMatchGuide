#include "pointmatch/common/core/projectmode.h"
#include "pointmatch/masterstationpointmatch/store/masterstationpointmatchstore.h"
#include "pointmatch/masterstationsimulation/store/preacceptancestore.h"
#include "pointmatch/sequenceforwarding/store/sequenceforwardingstore.h"
#include "pointmatch/stationremotecheck/store/backendverificationstore.h"
#include "store/configuration/channelconfigstore.h"
#include "store/configuration/pointmatchconfigstore.h"
#include "store/metadata/projectstore.h"
#include "store/pointdata/iedstore.h"
#include "store/pointdata/mappingstore.h"
#include "store/pointdata/pointtablestore.h"
#include "ui/qml/states/importpagestate.h"
#include "ui/qml/states/workflowstate.h"

#include <QColor>
#include <QClipboard>
#include <QDir>
#include <QJSValue>
#include <QQmlApplicationEngine>
#include <QQmlProperty>
#include <QPointingDevice>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSet>
#include <QSignalSpy>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QUuid>
#include <QWheelEvent>
#include <QtTest>

class DocumentationNavigationTest final : public QObject
{
    Q_OBJECT

    static bool createProject(const QString &directory, const QString &mode)
    {
        const QString connection = QUuid::createUuid().toString();
        bool created = false;
        {
            auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
            db.setDatabaseName(directory + QStringLiteral("/project.db"));
            if (db.open()) {
                ProjectStore projects; projects.setDatabase(db); projects.createTables();
                PointTableStore points; points.setDatabase(db); points.createTables();
                IedStore ieds; ieds.setDatabase(db); ieds.createTables();
                MappingStore mappings; mappings.setDatabase(db); mappings.createTables();
                PointMatchConfigStore config; config.setDatabase(db); config.createTables();
                ChannelConfigStore channels; channels.setDatabase(db); channels.createTables();
                BackendVerificationStore backend; backend.setDatabase(db); backend.createTables();
                MasterStationPointMatchStore master; master.setDatabase(db); master.createTables();
                SequenceForwardingStore sequence; sequence.setDatabase(db); sequence.createTables();
                PreAcceptanceStore preacceptance; preacceptance.setDatabase(db); preacceptance.createTables();
                QSqlQuery query(db);
                query.prepare(QStringLiteral("INSERT INTO project(id,name,point_match_mode) VALUES(1,?,?)"));
                query.addBindValue(QStringLiteral("帮助导航测试站"));
                query.addBindValue(mode);
                created = query.exec();
            }
        }
        QSqlDatabase::removeDatabase(connection);
        return created;
    }

    static QQuickWindow *loadWindow(QQmlApplicationEngine &engine, WorkflowState &workflow, ImportPageState &imports)
    {
        engine.setInitialProperties({{QStringLiteral("workflow"), QVariant::fromValue(&workflow)},
                                     {QStringLiteral("imports"), QVariant::fromValue(&imports)}});
        engine.load(QUrl(QStringLiteral("qrc:/qml/workflowshell.qml")));
        return engine.rootObjects().isEmpty() ? nullptr
            : qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    }

    static QQuickItem *findItem(QQuickItem *item, const QString &name)
    {
        if (item->objectName() == name) return item;
        for (auto *child : item->childItems())
            if (auto *found = findItem(child, name)) return found;
        return nullptr;
    }

    static bool itemIsInsideWindow(QQuickWindow *window, QQuickItem *item)
    {
        if (!item || !item->isVisible() || item->width() <= 0 || item->height() <= 0) return false;
        const QRectF bounds(item->mapToScene(QPointF()), QSizeF(item->width(), item->height()));
        return QRectF(QPointF(), QSizeF(window->size())).contains(bounds);
    }

    static bool clickItem(QQuickWindow *window, QQuickItem *item)
    {
        // Popup items are reparented during polish; wait for their actual hit target.
        QTest::qWait(50);
        if (!QTest::qWaitFor([window, item] { return itemIsInsideWindow(window, item) && item->isEnabled(); }))
            return false;
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                          item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint());
        return true;
    }

    static QQuickWindow *readerWindow(QQuickWindow *window)
    {
        auto *loader = window->findChild<QObject *>(QStringLiteral("loader_documentation"));
        return loader ? qobject_cast<QQuickWindow *>(loader->property("item").value<QObject *>()) : nullptr;
    }

    static QQuickItem *menuItemNamed(QObject *menu, const QString &name)
    {
        for (int index = 0; index < menu->property("count").toInt(); ++index) {
            QQuickItem *item = nullptr;
            if (QMetaObject::invokeMethod(menu, "itemAt", Q_RETURN_ARG(QQuickItem *, item), Q_ARG(int, index))
                && item && item->objectName() == name) return item;
        }
        return nullptr;
    }

    static bool selectionIsInViewport(QQuickItem *body, QQuickItem *viewport)
    {
        QRectF cursor;
        if (!QMetaObject::invokeMethod(body, "positionToRectangle", Q_RETURN_ARG(QRectF, cursor),
                                      Q_ARG(int, body->property("selectionStart").toInt()))) return false;
        const QPointF top = body->mapToItem(viewport, cursor.topLeft());
        return top.y() >= 0 && top.y() + cursor.height() <= viewport->height()
            && top.x() >= 0 && top.x() < viewport->width();
    }

    static QVariantList resultRows(QQuickItem *view)
    {
        const QVariant model = view->property("model");
        return model.metaType() == QMetaType::fromType<QJSValue>()
            ? model.value<QJSValue>().toVariant().toList() : model.toList();
    }

    static int resultIndex(const QVariantList &rows, const QString &topicId, const QString &snippet = QString())
    {
        for (int index = 0; index < rows.size(); ++index) {
            const auto row = rows.at(index).toMap();
            if (row.value(QStringLiteral("topicId")).toString() == topicId
                && row.value(QStringLiteral("snippet")).toString().contains(snippet)) return index;
        }
        return -1;
    }

    static bool capture(QQuickWindow *window, const QString &name)
    {
        const QString directory = qEnvironmentVariable("PMG_QML_HELP_UX_CAPTURE_DIR");
        if (directory.isEmpty()) return true;
        if (!QDir().mkpath(directory)) return false;
        QTest::qWait(100);
        return window->grabWindow().save(directory + QLatin1Char('/') + name + QStringLiteral(".png"));
    }

private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QQuickStyle::setStyle(QStringLiteral("Basic"));
    }

    void pageHelp_data()
    {
        QTest::addColumn<QString>("mode");
        QTest::addColumn<QString>("topic");
        QTest::addColumn<QStringList>("modeSections");
        QTest::newRow("station") << QString::fromLatin1(ProjectMode::kStationRemoteCheck) << QStringLiteral("station")
            << QStringList{QStringLiteral("3. 通道配置与开工核对"), QStringLiteral("4. 自动遥信校核"),
                           QStringLiteral("6. 同表结果与报告")};
        QTest::newRow("mastersimulation") << QString::fromLatin1(ProjectMode::kMasterStationSimulation) << QStringLiteral("mastersimulation")
            << QStringList{QStringLiteral("4. 配置并连接 104 通道"), QStringLiteral("5. 设置参数并开始预验收"),
                           QStringLiteral("11. 查看和导出报告")};
        QTest::newRow("masterpointmatch") << QString::fromLatin1(ProjectMode::kMasterStationPointMatch) << QStringLiteral("masterpointmatch")
            << QStringList{QStringLiteral("4. 建立两侧通信"), QStringLiteral("5. 开始转发"),
                           QStringLiteral("9. 查看报告和历史记录")};
        QTest::newRow("sequence") << QString::fromLatin1(ProjectMode::kSequenceForwarding) << QStringLiteral("sequence")
            << QStringList{QStringLiteral("4. 建立 61850 通信"), QStringLiteral("5. 开始一个手动批次"),
                           QStringLiteral("10. 结束批次与查看报告")};
    }

    void pageHelp()
    {
        QFETCH(QString, mode);
        QFETCH(QString, topic);
        QFETCH(QStringList, modeSections);
        QTemporaryDir directory;
        QVERIFY(createProject(directory.path(), mode));
        WorkflowState workflow;
        ImportPageState imports;
        QQmlApplicationEngine engine;
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        auto *window = loadWindow(engine, workflow, imports);
        QVERIFY(window);
        imports.openProject(QUrl::fromLocalFile(directory.path()));
        QTRY_VERIFY(!imports.busy());
        QVERIFY2(imports.hasProject(), qPrintable(imports.error()));
        QCOMPARE(imports.projectModeId(), mode);
        const QString projectDirectory = imports.projectDirectory();
        // Help routing is independent of the prerequisites that admit a workflow step.
        auto *navigationBinding = window->findChild<QObject *>(QStringLiteral("binding_workflow_navigation"));
        QVERIFY(navigationBinding);
        QVERIFY(navigationBinding->setProperty("when", false));
        QVariantList navigation;
        for (const QVariant &entry : imports.workflowNavigation()) {
            auto step = entry.toMap();
            step.insert(QStringLiteral("available"), true);
            step.insert(QStringLiteral("complete"), false);
            step.insert(QStringLiteral("reason"), QString());
            navigation.append(step);
        }
        QVERIFY(QQmlProperty::write(&workflow, QStringLiteral("navigation"), navigation, &engine));
        auto *help = findItem(window->contentItem(), QStringLiteral("btn_page_help"));
        QVERIFY(help);
        QCOMPARE(help->property("text").toString(), QStringLiteral("本页帮助"));
        const QStringList generalSections{QStringLiteral("3. 数据导入"), QStringLiteral("4. 静态校验、版本比较与映射")};

        for (int page = 0; page < 5; ++page) {
            workflow.setCurrentPage(page);
            QTRY_COMPARE(workflow.currentPage(), page);
            auto *pageHelp = help;
            QVERIFY(pageHelp);
            QCOMPARE(pageHelp->property("text").toString(), QStringLiteral("本页帮助"));
            if (page == 2) {
                window->requestActivate();
                QTRY_VERIFY(window->isActive());
                QTest::keyClick(window, Qt::Key_F1);
            } else {
                QVERIFY(clickItem(window, pageHelp));
            }
            QTRY_VERIFY(readerWindow(window));
            auto *reader = readerWindow(window);
            QTRY_VERIFY(reader->isVisible());
            auto *body = findItem(reader->contentItem(), QStringLiteral("txb_document_body"));
            auto *viewport = findItem(reader->contentItem(), QStringLiteral("flick_document_body"));
            QVERIFY(body && viewport);
            const QString targetTopic = page < 2 ? QStringLiteral("manual") : topic;
            const QString heading = page < 2 ? generalSections.at(page) : modeSections.at(page - 2);
            QTRY_COMPARE(workflow.documentation()->topicId(), targetTopic);
            QTRY_COMPARE(body->property("selectedText").toString(), heading);
            QTRY_VERIFY(selectionIsInViewport(body, viewport));
            QCOMPARE(workflow.currentPage(), page);
            QCOMPARE(imports.projectDirectory(), projectDirectory);
            QCOMPARE(imports.projectModeId(), mode);
            QVERIFY(!imports.busy());

            if (page == 2) {
                QVERIFY(capture(reader, topic + QStringLiteral("-pagehelp")));
                const int selectionStart = body->property("selectionStart").toInt();
                QVERIFY(body->setProperty("cursorPosition", 0));
                QVERIFY(QMetaObject::invokeMethod(body, "deselect"));
                QVERIFY(viewport->setProperty("contentY", 0));
                QVERIFY(reader->close());
                window->requestActivate();
                QTRY_VERIFY(window->isActive());
                QTest::keyClick(window, Qt::Key_F1);
                QTRY_VERIFY(reader->isVisible());
                QTRY_COMPARE(body->property("selectedText").toString(), heading);
                QCOMPARE(body->property("selectionStart").toInt(), selectionStart);
                QTRY_VERIFY(selectionIsInViewport(body, viewport));
            }
            QVERIFY(reader->close());
            QTRY_VERIFY(!reader->isVisible());
        }

        // The Help menu and F1 share the same context target as the footer button.
        auto *menu = window->findChild<QObject *>(QStringLiteral("menu_help"));
        auto *menuButton = findItem(window->contentItem(), QStringLiteral("btn_help"));
        QVERIFY(menu && menuButton);
        auto *pageEntry = menuItemNamed(menu, QStringLiteral("act_page_documentation"));
        QVERIFY(pageEntry);
        QVERIFY(clickItem(window, menuButton));
        QTRY_VERIFY(menu->property("opened").toBool());
        QVERIFY(clickItem(window, pageEntry));
        auto *reader = readerWindow(window);
        QVERIFY(reader);
        QTRY_VERIFY(reader->isVisible());
        auto *body = findItem(reader->contentItem(), QStringLiteral("txb_document_body"));
        QTRY_COMPARE(body->property("selectedText").toString(), modeSections.last());
        QVERIFY(reader->close());
        window->requestActivate();
        QTRY_VERIFY(window->isActive());
        QTest::keyClick(window, Qt::Key_F1);
        QTRY_VERIFY(reader->isVisible());
        QTRY_COMPARE(body->property("selectedText").toString(), modeSections.last());
        QCOMPARE(workflow.currentPage(), 4);
        QCOMPARE(imports.projectDirectory(), projectDirectory);
        QVERIFY(warnings.isEmpty());
    }

    void helpWithoutProject()
    {
        WorkflowState workflow;
        ImportPageState imports;
        QQmlApplicationEngine engine;
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        auto *window = loadWindow(engine, workflow, imports);
        QVERIFY(window);
        window->requestActivate();
        QTRY_VERIFY(window->isActive());
        QTest::keyClick(window, Qt::Key_F1);
        QTRY_VERIFY(readerWindow(window));
        auto *reader = readerWindow(window);
        QTRY_VERIFY(reader->isVisible());
        auto *body = findItem(reader->contentItem(), QStringLiteral("txb_document_body"));
        auto *viewport = findItem(reader->contentItem(), QStringLiteral("flick_document_body"));
        QVERIFY(body && viewport);
        QCOMPARE(workflow.documentation()->topicId(), QStringLiteral("manual"));
        QTRY_COMPARE(body->property("selectedText").toString(), QStringLiteral("1. 启动、账号与工程管理"));
        QTRY_VERIFY(selectionIsInViewport(body, viewport));
        QCOMPARE(reader->transientParent(), nullptr);
        QCOMPARE(reader->modality(), Qt::NonModal);
        QVERIFY(reader->findChild<QObject *>(QStringLiteral("area_window_drag")));
        auto *maximize = findItem(reader->contentItem(), QStringLiteral("btn_window_maximize"));
        auto *minimize = findItem(reader->contentItem(), QStringLiteral("btn_window_minimize"));
        auto *close = findItem(reader->contentItem(), QStringLiteral("btn_window_close"));
        QVERIFY(maximize && minimize && close);
        QVERIFY(QMetaObject::invokeMethod(maximize, "clicked"));
        QTRY_COMPARE(reader->visibility(), QWindow::Maximized);
        QVERIFY(QMetaObject::invokeMethod(maximize, "clicked"));
        QTRY_COMPARE(reader->visibility(), QWindow::Windowed);
        QVERIFY(QMetaObject::invokeMethod(minimize, "clicked"));
        QTRY_COMPARE(reader->visibility(), QWindow::Minimized);
        QVERIFY(QMetaObject::invokeMethod(window, "showDocumentCenter"));
        QTRY_COMPARE(reader->visibility(), QWindow::Windowed);
        QCOMPARE(readerWindow(window), reader);
        QCOMPARE(workflow.documentation()->topicId(), QStringLiteral("manual"));
        QVERIFY(QMetaObject::invokeMethod(close, "clicked"));
        QTRY_VERIFY(!reader->isVisible());
        QVERIFY(QMetaObject::invokeMethod(window, "showDocumentCenter"));
        QTRY_VERIFY(reader->isVisible());
        QVERIFY(!imports.hasProject());
        QCOMPARE(workflow.currentPage(), 0);
        QVERIFY(warnings.isEmpty());
    }

    void wheelScrolling()
    {
        WorkflowState workflow;
        ImportPageState imports;
        QQmlApplicationEngine engine;
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        auto *window = loadWindow(engine, workflow, imports);
        QVERIFY(window);
        window->requestActivate();
        QTRY_VERIFY(window->isActive());
        QTest::keyClick(window, Qt::Key_F1);
        QTRY_VERIFY(readerWindow(window));
        auto *reader = readerWindow(window);
        QTRY_VERIFY(reader->isVisible());
        auto *viewport = findItem(reader->contentItem(), QStringLiteral("flick_document_body"));
        QVERIFY(viewport);
        QTest::qWait(100);

        const auto *touchpad = QTest::createTouchDevice(QInputDevice::DeviceType::TouchPad,
            QInputDevice::Capability::Position | QInputDevice::Capability::PixelScroll);
        ulong timestamp = 1000;
        const auto sendWheel = [&](QPoint angle, QPoint pixel = {}, Qt::ScrollPhase phase = Qt::NoScrollPhase,
                                   Qt::MouseEventSource source = Qt::MouseEventNotSynthesized,
                                   bool inverted = false, bool gutter = false) {
            const QPointF position = viewport->mapToScene(QPointF(
                gutter ? viewport->width() - 14 : viewport->width() / 2, viewport->height() / 2));
            QWheelEvent event(position, reader->mapToGlobal(position.toPoint()), pixel, angle,
                              Qt::NoButton, Qt::NoModifier, phase, inverted, source,
                              source == Qt::MouseEventNotSynthesized ? QPointingDevice::primaryPointingDevice() : touchpad);
            event.setTimestamp(timestamp += 20);
            QCoreApplication::sendEvent(reader, &event);
            QCoreApplication::processEvents();
        };
        const auto contentY = [viewport] { return viewport->property("contentY").toReal(); };
        qreal normalStep = 0;
        for (const QString &topic : {QStringLiteral("manual"), QStringLiteral("station"),
                                     QStringLiteral("mastersimulation"), QStringLiteral("masterpointmatch"),
                                     QStringLiteral("sequence"), QStringLiteral("iec104"),
                                     QStringLiteral("iec61850"), QStringLiteral("faq")}) {
            QVERIFY(workflow.documentation()->openTopic(topic));
            QTest::qWait(100);
            QVERIFY(viewport->setProperty("contentY", 0));
            sendWheel(QPoint(0, -120));
            // A notch should advance several readable lines immediately, even on long articles.
            const qreal step = contentY();
            QVERIFY2(step >= 4 * 16 && step <= 10 * 16,
                     qPrintable(QStringLiteral("%1: first notch moved %2 px").arg(topic).arg(step)));
            QTest::qWait(200);
            QVERIFY(qAbs(contentY() - step) < 1);
            if (topic == QStringLiteral("manual")) normalStep = step;
        }

        QVERIFY(workflow.documentation()->openTopic(QStringLiteral("station")));
        QTest::qWait(100);
        QVERIFY(viewport->setProperty("contentY", 500));
        sendWheel(QPoint(0, -60));
        QVERIFY(qAbs(contentY() - 500 - normalStep / 2) < 1);
        const qreal beforeBurst = contentY();
        for (int index = 0; index < 6; ++index) sendWheel(QPoint(0, -120));
        QVERIFY(qAbs(contentY() - beforeBurst - 6 * normalStep) < 1);
        sendWheel(QPoint(0, 120));
        QVERIFY(qAbs(contentY() - beforeBurst - 5 * normalStep) < 1);
        QTest::qWait(200);
        QVERIFY(qAbs(contentY() - beforeBurst - 5 * normalStep) < 1);

        // The text margins and platform natural-scroll flag use the same event direction.
        const qreal beforeGutter = contentY();
        sendWheel(QPoint(0, -120), {}, Qt::NoScrollPhase, Qt::MouseEventNotSynthesized, true, true);
        QVERIFY(qAbs(contentY() - beforeGutter - normalStep) < 1);
        sendWheel(QPoint(120, 0));
        QCOMPARE(contentY(), beforeGutter + normalStep);

        sendWheel(QPoint(0, -120000));
        QTRY_COMPARE(contentY(), viewport->property("contentHeight").toReal() - viewport->height());
        sendWheel(QPoint(0, -120));
        QCOMPARE(contentY(), viewport->property("contentHeight").toReal() - viewport->height());
        sendWheel(QPoint(0, 120000));
        QCOMPARE(contentY(), 0.0);
        sendWheel(QPoint(0, 120));
        QCOMPARE(contentY(), 0.0);

        for (int fontSize : {14, 22}) {
            QVERIFY(reader->setProperty("readingFontSize", fontSize));
            QTest::qWait(100);
            QVERIFY(viewport->setProperty("contentY", 0));
            sendWheel(QPoint(0, -120));
            QVERIFY(qAbs(contentY() / normalStep - fontSize / 16.0) < 0.02);
        }

        // Touchpad pixel deltas must stay fine-grained instead of becoming wheel notches.
        QVERIFY(viewport->setProperty("contentY", 500));
        sendWheel({}, {}, Qt::ScrollBegin, Qt::MouseEventSynthesizedBySystem);
        // Native Flickable waits for a drag threshold before moving trackpad content.
        for (int index = 0; index < 4; ++index)
            sendWheel(QPoint(0, -120), QPoint(0, -12), Qt::ScrollUpdate, Qt::MouseEventSynthesizedBySystem);
        sendWheel({}, {}, Qt::ScrollEnd, Qt::MouseEventSynthesizedBySystem);
        QTRY_VERIFY(contentY() > 500 && contentY() <= 548);

        // The wheel-only area must allow actual mouse selection and copying through it.
        auto *body = findItem(reader->contentItem(), QStringLiteral("txb_document_body"));
        auto *copy = findItem(reader->contentItem(), QStringLiteral("btn_document_copy"));
        QVERIFY(body && copy);
        QVERIFY(body->setProperty("cursorPosition", 0));
        QVERIFY(QMetaObject::invokeMethod(body, "deselect"));
        QVERIFY(viewport->setProperty("contentY", 0));
        QRectF start, end;
        QVERIFY(QMetaObject::invokeMethod(body, "positionToRectangle", Q_RETURN_ARG(QRectF, start), Q_ARG(int, 2)));
        QVERIFY(QMetaObject::invokeMethod(body, "positionToRectangle", Q_RETURN_ARG(QRectF, end), Q_ARG(int, 8)));
        reader->requestActivate();
        QTRY_VERIFY(reader->isActive());
        QTest::mousePress(reader, Qt::LeftButton, Qt::NoModifier, body->mapToScene(start.center()).toPoint());
        QTest::mouseMove(reader, body->mapToScene(end.center()).toPoint(), 50);
        QTest::mouseRelease(reader, Qt::LeftButton, Qt::NoModifier, body->mapToScene(end.center()).toPoint());
        QTRY_VERIFY(!body->property("selectedText").toString().isEmpty());
        const QString selection = body->property("selectedText").toString();
        QVERIFY(clickItem(reader, copy));
        QCOMPARE(QGuiApplication::clipboard()->text(), selection);
        QVERIFY(warnings.isEmpty());
    }

    void globalSearch()
    {
        WorkflowState workflow;
        ImportPageState imports;
        QTemporaryDir directory;
        QVERIFY(createProject(directory.path(), QString::fromLatin1(ProjectMode::kStationRemoteCheck)));
        QQmlApplicationEngine engine;
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        auto *window = loadWindow(engine, workflow, imports);
        QVERIFY(window);
        imports.openProject(QUrl::fromLocalFile(directory.path()));
        QTRY_VERIFY(!imports.busy());
        QVERIFY(imports.hasProject());
        auto *help = findItem(window->contentItem(), QStringLiteral("btn_page_help"));
        QVERIFY(help && clickItem(window, help));
        QTRY_VERIFY(readerWindow(window));
        auto *reader = readerWindow(window);
        QTRY_VERIFY(reader->isVisible());
        auto *body = findItem(reader->contentItem(), QStringLiteral("txb_document_body"));
        auto *viewport = findItem(reader->contentItem(), QStringLiteral("flick_document_body"));
        auto *searchButton = findItem(reader->contentItem(), QStringLiteral("btn_document_global_search"));
        auto *dialog = reader->findChild<QObject *>(QStringLiteral("dlg_document_global_search"));
        QVERIFY(body && viewport && searchButton && dialog);
        QVERIFY(workflow.documentation()->openTopic(QStringLiteral("station")));
        QVERIFY(clickItem(reader, searchButton));
        QTRY_VERIFY(dialog->property("opened").toBool());
        auto *field = findItem(reader->contentItem(), QStringLiteral("le_document_global_search"));
        auto *submit = findItem(reader->contentItem(), QStringLiteral("btn_document_global_search_submit"));
        auto *results = findItem(reader->contentItem(), QStringLiteral("lsv_document_search_results"));
        auto *status = findItem(reader->contentItem(), QStringLiteral("lbl_document_global_search_status"));
        QVERIFY(field && submit && results && status);

        for (const QString &query : {QString(), QStringLiteral("   "), QStringLiteral("NO_SUCH_HELP_TEXT_314159")}) {
            QVERIFY(field->setProperty("text", query));
            QVERIFY(clickItem(reader, submit));
            QTRY_COMPARE(results->property("count").toInt(), 0);
            QTRY_VERIFY(!status->property("text").toString().isEmpty());
            QCOMPARE(workflow.documentation()->topicId(), QStringLiteral("station"));
        }
        QVERIFY(field->setProperty("text", QStringLiteral("信息对象地址")));
        QVERIFY(clickItem(reader, submit));
        QTRY_VERIFY(results->property("count").toInt() > 0);
        const QVariantList chineseRows = resultRows(results);
        QCOMPARE(chineseRows.size(), results->property("count").toInt());
        const int tableIndex = resultIndex(chineseRows, QStringLiteral("iec104"), QStringLiteral("信息对象地址"));
        QVERIFY(tableIndex >= 0);
        const auto tableResult = chineseRows.at(tableIndex).toMap();
        QVERIFY(!tableResult.value(QStringLiteral("topicTitle")).toString().isEmpty());
        QCOMPARE(tableResult.value(QStringLiteral("section")).toString(), QStringLiteral("1. 通道配置与地址"));
        QVERIFY(QMetaObject::invokeMethod(results, "positionViewAtIndex", Q_ARG(int, tableIndex), Q_ARG(int, 0)));
        QTRY_VERIFY(findItem(reader->contentItem(), QStringLiteral("btn_document_search_result_") + QString::number(tableIndex)));
        auto *tableEntry = findItem(reader->contentItem(), QStringLiteral("btn_document_search_result_") + QString::number(tableIndex));
        QVERIFY(capture(reader, QStringLiteral("search-chinese")));
        QVERIFY(clickItem(reader, tableEntry));
        QTRY_VERIFY(!dialog->property("opened").toBool());
        QTRY_COMPARE(workflow.documentation()->topicId(), QStringLiteral("iec104"));
        QTRY_COMPARE(body->property("selectedText").toString(), QStringLiteral("信息对象地址"));
        QCOMPARE(body->property("selectionStart").toInt(), tableResult.value(QStringLiteral("position")).toInt());
        QTRY_VERIFY(selectionIsInViewport(body, viewport));
        QVERIFY(capture(reader, QStringLiteral("search-table-target")));

        QVERIFY(clickItem(reader, searchButton));
        QTRY_VERIFY(dialog->property("opened").toBool());
        QVERIFY(field->setProperty("text", QStringLiteral("mms")));
        QVERIFY(clickItem(reader, submit));
        QTRY_VERIFY(results->property("count").toInt() > 0);
        const QVariantList englishRows = resultRows(results);
        QSet<QString> foundTopics;
        for (const auto &row : englishRows)
            foundTopics.insert(row.toMap().value(QStringLiteral("topicId")).toString());
        QVERIFY(foundTopics.size() > 1);
        const int protocolIndex = resultIndex(englishRows, QStringLiteral("iec61850"));
        QVERIFY(protocolIndex >= 0);
        const auto protocolResult = englishRows.at(protocolIndex).toMap();

        const int originalTheme = workflow.theme();
        const auto restoreTheme = qScopeGuard([&] { workflow.setTheme(originalTheme); });
        reader->resize(760, 520);
        for (int theme : {0, 1, 2}) {
            workflow.setTheme(theme);
            QTRY_COMPARE(body->property("color").value<QColor>(), window->property("ink").value<QColor>());
            QTRY_VERIFY(itemIsInsideWindow(reader, field));
            QTRY_VERIFY(itemIsInsideWindow(reader, submit));
            QTRY_VERIFY(itemIsInsideWindow(reader, results));
            QVERIFY(capture(reader, QStringLiteral("search-narrow-theme%1").arg(theme)));
        }
        QVERIFY(QMetaObject::invokeMethod(results, "positionViewAtIndex", Q_ARG(int, protocolIndex), Q_ARG(int, 0)));
        QTRY_VERIFY(findItem(reader->contentItem(), QStringLiteral("btn_document_search_result_") + QString::number(protocolIndex)));
        auto *protocolEntry = findItem(reader->contentItem(), QStringLiteral("btn_document_search_result_") + QString::number(protocolIndex));
        QVERIFY(clickItem(reader, protocolEntry));
        QTRY_VERIFY(!dialog->property("opened").toBool());
        QTRY_COMPARE(workflow.documentation()->topicId(), QStringLiteral("iec61850"));
        QTRY_COMPARE(body->property("selectedText").toString().toUpper(), QStringLiteral("MMS"));
        QCOMPARE(body->property("selectionStart").toInt(), protocolResult.value(QStringLiteral("position")).toInt());
        QTRY_VERIFY(selectionIsInViewport(body, viewport));

        // Ctrl+F continues to search the article rather than opening the global dialog.
        reader->requestActivate();
        QTRY_VERIFY(reader->isActive());
        QTest::keyClick(reader, Qt::Key_F, Qt::ControlModifier);
        auto *localField = findItem(reader->contentItem(), QStringLiteral("le_document_find"));
        QVERIFY(localField);
        QTRY_VERIFY(localField->hasActiveFocus());
        QVERIFY(!dialog->property("opened").toBool());
        QVERIFY(localField->setProperty("text", QStringLiteral("RCB")));
        QTest::keyClick(reader, Qt::Key_Return);
        QTRY_COMPARE(body->property("selectedText").toString().toUpper(), QStringLiteral("RCB"));

        // Context help must reveal its article even if the reader was left in search.
        QVERIFY(clickItem(reader, searchButton));
        QTRY_VERIFY(dialog->property("opened").toBool());
        QVERIFY(reader->close());
        QTRY_VERIFY(!reader->isVisible());
        QVERIFY(clickItem(window, help));
        QTRY_VERIFY(reader->isVisible());
        QTRY_VERIFY(!dialog->property("opened").toBool());
        QTRY_COMPARE(workflow.documentation()->topicId(), QStringLiteral("manual"));
        QTRY_COMPARE(body->property("selectedText").toString(), QStringLiteral("3. 数据导入"));
        QTRY_VERIFY(selectionIsInViewport(body, viewport));

        QVERIFY(clickItem(reader, searchButton));
        QTRY_VERIFY(dialog->property("opened").toBool());
        window->requestActivate();
        QTRY_VERIFY(window->isActive());
        QVERIFY(clickItem(window, help));
        QTRY_VERIFY(!dialog->property("opened").toBool());
        QTRY_COMPARE(body->property("selectedText").toString(), QStringLiteral("3. 数据导入"));
        QTRY_VERIFY(selectionIsInViewport(body, viewport));
        QCOMPARE(workflow.currentPage(), 0);
        QCOMPARE(imports.projectDirectory(), directory.path());
        QVERIFY(warnings.isEmpty());
    }
};

QTEST_MAIN(DocumentationNavigationTest)
#include "documentationnavigationtest.moc"
