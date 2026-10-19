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
        QList<QQuickItem*> controls{start, search, clear, filter};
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
                for (int i = 0; i < controls.size(); ++i) {
                    auto* item = controls[i];
                    QVERIFY2(item->isVisible() && item->width() > 0, qPrintable(item->objectName()));
                    QVERIFY2(windowBounds.contains(bounds(item)), qPrintable(item->objectName()));
                    QCOMPARE(item->height(), start->height());
                    for (int j = 0; j < i; ++j)
                        QVERIFY2(!bounds(item).intersects(bounds(controls[j])), qPrintable(item->objectName()));
                }
                if (size.width() == 820)
                    QVERIFY(bounds(search).top() >= bounds(start).bottom());
                const auto capture = qEnvironmentVariable("PMG_QML_MODES_CAPTURE_DIR");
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
