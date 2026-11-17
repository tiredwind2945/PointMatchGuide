#include "test/projectdata/qmlimportfixture.h"
#include "ui/qml/states/importpagestate.h"
#include "ui/qml/states/workflowstate.h"
#include "pointmatch/masterstationpointmatch/store/masterstationpointmatchstore.h"
#include "pointmatch/masterstationsimulation/store/preacceptancestore.h"
#include "pointmatch/sequenceforwarding/store/sequenceforwardingstore.h"
#include "pointmatch/stationremotecheck/store/backendverificationstore.h"
#include "store/configuration/channelconfigstore.h"
#include "store/configuration/pointmatchconfigstore.h"
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QQuickStyle>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QWheelEvent>

class QmlWorkbenchLayoutTest final : public QObject
{
    Q_OBJECT
    static QQuickItem* findVisualItem(QQuickItem* root, const QString& name)
    {
        if (!root->isVisible())
            return nullptr;
        if (root->objectName() == name)
            return root;
        for (auto* child : root->childItems())
            if (auto* item = findVisualItem(child, name))
                return item;
        return nullptr;
    }
    static bool configure(ProjectFixture& f, const QString& mode)
    {
        if (!f.init())
        {
            qWarning() << "fixture init failed";
            return false;
        }
        if (!f.importScd())
        {
            qWarning() << "fixture SCD failed";
            return false;
        }
        ChannelConfigStore channels;
        channels.setDatabase(f.db);
        channels.createTables();
        PointMatchConfigStore config;
        config.setDatabase(f.db);
        config.createTables();
        BackendVerificationStore backend;
        backend.setDatabase(f.db);
        backend.createTables();
        MasterStationPointMatchStore master;
        master.setDatabase(f.db);
        master.createTables();
        SequenceForwardingStore sequence;
        sequence.setDatabase(f.db);
        sequence.createTables();
        if (mode == "master_station_simulation")
        {
            PreAcceptanceStore acceptance;
            acceptance.setDatabase(f.db);
            if (!acceptance.createTables())
                return false;
        }
        QSqlQuery query(f.db);
        query.prepare("UPDATE project SET point_match_mode=?");
        query.addBindValue(mode);
        if (!query.exec())
            return false;
        IedStore ieds;
        ieds.setDatabase(f.db);
        const auto scd = ieds.loadAllScdPoints();
        if (scd.size() < 2)
        {
            qWarning() << "scd count" << scd.size();
            return false;
        }
        PointTableStore points;
        points.setDatabase(f.db);
        MappingStore maps;
        maps.setDatabase(f.db);
        for (int n = 0; n < 2; ++n)
        {
            const int type = n + 1;
            auto p = scd[n];
            query.prepare("UPDATE scd_point SET point_type=? WHERE id=?");
            query.addBindValue(type);
            query.addBindValue(p.id);
            if (!query.exec())
                return false;
            const int id = points.saveRcdPoint(
                1, 1, 7 + n, type, "RCD" + QString::number(type), "", "", p.reference, 0, true, "");
            const int m = points.saveMasterPoint(
                1, 101 + n, "主站" + QString::number(type), "", type, 500 + n, 1, type == 2 ? 2 : 1);
            if (id <= 0 || m <= 0 || maps.savePointMapping(1, p.id, id, m, 0, 1, "AUTO") <= 0)
            {
                qWarning() << "save fixture" << id << m << f.db.lastError();
                return false;
            }
        }
        ProjectStore files; files.setDatabase(f.db);
        if (files.saveProjectFile(2, "1", "points.rcd", f.rcd()) <= 0
            || files.saveProjectFile(4, "1", "master.xlsx", f.master()) <= 0) return false;
        return true;
    }
private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QQuickStyle::setStyle("Basic");
    }
    void stationTableScrollsVertically_data()
    {
        QTest::addColumn<QString>("input");
        QTest::newRow("table-wheel") << QString("table");
        QTest::newRow("frozen-wheel") << QString("frozen");
        QTest::newRow("scrollbar-drag") << QString("bar");
    }
    void stationTableScrollsVertically()
    {
        QFETCH(QString, input);
        ProjectFixture fixture;
        QVERIFY(configure(fixture, "station_remote_check"));
        PointTableStore points; points.setDatabase(fixture.db);
        for (int n=0; n<80; ++n)
            QVERIFY(points.saveMasterPoint(1, 200+n, QString("滚动测试%1").arg(n), "", 1, 1000+n, 1, 1)>0);
        ImportPageState imports; WorkflowState workflow;
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        QTRY_VERIFY(workflow.canEnter(3) || imports.workflowNavigation()[3].toMap().value("available").toBool());
        QQmlApplicationEngine engine;
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.setInitialProperties({{"imports",QVariant::fromValue(&imports)}, {"workflow",QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window=qobject_cast<QQuickWindow*>(engine.rootObjects().first()); QVERIFY(window);
        window->resize(820,600); workflow.setCurrentPage(3);
        QTRY_VERIFY(findVisualItem(window->contentItem(),"tbv_simulation_points"));
        auto *panel=findVisualItem(window->contentItem(),"tbv_simulation_points");
        auto *table=findVisualItem(panel,"tbv_mode_points");
        QVERIFY(table);
        QTRY_COMPARE(table->property("rows").toInt(),81);
        QTest::qWait(100);
        auto *frozen=panel->findChild<QQuickItem*>("tbv_mode_frozen_points");
        auto *bar=panel->findChild<QQuickItem*>("scb_mode_points_vertical");
        QVERIFY(table && frozen && bar);
        QTRY_VERIFY(table->property("contentHeight").toReal()>table->height()*4);
        QTRY_VERIFY(bar->isVisible());
        QTest::qWait(100);
        qInfo()<<"station scroll geometry"<<input<<"panel"<<panel->size()<<"table"<<table->size()
            <<"extent"<<table->property("contentHeight")<<"bar"<<bar->size()<<bar->mapToScene(QPointF());
        if (input=="bar") {
            auto *thumb=qobject_cast<QQuickItem*>(bar->property("contentItem").value<QObject*>()); QVERIFY(thumb);
            const QPoint start=thumb->mapToScene(QPointF(thumb->width()/2,thumb->height()/2)).toPoint();
            const QPoint end=start+QPoint(0,80);
            QTest::mousePress(window,Qt::LeftButton,Qt::NoModifier,start);
            QTest::qWait(30);const bool pressed=bar->property("pressed").toBool();
            QTest::mouseMove(window,start+QPoint(0,40),30);QTest::mouseMove(window,end,30);
            QTest::mouseRelease(window,Qt::LeftButton,Qt::NoModifier,end);
            QVERIFY2(pressed,"The table scrollbar must receive the initial mouse press");
        } else {
            auto *target=input=="frozen"?frozen:table;
            const QPointF pos=target->mapToScene(QPointF(target->width()/2,80));
            QWheelEvent wheel(pos,window->mapToGlobal(pos.toPoint()),{},QPoint(0,-360),Qt::NoButton,Qt::NoModifier,Qt::NoScrollPhase,false);
            wheel.setTimestamp(1000);
            QCoreApplication::sendEvent(window,&wheel);
        }
        QTRY_VERIFY(table->property("contentY").toReal()>20);
        QTRY_COMPARE(frozen->property("contentY").toReal(),table->property("contentY").toReal());
        QTRY_VERIFY(!table->property("moving").toBool() && !frozen->property("moving").toBool());
        const auto saved=table->property("contentY").toReal();
        auto *upTarget=input=="frozen"?frozen:table;
        const QPointF pos=upTarget->mapToScene(QPointF(upTarget->width()/2,80));
        QWheelEvent wheel(pos,window->mapToGlobal(pos.toPoint()),{},QPoint(0,120),Qt::NoButton,Qt::NoModifier,Qt::NoScrollPhase,false);
        wheel.setTimestamp(2000);
        QCoreApplication::sendEvent(window,&wheel);
        QTRY_VERIFY(table->property("contentY").toReal()<saved);
        QTRY_VERIFY(!table->property("moving").toBool() && !frozen->property("moving").toBool());
        QTRY_COMPARE(frozen->property("contentY").toReal(),table->property("contentY").toReal());
        if(input=="table"){
            auto *automatic=imports.simulation()->property("automatic").value<QObject*>(); QVERIFY(automatic);
            QVERIFY(QMetaObject::invokeMethod(automatic,"clear"));
            QTRY_COMPARE(table->property("rows").toInt(),81);
            QTRY_VERIFY(table->property("contentHeight").toReal()>table->height()*4);
            QVERIFY(QMetaObject::invokeMethod(automatic,"filter",Q_ARG(QString,QString("不存在的信号")),Q_ARG(bool,false)));
            QTRY_COMPARE(table->property("rows").toInt(),0);QTRY_VERIFY(!bar->isVisible());
            QVERIFY(QMetaObject::invokeMethod(automatic,"filter",Q_ARG(QString,QString()),Q_ARG(bool,false)));
            QTRY_COMPARE(table->property("rows").toInt(),81);QTRY_VERIFY(bar->isVisible());
            QWheelEvent restored(pos,window->mapToGlobal(pos.toPoint()),{},QPoint(0,-360),Qt::NoButton,Qt::NoModifier,Qt::NoScrollPhase,false);
            restored.setTimestamp(3000);
            const auto before=table->property("contentY").toReal();
            QCoreApplication::sendEvent(window,&restored);
            QTRY_VERIFY(table->property("contentY").toReal()>before+20);
        }
        QCOMPARE(warnings.size(),0);
    }
    void workbenchToolbarLayout_data()
    {
        QTest::addColumn<QString>("mode");
        for (const QString& mode : {QString("station_remote_check"), QString("master_station_simulation"),
                 QString("master_station_point_match"), QString("sequence_forwarding")})
            QTest::newRow(qPrintable(mode)) << mode;
    }
    void workbenchToolbarLayout()
    {
        QFETCH(QString, mode);
        ProjectFixture fixture;
        QVERIFY(configure(fixture, mode));
        ImportPageState imports;
        WorkflowState workflow;
        const int originalTheme = workflow.theme();
        const auto restoreTheme = qScopeGuard([&] { workflow.setTheme(originalTheme); });
        imports.openProject(QUrl::fromLocalFile(fixture.directory.path()));
        QTRY_VERIFY(imports.hasProject() && !imports.pointMatchBusy());
        QQmlApplicationEngine engine;
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.setInitialProperties({{"imports", QVariant::fromValue(&imports)},
            {"workflow", QVariant::fromValue(&workflow)}});
        engine.load(QUrl("qrc:/qml/workflowshell.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window);
        QTRY_VERIFY(workflow.canEnter(3));
        workflow.setCurrentPage(3);
        const bool station = mode == "station_remote_check";
        const bool acceptance = mode == "master_station_simulation";
        const bool sequence = mode == "sequence_forwarding";
        const QString prefix = station ? "simulation" : acceptance ? "preacceptance" : sequence ? "sequence" : "master_station";
        const QString toolbarName = station ? "grp_simulation_toolbar" : acceptance ? "bar_preacceptance_controls"
            : sequence ? "bar_sequence_filters" : "grp_master_station_toolbar";
        const QString startName = sequence ? "btn_sequence_manual_start" : "btn_" + prefix + "_start";
        QTRY_VERIFY(findVisualItem(window->contentItem(), toolbarName));
        auto* toolbar = findVisualItem(window->contentItem(), toolbarName);
        auto* start = findVisualItem(toolbar, startName);
        auto* search = findVisualItem(toolbar, "le_" + prefix + "_search");
        auto* clear = findVisualItem(toolbar, "btn_" + prefix + (sequence ? "_cleardisplay" : "_clear"));
        auto* filter = findVisualItem(toolbar, "btn_" + prefix + "_filter");
        QVERIFY(start && search && clear && filter);
        const QString finishName = station ? "btn_simulation_stop" : acceptance ? "btn_preacceptance_finish"
            : sequence ? "btn_sequence_manual_finish" : "btn_master_station_stop";
        auto* finish = findVisualItem(toolbar, finishName);
        QVERIFY(finish);
        const QString groupName = station ? "grp_simulation_execution" : acceptance ? "grp_preacceptance_execution"
            : sequence ? "bar_sequence_actions" : "grp_master_station_execution";
        auto* executionGroup = findVisualItem(toolbar, groupName); QVERIFY(executionGroup);
        auto* follow = (!station && !acceptance && !sequence) ? findVisualItem(toolbar, "chk_master_station_follow") : nullptr;
        if (!station && !acceptance && !sequence) QVERIFY(follow);
        auto* stationFollow = station ? findVisualItem(toolbar, "chk_simulation_follow") : nullptr;
        if (station) {
            QVERIFY(stationFollow);
            QCOMPARE(stationFollow->property("text").toString(), QString("跟随接收"));
        }
        QList<QQuickItem*> controls{start, finish, search, clear, filter};
        if (station || (!acceptance && !sequence)) {
            auto* pause = findVisualItem(toolbar, "btn_" + prefix + "_pause");
            QVERIFY(pause);
            controls.append(pause);
        }
        if (!station) {
            auto* type = findVisualItem(toolbar, "tab_" + prefix + "_type");
            QVERIFY(type);
            controls.append(type);
        }
        if (acceptance) {
            for (const QString& name : {QString("btn_preacceptance_settings"), QString("cmb_preacceptance_bay"),
                     QString("btn_preacceptance_bays")}) {
                auto* item = findVisualItem(toolbar, name);
                QVERIFY(item);
                controls.append(item);
            }
        }
        const auto bounds = [](QQuickItem* item) { return QRectF(item->mapToScene(QPointF()), item->size()); };
        for (int theme : {0, 1, 2}) {
            workflow.setTheme(theme);
            for (const QSize size : {QSize(1440, 900), QSize(820, 600)}) {
                window->resize(size);
                QTest::qWait(100);
                const QRectF windowBounds(QPointF(), QSizeF(window->size()));
                QVERIFY(windowBounds.contains(bounds(toolbar)));
                const bool stacked = toolbar->property("stacked").toBool();
                QVERIFY(bounds(executionGroup).contains(bounds(start)));
                QVERIFY(bounds(executionGroup).contains(bounds(finish)));
                QCOMPARE(executionGroup->height(), 48.0);
                if (follow) {
                    auto* type = findVisualItem(toolbar, "tab_master_station_type"); QVERIFY(type);
                    QVERIFY(bounds(executionGroup).left() - bounds(follow).right() >= 8);
                    QVERIFY(bounds(follow).left() - bounds(type).right() >= 8);
                }
                if (stationFollow) {
                    auto* settings = findVisualItem(toolbar, "btn_simulation_settings"); QVERIFY(settings);
                    QVERIFY(stationFollow->isVisible());
                    QVERIFY(bounds(toolbar).contains(bounds(stationFollow)));
                    QVERIFY(bounds(stationFollow).left() >= bounds(executionGroup).right());
                    QVERIFY(bounds(stationFollow).right() <= bounds(settings).left());
                    QVERIFY(qAbs(bounds(stationFollow).center().y() - bounds(executionGroup).center().y()) <= 1);
                }
                for (int i = 0; i < controls.size(); ++i) {
                    auto* item = controls[i];
                    QVERIFY2(item->isVisible() && item->width() > 0, qPrintable(item->objectName()));
                    QVERIFY2(windowBounds.contains(bounds(item)), qPrintable(item->objectName()));
                    QVERIFY2(bounds(toolbar).contains(bounds(item)), qPrintable(item->objectName()));
                    QCOMPARE(item->height(), 36.0);
                    for (int j = 0; j < i; ++j)
                        QVERIFY2(!bounds(item).intersects(bounds(controls[j])), qPrintable(item->objectName()));
                }
                if (stacked) QVERIFY(bounds(search).top() > bounds(start).bottom());
                else QCOMPARE(bounds(search).center().y(), bounds(start).center().y());
                QVERIFY(search->width() <= 240);
                if (size.width() == 820)
                    QVERIFY(search->width() < 360);
                QVERIFY(filter->setProperty("exceptionsOnly",true));QTest::qWait(50);
                QCOMPARE(filter->property("text").toString(),QString("筛选·异常"));
                const QString finishText = finish->property("text").toString();
                if (acceptance || (!station && !sequence)) {
                    QVERIFY(finish->setProperty("text", QString("重试保存")));
                    QTest::qWait(50);
                }
                QVERIFY(windowBounds.contains(bounds(toolbar)));
                for (auto* item : controls) {
                    QVERIFY2(windowBounds.contains(bounds(item)), qPrintable(item->objectName()));
                    QVERIFY2(bounds(toolbar).contains(bounds(item)), qPrintable(item->objectName()));
                    if (item->objectName().startsWith("btn_")) {
                        auto* content = item->property("contentItem").value<QQuickItem*>();
                        QVERIFY(content);
                        QVERIFY2(content->implicitWidth() <= content->width() + 1, qPrintable(item->objectName()));
                    }
                }
                QVERIFY(!bounds(clear).intersects(bounds(filter)) && !bounds(search).intersects(bounds(clear)));
                if (stacked) QVERIFY(bounds(search).top() > bounds(start).bottom());
                else QCOMPARE(bounds(search).center().y(), bounds(start).center().y());
                QVERIFY(finish->setProperty("text", finishText));
                QVERIFY(filter->setProperty("exceptionsOnly",false));QTest::qWait(50);
                const auto capture = qEnvironmentVariable("PMG_QML_MODES_CAPTURE_DIR");
                if(station && theme==0){
                    QTest::mouseMove(window, bounds(clear).center().toPoint());
                    auto *clearTip=window->findChild<QObject*>("tip_"+clear->objectName());QVERIFY(clearTip);
                    QTRY_VERIFY(clearTip->property("visible").toBool());
                    auto *tipText=clearTip->property("contentItem").value<QQuickItem*>();QVERIFY(tipText);
                    auto *popup=tipText->parentItem();QVERIFY(popup);
                    const auto tooltipBounds=bounds(popup);
                    QVERIFY(tooltipBounds.left()<=bounds(clear).center().x());
                    QVERIFY(tooltipBounds.right()>=bounds(clear).center().x());
                    QVERIFY(tooltipBounds.top()>=bounds(clear).bottom());
                    QVERIFY(tooltipBounds.top()<bounds(clear).bottom()+clear->height());
                    QVERIFY(windowBounds.contains(tooltipBounds));
                    if(!capture.isEmpty())QVERIFY(window->grabWindow().save(QDir(capture).filePath(QString("clear-tooltip-%1.png").arg(size.width()))));
                    QTest::mouseMove(window,QPoint(1,1));QTRY_VERIFY(!clearTip->property("visible").toBool());
                }
                if (!capture.isEmpty())
                    QVERIFY(window->grabWindow().save(QDir(capture).filePath(
                        QString("uniform-%1-%2-%3.png").arg(mode).arg(theme).arg(size.width()))));
            }
        }
        QVERIFY(!start->property("toolTipText").toString().isEmpty());
        QVERIFY(start->setProperty("enabled", false));
        QTest::mouseMove(window, start->mapToScene(QPointF(start->width() / 2, start->height() / 2)).toPoint());
        auto* tip = window->findChild<QObject*>("tip_" + startName);
        QVERIFY(tip);
        QTRY_VERIFY(tip->property("visible").toBool());
        QCOMPARE(tip->property("text").toString(), start->property("toolTipText").toString());
        QCOMPARE(warnings.size(), 0);
    }
};
QTEST_MAIN(QmlWorkbenchLayoutTest)
#include "qmlworkbenchlayouttest.moc"
