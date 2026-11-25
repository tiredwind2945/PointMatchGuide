#include <QStandardPaths>
#include <QAbstractTableModel>
#include "ui/qml/states/workflowstate.h"
#include "ui/qml/states/filecontentstate.h"
#include "ui/qml/states/filetransferstate.h"
#include "ui/qml/states/reportpagestate.h"
#include "pointmatch/common/core/projectmode.h"
#include "ui/widgets/quickwindowchrome.h"
#include "ui/qml/states/importpagestate.h"
#include "store/metadata/projectstore.h"
#include "store/pointdata/pointtablestore.h"
#include "store/pointdata/iedstore.h"
#include "store/pointdata/mappingstore.h"
#include "ui/context/workflowprerequisites.h"
#include "pointmatch/stationremotecheck/store/backendverificationstore.h"
#include "pointmatch/stationremotecheck/store/backendverificationrepository.h"
#include "pointmatch/stationremotecheck/store/stationautorepository.h"
#include "pointmatch/stationremotecheck/store/stationremotecheckrepository.h"
#include "pointmatch/stationremotecheck/store/yxbatchstore.h"
#include <QJsonArray>
#include <QJsonObject>
#include "store/configuration/pointmatchconfigstore.h"
#include "store/configuration/channelconfigstore.h"
#include <QLockFile>
#include <QSqlQuery>
#include <QSqlError>
#include <QAbstractTableModel>
#include <QTemporaryDir>
#include <QUuid>
#include <QQmlApplicationEngine>
#include <QQmlProperty>
#include <QQuickStyle>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QScopeGuard>
#include <QRegularExpression>
#include <QtTest>
#include <cstdio>
#ifdef Q_OS_WIN
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#endif

class MenuChoiceTableModel final : public QAbstractTableModel
{
public:
    int rowCount(const QModelIndex &parent = QModelIndex()) const override { return parent.isValid() || m_empty ? 0 : 1; }
    int columnCount(const QModelIndex &parent = QModelIndex()) const override { return parent.isValid() ? 0 : 1; }
    void setEmpty(bool empty)
    {
        if (m_empty == empty) return;
        beginResetModel();
        m_empty = empty;
        endResetModel();
    }
    QVariant data(const QModelIndex &index, int role) const override
    {
        if (!index.isValid() || index.row() != 0 || index.column() != 0) return {};
        switch (role) {
        case Qt::DisplayRole: return QStringLiteral("未测");
        case Qt::UserRole: return QStringLiteral("choice-row");
        case Qt::UserRole + 1:
            return QVariantList{QVariantMap{{"text", QStringLiteral("未测")}},
                                QVariantMap{{"text", QStringLiteral("通过")}},
                                QVariantMap{{"text", QStringLiteral("失败")}}};
        case Qt::UserRole + 2: return 0;
        case Qt::UserRole + 3: return true;
        case Qt::UserRole + 4: case Qt::UserRole + 5: case Qt::UserRole + 6: case Qt::UserRole + 7: return QString();
        default: return {};
        }
    }
    QHash<int, QByteArray> roleNames() const override
    {
        return {{Qt::DisplayRole, "display"}, {Qt::UserRole, "pointKey"}, {Qt::UserRole + 1, "choices"},
                {Qt::UserRole + 2, "choice"}, {Qt::UserRole + 3, "choiceEnabled"},
                {Qt::UserRole + 4, "pointStatus"}, {Qt::UserRole + 5, "pointAvailability"},
                {Qt::UserRole + 6, "availabilityReason"}, {Qt::UserRole + 7, "pointStatusDetail"}};
    }
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override
    {
        return section == 0 && orientation == Qt::Horizontal && role == Qt::DisplayRole
            ? QVariant(QStringLiteral("结果")) : QVariant();
    }
private:
    bool m_empty = false;
};

class QmlShellTest : public QObject
{
    Q_OBJECT
    static bool createProject(const QString &directory, const QString &name = QStringLiteral("测试站"), bool scd = false, bool mapped = false)
    {
        const QString connection = QUuid::createUuid().toString();
        bool ok = false;
        {
            auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
            db.setDatabaseName(directory + QStringLiteral("/project.db"));
            if (db.open()) {
                ProjectStore projects;
                projects.setDatabase(db);
                projects.createTables();
                PointTableStore points;
                points.setDatabase(db);
                points.createTables();
                IedStore ieds;
                ieds.setDatabase(db);
                ieds.createTables();
                BackendVerificationStore backend; backend.setDatabase(db); backend.createTables();
                PointMatchConfigStore config; config.setDatabase(db); config.createTables();
                ChannelConfigStore channels; channels.setDatabase(db); channels.createTables();
                MappingStore mappings; mappings.setDatabase(db); mappings.createTables();
                QSqlQuery query(db);
                query.prepare(QStringLiteral("INSERT INTO project(id,name) VALUES(1,?)"));
                query.addBindValue(name);
                ok = query.exec()
                    && projects.saveProjectFile(2, QStringLiteral("1"), QStringLiteral("旧.rcd"), QStringLiteral("/old.rcd")) > 0
                    && projects.saveProjectFile(2, QStringLiteral("2"), QStringLiteral("当前.rcd"), QStringLiteral("/current.rcd")) > 0
                    && query.exec(QStringLiteral("INSERT INTO rcd_point(project_id,order_index,point_no,point_type) VALUES(1,1,1,1),(1,2,2,1),(1,1,3,2)"));
                if (!ok) qWarning() << query.lastError();
                if (ok && scd) {
                    ok = projects.saveProjectFile(1, QStringLiteral("1"), QStringLiteral("station.scd"), QStringLiteral("/station.scd")) > 0;
                }
                if (ok && mapped) {
                    const int ied = ieds.saveIED("IED", "", "", "S1", "127.0.0.1");
                    const int point = ieds.saveScdPoint(1, ied, "signal", "", 1, "ST", "LD0", "GGIO", "1", "Ind", "stVal", "IEDLD0/GGIO1$ST$Ind$stVal", "IED");
                    ok = ok && mappings.savePointMapping(1, point, 1, 0, 0, 1, "AUTO") > 0;
                    ok = ok && query.exec("UPDATE rcd_point SET name='signal',reference='IEDLD0/GGIO1$ST$Ind$stVal' WHERE id=1");
                }
            }
        }
        QSqlDatabase::removeDatabase(connection);
        return ok;
    }
    static bool prepareCompletedStation(const QString &directory, bool initialize = true)
    {
        const QString connection = QUuid::createUuid().toString();
        bool prepared = false;
        if (initialize) {
            auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
            db.setDatabaseName(directory + QStringLiteral("/project.db"));
            if (db.open()) {
                YxBatchStore batches; batches.setDatabase(db);
                PointTableStore points; points.setDatabase(db);
                MappingStore mappings; mappings.setDatabase(db);
                ProjectStore projects; projects.setDatabase(db);
                const int master = points.saveMasterPoint(1, 1, QStringLiteral("signal"), {}, 1, 1, 1);
                prepared = batches.createTables() && master > 0
                    && mappings.updateMappingLinks(1, 1, 1, master)
                    && projects.saveProjectFile(4, QStringLiteral("1"), QStringLiteral("master.xlsx"),
                                                directory + QStringLiteral("/master.xlsx")) > 0;
            }
        }
        QSqlDatabase::removeDatabase(connection);
        if (!prepared && initialize) return false;
        const auto basis = StationRemoteCheckRepository::read(directory);
        if (!basis.error.isEmpty() || basis.masterRows.isEmpty()) return false;
        const auto mapping = basis.masterRows.first();
        BackendVerificationContext context;
        context.sourceKind = QStringLiteral("STATION_AUTO_YX");
        context.sourceRunId = QUuid::createUuid().toString();
        context.operatorName = QStringLiteral("tester");
        context.channels = {0};
        context.mappings = {mapping};
        context.expectedIoas = {quint32(mapping.masterIoa)};
        QJsonArray files;
        for (const auto &file : basis.files) files.append(QJsonObject::fromVariantMap(file.toMap()));
        context.basis = {{"files", files}, {"outputSequence", "0-1-0"},
                         {"points", QJsonArray{QJsonObject{{"masterId", mapping.masterPointId}}}}};
        int run = -1;
        if (!StationAutoRepository::begin(directory, context, run).isEmpty()) return false;
        QVector<StationAutoYxResult> stages;
        for (const auto &stage : QStringList{"INIT", "BASELINE", "ACTION", "RESET", "FINAL"}) {
            StationAutoYxResult result; result.masterId = mapping.masterPointId; result.stage = stage; result.status = "PASS";
            stages.append(result);
        }
        if (!StationAutoRepository::saveResults(directory, run, stages, "tester").isEmpty()
            || !BackendVerificationRepository::finishCapture(directory, run, true, "complete").isEmpty()) return false;
        const QString log = directory + QStringLiteral("/history.csv");
        QFile source(log);
        if (!source.open(QIODevice::WriteOnly) || source.write("evidence") != 8) return false;
        source.close();
        if (!BackendVerificationRepository::replaceHistory(directory, run, {}, log).isEmpty()) return false;
        BackendVerifyResult action; action.ioa = mapping.masterIoa; action.channel = 0; action.stage = "ACTION"; action.status = "PASS";
        auto reset = action; reset.stage = "RESET";
        return BackendVerificationRepository::replaceResults(directory, run, {action, reset}).isEmpty();
    }
    static QByteArray cimeContent()
    {
        return "<Substation::SB>\n# 1 station Station /Station\n</Substation::SB>\n"
               "<FesYX::SB>\n# 1 signal unused station unused Alarm 1 0\n</FesYX::SB>\n"
               "<FesYC::SB>\n# 1 measurement unused station unused Voltage 1 0\n</FesYC::SB>\n";
    }
    static bool writeFile(const QString &path, const QByteArray &data)
    {
        QFile file(path);
        return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
    }
    static QVariantMap currentCime(const ProjectImportOverview &overview)
    {
        for (const auto &file : overview.files)
            if (file.value(QStringLiteral("file_type")).toInt() == 3) return file;
        return {};
    }
    static bool executeSql(const QString &directory, const QString &sql)
    {
        const QString connection = QUuid::createUuid().toString();
        bool ok = false;
        {
            auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
            db.setDatabaseName(directory + QStringLiteral("/project.db"));
            if (db.open()) {
                QSqlQuery query(db);
                ok = query.exec(sql);
            }
        }
        QSqlDatabase::removeDatabase(connection);
        return ok;
    }
    static QQuickItem *findVisualItem(QQuickItem *item, const QString &name)
    {
        if (item->objectName() == name) return item;
        for (auto *child : item->childItems()) {
            if (auto *found = findVisualItem(child, name)) return found;
        }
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
        // Popup visibility precedes polish/reparenting; hit testing needs the settled visual position.
        QTest::qWait(100);
        if (!QTest::qWaitFor([window, item] { return itemIsInsideWindow(window, item) && item->isEnabled(); }))
            return false;
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                          item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint());
        return true;
    }
    static QRectF popupBounds(QObject *popup)
    {
        auto *parent = popup->property("parent").value<QQuickItem *>();
        const QPointF position(popup->property("x").toReal(), popup->property("y").toReal());
        return QRectF(parent ? parent->mapToScene(position) : position,
                      QSizeF(popup->property("width").toReal(), popup->property("height").toReal()));
    }
    static QQuickItem *menuItemAt(QObject *menu, int index)
    {
        QQuickItem *item = nullptr;
        if (!QMetaObject::invokeMethod(menu, "itemAt", Q_RETURN_ARG(QQuickItem *, item), Q_ARG(int, index)))
            return nullptr;
        return item;
    }
    static QQuickItem *menuItemWithText(QObject *menu, const QString &text)
    {
        for (int index = 0; index < menu->property("count").toInt(); ++index) {
            auto *item = menuItemAt(menu, index);
            if (item && item->property("text").toString() == text) return item;
        }
        return nullptr;
    }
    static QQuickItem *menuItemNamed(QObject *menu, const QString &name)
    {
        for (int index = 0; index < menu->property("count").toInt(); ++index) {
            auto *item = menuItemAt(menu, index);
            if (item && item->objectName() == name) return item;
        }
        return nullptr;
    }
    static bool popupIsInsideWindow(QQuickWindow *window, QObject *popup)
    {
        auto *content = popup->property("contentItem").value<QQuickItem *>();
        // Use the rendered position after the popup is constrained by the window edges.
        return content && itemIsInsideWindow(window, content->parentItem());
    }
    static QQuickItem *popupListItemAt(QObject *popup, int index)
    {
        auto *view = popup->property("contentItem").value<QQuickItem *>();
        QQuickItem *item = nullptr;
        if (!view || !QMetaObject::invokeMethod(view, "itemAtIndex", Q_RETURN_ARG(QQuickItem *, item), Q_ARG(int, index)))
            return nullptr;
        return item;
    }
private slots:
    void initTestCase() { QStandardPaths::setTestModeEnabled(true); QQuickStyle::setStyle(QStringLiteral("Basic")); }
    void navigationContract()
    {
        WorkflowState state;
        QSignalSpy changed(&state, &WorkflowState::currentPageChanged);
        QCOMPARE(state.currentPage(), 0);
        QCOMPARE(state.pages().size(), 5);
        state.setCurrentPage(4);
        QCOMPARE(state.currentPage(), 0);
        WorkflowPrerequisites prerequisites;
        prerequisites.hasProject = true;
        prerequisites.mode = ProjectMode::kStationRemoteCheck;
        prerequisites.fileTypes = {1, 2, 4};
        prerequisites.reportAvailable = true;
        state.setNavigation(prerequisites.navigation());
        for (int page = 1; page < 5; ++page) {
            state.setCurrentPage(page);
            QCOMPARE(state.currentTitle(), state.pages().at(page));
        }
        QCOMPARE(changed.size(), 4);
        state.setCurrentPage(4);
        state.setCurrentPage(-1);
        state.setCurrentPage(5);
        QCOMPARE(state.currentPage(), 4);
        QCOMPARE(changed.size(), 4);
        state.setNavigation({});
        QCOMPARE(state.currentPage(), 4);
        auto invalid = prerequisites.navigation();
        invalid[0] = QVariantMap{{"available", false}};
        state.setNavigation(invalid);
        QCOMPARE(state.currentPage(), 4);
        prerequisites.reportAvailable = false;
        state.setNavigation(prerequisites.navigation());
        QCOMPARE(state.currentPage(), 0);
        QCOMPARE(changed.size(), 5);
        state.setCurrentPage(4);
        QCOMPARE(state.currentPage(), 0);
    }
    void themeContract()
    {
        WorkflowState state;
        QCOMPARE(state.theme(), 1);
        QSignalSpy changed(&state, &WorkflowState::themeChanged);
        for (int theme : {0, 2, 1}) {
            state.setTheme(theme);
            QCOMPARE(state.theme(), theme);
        }
        state.setTheme(1);
        state.setTheme(-1);
        state.setTheme(3);
        QCOMPARE(state.theme(), 1);
        QCOMPARE(changed.size(), 3);
    }
    void themeMenuMatchesAppearance()
    {
        WorkflowState state;
        ImportPageState imports;
        QTemporaryDir directory;
        QVERIFY(createProject(directory.path(), QStringLiteral("主题测试站"), true));
        QQmlApplicationEngine engine;
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.setInitialProperties({{QStringLiteral("workflow"), QVariant::fromValue(&state)},
                                     {QStringLiteral("imports"), QVariant::fromValue(&imports)}});
        engine.load(QUrl(QStringLiteral("qrc:/qml/workflowshell.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        imports.openProject(QUrl::fromLocalFile(directory.path()));
        QTRY_VERIFY(!imports.busy());
        QVERIFY(imports.hasProject());
        const QStringList names{QStringLiteral("标准主题"), QStringLiteral("浅色主题"), QStringLiteral("深色主题")};
        auto *menu = window->findChild<QObject *>(QStringLiteral("menu_theme"));
        QVERIFY(menu);
        QList<QColor> backgrounds;
        for (int theme = 0; theme < names.size(); ++theme) {
            QQuickItem *item = nullptr;
            // Menu delegates are reparented into the popup visual tree.
            QVERIFY(QMetaObject::invokeMethod(menu, "itemAt", Q_RETURN_ARG(QQuickItem *, item), Q_ARG(int, theme)));
            QVERIFY(item);
            QCOMPARE(item->objectName(), QStringLiteral("act_theme_%1").arg(theme));
            QCOMPARE(item->property("text").toString(), names.at(theme));
            QVERIFY(QMetaObject::invokeMethod(item, "triggered"));
            QTRY_COMPARE(state.theme(), theme);
            QTRY_VERIFY(item->property("checked").toBool());
            QCOMPARE(window->property("standard").toBool(), theme == 0);
            QCOMPARE(window->property("dark").toBool(), theme != 1);
            QVERIFY(!backgrounds.contains(window->color()));
            backgrounds.append(window->color());
            const QString captureDirectory = qEnvironmentVariable("PMG_QML_THEME_CAPTURE_DIR");
            if (!captureDirectory.isEmpty()) {
                QTest::qWait(100);
                QVERIFY(window->grabWindow().save(captureDirectory + QStringLiteral("/theme%1.png").arg(theme)));
            }
        }
        QCOMPARE(warnings.size(), 0);
    }
    void menuInteractionsAndViewportBounds()
    {
        WorkflowState workflow;
        ImportPageState imports;
        QTemporaryDir directory;
        QVERIFY(createProject(directory.path(), QStringLiteral("菜单交互测试站"), true));
        QQmlApplicationEngine engine;
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.setInitialProperties({{QStringLiteral("workflow"), QVariant::fromValue(&workflow)},
                                     {QStringLiteral("imports"), QVariant::fromValue(&imports)}});
        engine.load(QUrl(QStringLiteral("qrc:/qml/workflowshell.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        imports.openProject(QUrl::fromLocalFile(directory.path()));
        QTRY_VERIFY(!imports.busy());
        QVERIFY(imports.hasProject());
        QVERIFY(!findVisualItem(window->contentItem(), QStringLiteral("btn_theme")));
        auto *helpButton = findVisualItem(window->contentItem(), QStringLiteral("btn_help"));
        auto *servicesButton = findVisualItem(window->contentItem(), QStringLiteral("btn_services"));
        auto *themeMenu = window->findChild<QObject *>(QStringLiteral("menu_theme"));
        auto *helpMenu = window->findChild<QObject *>(QStringLiteral("menu_help"));
        auto *projectMenu = window->findChild<QObject *>(QStringLiteral("menu_project_management"));
        auto *servicesPopup = window->findChild<QObject *>(QStringLiteral("popup_services"));
        QVERIFY(helpButton && servicesButton && themeMenu && helpMenu && projectMenu && servicesPopup);
        QCOMPARE(themeMenu->property("count").toInt(), 3);
        auto *themeEntry = menuItemWithText(helpMenu, QStringLiteral("主题"));
        auto *projectEntry = menuItemWithText(helpMenu, QStringLiteral("工程管理"));
        QVERIFY(themeEntry && projectEntry);

        QVERIFY(clickItem(window, helpButton));
        QTRY_VERIFY(helpMenu->property("opened").toBool());
        QVERIFY(clickItem(window, themeEntry));
        QTRY_VERIFY(themeMenu->property("opened").toBool());
        auto *lightTheme = menuItemAt(themeMenu, 1);
        QVERIFY(lightTheme);
        QVERIFY(clickItem(window, lightTheme));
        QTRY_COMPARE(workflow.theme(), 1);
        QTRY_VERIFY(!themeMenu->property("visible").toBool());
        for (int index = 0; index < 3; ++index) {
            auto *item = menuItemAt(themeMenu, index);
            QVERIFY(item);
            QCOMPARE(item->property("checked").toBool(), index == workflow.theme());
        }

        // Selecting the current theme must retain its selection marker.
        QVERIFY(clickItem(window, helpButton));
        QTRY_VERIFY(helpMenu->property("opened").toBool());
        QVERIFY(clickItem(window, themeEntry));
        QTRY_VERIFY(themeMenu->property("opened").toBool());
        QVERIFY(clickItem(window, lightTheme));
        QTRY_VERIFY(!themeMenu->property("visible").toBool());
        QCOMPARE(workflow.theme(), 1);
        QVERIFY(clickItem(window, helpButton));
        QTRY_VERIFY(helpMenu->property("opened").toBool());
        QVERIFY(clickItem(window, themeEntry));
        QTRY_VERIFY(themeMenu->property("opened").toBool());
        for (int index = 0; index < 3; ++index) {
            auto *item = menuItemAt(themeMenu, index);
            QVERIFY(item);
            QCOMPARE(item->property("checked").toBool(), index == workflow.theme());
        }
        QTest::keyClick(window, Qt::Key_Down);
        QTRY_VERIFY(themeMenu->property("currentIndex").toInt() >= 0);
        for (int step = 0; step < 3 && themeMenu->property("currentIndex").toInt() != 2; ++step) {
            const int previous = themeMenu->property("currentIndex").toInt();
            QTest::keyClick(window, Qt::Key_Down);
            QTRY_VERIFY(themeMenu->property("currentIndex").toInt() != previous);
        }
        QCOMPARE(themeMenu->property("currentIndex").toInt(), 2);
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(workflow.theme(), 2);
        QTRY_VERIFY(!themeMenu->property("visible").toBool());
        for (int index = 0; index < 3; ++index) {
            auto *item = menuItemAt(themeMenu, index);
            QVERIFY(item);
            QCOMPARE(item->property("checked").toBool(), index == workflow.theme());
        }

        QVERIFY(clickItem(window, helpButton));
        QTRY_VERIFY(helpMenu->property("opened").toBool());
        QVERIFY(clickItem(window, projectEntry));
        QTRY_VERIFY(projectMenu->property("opened").toBool());
        auto *closeProject = menuItemNamed(projectMenu, QStringLiteral("btn_close_project"));
        QVERIFY(closeProject);
        QCOMPARE(closeProject->objectName(), QStringLiteral("btn_close_project"));
        QSignalSpy clicked(closeProject, SIGNAL(clicked()));
        QSignalSpy triggered(closeProject, SIGNAL(triggered()));
        QVERIFY(clicked.isValid() && triggered.isValid());
        closeProject->setEnabled(false);
        QTRY_VERIFY(!closeProject->isEnabled());
        QVERIFY(itemIsInsideWindow(window, closeProject));
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                          closeProject->mapToScene(QPointF(closeProject->width() / 2, closeProject->height() / 2)).toPoint());
        QTest::qWait(50);
        QCOMPARE(clicked.size(), 0);
        QCOMPARE(triggered.size(), 0);
        QVERIFY(imports.hasProject());
        QVERIFY(projectMenu->property("visible").toBool());
        closeProject->setEnabled(true);
        QTest::keyClick(window, Qt::Key_Left);
        QTRY_VERIFY(!projectMenu->property("visible").toBool());
        QVERIFY(helpMenu->property("visible").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!helpMenu->property("visible").toBool());

        window->resize(820, 600);
        QTest::qWait(100);
        const QString captureDirectory = qEnvironmentVariable("PMG_QML_MENU_CAPTURE_DIR");
        if (!captureDirectory.isEmpty()) QVERIFY(QDir().mkpath(captureDirectory));
        for (int theme = 0; theme < 3; ++theme) {
            workflow.setTheme(theme);
            QVERIFY(clickItem(window, helpButton));
            QTRY_VERIFY(helpMenu->property("opened").toBool());
            QVERIFY(clickItem(window, themeEntry));
            QTRY_VERIFY(themeMenu->property("opened").toBool());
            QTRY_VERIFY(popupIsInsideWindow(window, themeMenu));
            if (!captureDirectory.isEmpty()) {
                QTest::qWait(100);
                QVERIFY(window->grabWindow().save(captureDirectory + QStringLiteral("/theme%1-theme.png").arg(theme)));
            }
            QTest::keyClick(window, Qt::Key_Left);
            QTRY_VERIFY(!themeMenu->property("visible").toBool());
            QVERIFY(helpMenu->property("visible").toBool());
            QTRY_VERIFY(helpMenu->property("opened").toBool());
            QTRY_VERIFY(popupIsInsideWindow(window, helpMenu));
            if (!captureDirectory.isEmpty()) {
                QTest::qWait(100);
                QVERIFY(window->grabWindow().save(captureDirectory + QStringLiteral("/theme%1-help.png").arg(theme)));
            }
            QVERIFY(clickItem(window, projectEntry));
            QTRY_VERIFY(projectMenu->property("opened").toBool());
            QTRY_VERIFY(popupIsInsideWindow(window, projectMenu));
            if (!captureDirectory.isEmpty()) {
                QTest::qWait(100);
                QVERIFY(window->grabWindow().save(captureDirectory + QStringLiteral("/theme%1-project.png").arg(theme)));
            }
            QTest::keyClick(window, Qt::Key_Left);
            QTRY_VERIFY(!projectMenu->property("visible").toBool());
            QTest::keyClick(window, Qt::Key_Escape);
            QTRY_VERIFY(!helpMenu->property("visible").toBool());
            QVERIFY(clickItem(window, servicesButton));
            QTRY_VERIFY(servicesPopup->property("opened").toBool());
            QTRY_VERIFY(popupIsInsideWindow(window, servicesPopup));
            QTest::keyClick(window, Qt::Key_Escape);
            QTRY_VERIFY(!servicesPopup->property("visible").toBool());
        }
        auto *accountButton = findVisualItem(window->contentItem(), QStringLiteral("btn_account"));
        if (accountButton && accountButton->isVisible()) {
            auto *accountMenu = window->findChild<QObject *>(QStringLiteral("menu_account"));
            QVERIFY(accountMenu);
            QVERIFY(clickItem(window, accountButton));
            QTRY_VERIFY(accountMenu->property("opened").toBool());
            QTRY_VERIFY(popupIsInsideWindow(window, accountMenu));
            QTest::keyClick(window, Qt::Key_Escape);
            QTRY_VERIFY(!accountMenu->property("visible").toBool());
        }
        QCOMPARE(warnings.size(), 0);
    }
    void documentationCenterNavigationAndSearch()
    {
        WorkflowState workflow;
        ImportPageState imports;
        QTemporaryDir directory;
        QVERIFY(createProject(directory.path(), QStringLiteral("文档测试站"), true));
        QQmlApplicationEngine engine;
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.setInitialProperties({{QStringLiteral("workflow"), QVariant::fromValue(&workflow)},
                                     {QStringLiteral("imports"), QVariant::fromValue(&imports)}});
        engine.load(QUrl(QStringLiteral("qrc:/qml/workflowshell.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        imports.openProject(QUrl::fromLocalFile(directory.path()));
        QTRY_VERIFY(!imports.busy());
        QVERIFY(imports.hasProject());

        auto *helpButton = findVisualItem(window->contentItem(), QStringLiteral("btn_help"));
        auto *helpMenu = window->findChild<QObject *>(QStringLiteral("menu_help"));
        QVERIFY(helpButton && helpMenu);
        auto *documentationEntry = menuItemNamed(helpMenu, QStringLiteral("act_documentation"));
        QVERIFY(documentationEntry);
        QVERIFY(clickItem(window, helpButton));
        QTRY_VERIFY(helpMenu->property("opened").toBool());
        QVERIFY(clickItem(window, documentationEntry));
        auto *loader = window->findChild<QObject *>(QStringLiteral("loader_documentation"));
        QVERIFY(loader);
        QTRY_VERIFY(loader->property("item").value<QObject *>());
        auto *documentationWindow = qobject_cast<QQuickWindow *>(loader->property("item").value<QObject *>());
        QVERIFY(documentationWindow);
        QTRY_VERIFY(documentationWindow->isVisible());
        QCOMPARE(documentationWindow->objectName(), QStringLiteral("window_documentation"));
        QCOMPARE(documentationWindow->modality(), Qt::NonModal);
        auto *documentation = documentationWindow->property("documentation").value<QObject *>();
        QVERIFY(documentation);
        QCOMPARE(documentation, workflow.property("documentation").value<QObject *>());
        auto *body = findVisualItem(documentationWindow->contentItem(), QStringLiteral("txb_document_body"));
        auto *findField = findVisualItem(documentationWindow->contentItem(), QStringLiteral("le_document_find"));
        auto *findButton = findVisualItem(documentationWindow->contentItem(), QStringLiteral("btn_document_find_next"));
        auto *findStatus = findVisualItem(documentationWindow->contentItem(), QStringLiteral("lbl_document_find_status"));
        auto *topicsList = findVisualItem(documentationWindow->contentItem(), QStringLiteral("lsv_document_topics"));
        QVERIFY(body && findField && findButton && findStatus && topicsList);
        QVERIFY(body->property("readOnly").toBool());
        QCOMPARE(body->property("baseUrl").toUrl(), QUrl(QStringLiteral("qrc:/help/")));
        const QString captureDirectory = qEnvironmentVariable("PMG_QML_DOCUMENTATION_CAPTURE_DIR");
        if (!captureDirectory.isEmpty()) QVERIFY(QDir().mkpath(captureDirectory));

        // Exercise the directory at minimum height, where the eight topics require scrolling.
        documentationWindow->setHeight(520);
        const QStringList topics{QStringLiteral("manual"), QStringLiteral("station"),
                                 QStringLiteral("mastersimulation"), QStringLiteral("masterpointmatch"),
                                 QStringLiteral("sequence"), QStringLiteral("iec104"),
                                 QStringLiteral("iec61850"), QStringLiteral("faq")};
        QString previousBody;
        for (int topicIndex = 0; topicIndex < topics.size(); ++topicIndex) {
            const QString topic = topics.at(topicIndex);
            QVERIFY(QMetaObject::invokeMethod(topicsList, "positionViewAtIndex", Q_ARG(int, topicIndex), Q_ARG(int, 0)));
            QTRY_VERIFY(findVisualItem(documentationWindow->contentItem(), QStringLiteral("btn_document_") + topic));
            auto *entry = findVisualItem(documentationWindow->contentItem(), QStringLiteral("btn_document_") + topic);
            QTRY_VERIFY(topicsList->contains(entry->mapToItem(topicsList, QPointF(entry->width() / 2, entry->height() / 2))));
            QVERIFY2(clickItem(documentationWindow, entry), qPrintable(topic));
            QTRY_COMPARE(documentation->property("topicId").toString(), topic);
            QTRY_COMPARE(topicsList->property("currentIndex").toInt(), topicIndex);
            QTRY_VERIFY(entry->property("selected").toBool());
            QTRY_VERIFY(!body->property("text").toString().isEmpty());
            QTRY_VERIFY(body->property("text").toString() != previousBody);
            previousBody = body->property("text").toString();
            if (!captureDirectory.isEmpty()) {
                documentationWindow->setHeight(800);
                findField->setProperty("text", QString());
                QTest::mouseMove(documentationWindow, QPoint(10, 10));
                QTest::qWait(100);
                QVERIFY(documentationWindow->grabWindow().save(captureDirectory + QStringLiteral("/%1.png").arg(topic)));
                documentationWindow->setHeight(520);
                QTest::qWait(50);
            }
            if (topicIndex >= 1 && topicIndex <= 4) {
                auto *sectionCombo = findVisualItem(documentationWindow->contentItem(), QStringLiteral("cmb_document_section"));
                auto *viewport = findVisualItem(documentationWindow->contentItem(), QStringLiteral("flick_document_body"));
                QVERIFY(sectionCombo && viewport);
                int flowSection = -1;
                for (int index = 0; index < sectionCombo->property("count").toInt(); ++index) {
                    QVERIFY(sectionCombo->setProperty("currentIndex", index));
                    const QString heading = topic == QStringLiteral("station") ? QStringLiteral("1. 用途与接线")
                                                                               : QStringLiteral("数据流向与协议");
                    if (sectionCombo->property("currentText").toString() == heading) {
                        flowSection = index;
                        break;
                    }
                }
                QVERIFY(flowSection >= 0);
                QVariant navigated;
                QVERIFY(QMetaObject::invokeMethod(documentationWindow, "navigateSection", Q_RETURN_ARG(QVariant, navigated),
                                                   Q_ARG(QVariant, QVariant(flowSection))));
                QVERIFY(navigated.toBool());
                QTRY_COMPARE(body->property("selectedText").toString(), topic == QStringLiteral("station")
                             ? QStringLiteral("1. 用途与接线") : QStringLiteral("数据流向与协议"));
                if (!captureDirectory.isEmpty()) {
                    documentationWindow->setHeight(800);
                    QTest::qWait(100);
                    QVERIFY(documentationWindow->grabWindow().save(captureDirectory + QStringLiteral("/%1flow.png").arg(topic)));
                    documentationWindow->setHeight(520);
                    QTest::qWait(50);
                }
                const int lastSection = sectionCombo->property("count").toInt() - 1;
                QVERIFY(lastSection > 0);
                QVERIFY(sectionCombo->setProperty("currentIndex", lastSection));
                const QString lastHeading = sectionCombo->property("currentText").toString();
                QVERIFY(QMetaObject::invokeMethod(documentationWindow, "navigateSection", Q_RETURN_ARG(QVariant, navigated),
                                                   Q_ARG(QVariant, QVariant(lastSection))));
                QString renderedBody;
                QVERIFY(QMetaObject::invokeMethod(body, "getText", Q_RETURN_ARG(QString, renderedBody),
                                                   Q_ARG(int, 0), Q_ARG(int, body->property("length").toInt())));
                // Images must remain Markdown image objects after themed links are converted.
                QVERIFY2(renderedBody.contains(QChar::ObjectReplacementCharacter), qPrintable(topic));
                QVERIFY2(navigated.toBool(), qPrintable(topic + QStringLiteral(": ") + lastHeading
                                                        + QStringLiteral("\n") + renderedBody.right(1600)));
                QTRY_COMPARE(body->property("selectedText").toString(), lastHeading);
                QTRY_VERIFY(viewport->property("contentY").toReal() > 0);
            }
            if (topic == QStringLiteral("manual")) {
                auto *sectionCombo = findVisualItem(documentationWindow->contentItem(), QStringLiteral("cmb_document_section"));
                QVERIFY(sectionCombo);
                for (const QString &heading : {QStringLiteral("IEC 104"), QStringLiteral("主站模拟预验收")}) {
                    int sectionIndex = -1;
                    for (int index = 0; index < sectionCombo->property("count").toInt(); ++index) {
                        QVERIFY(sectionCombo->setProperty("currentIndex", index));
                        if (sectionCombo->property("currentText").toString() == heading) {
                            sectionIndex = index;
                            break;
                        }
                    }
                    QVERIFY(sectionIndex >= 0);
                    QVariant navigated;
                    QVERIFY(QMetaObject::invokeMethod(documentationWindow, "navigateSection", Q_RETURN_ARG(QVariant, navigated),
                                                       Q_ARG(QVariant, QVariant(sectionIndex))));
                    QVERIFY(navigated.toBool());
                    QTRY_COMPARE(body->property("selectedText").toString(), heading);
                    QString renderedBody;
                    QVERIFY(QMetaObject::invokeMethod(body, "getText", Q_RETURN_ARG(QString, renderedBody),
                                                       Q_ARG(int, 0), Q_ARG(int, body->property("length").toInt())));
                    const int start = body->property("selectionStart").toInt();
                    const int end = body->property("selectionEnd").toInt();
                    const auto isParagraphBoundary = [](QChar ch) { return ch == QLatin1Char('\n') || ch == QChar(0x2029); };
                    QVERIFY(start >= 0 && end <= renderedBody.size());
                    QVERIFY(start == 0 || isParagraphBoundary(renderedBody.at(start - 1)));
                    QVERIFY(end == renderedBody.size() || isParagraphBoundary(renderedBody.at(end)));
                    QCOMPARE(renderedBody.mid(start, end - start), heading);
                    const int introductionLink = renderedBody.indexOf(heading);
                    QVERIFY(introductionLink >= 0 && start > introductionLink);
                }
            }
        }
        QVERIFY(topicsList->property("contentY").toReal() > 0);
        // Follow an article link back to the first topic and keep its directory entry visible.
        QVERIFY(QMetaObject::invokeMethod(body, "linkActivated", Q_ARG(QString, QStringLiteral("使用说明书.md"))));
        QTRY_COMPARE(documentation->property("topicId").toString(), QStringLiteral("manual"));
        QTRY_COMPARE(topicsList->property("currentIndex").toInt(), 0);
        QTRY_COMPARE(topicsList->property("contentY").toReal(), 0);
        QVERIFY(QMetaObject::invokeMethod(topicsList, "positionViewAtIndex", Q_ARG(int, 5), Q_ARG(int, 0)));
        QTRY_VERIFY(findVisualItem(documentationWindow->contentItem(), QStringLiteral("btn_document_iec104")));
        auto *protocolEntry = findVisualItem(documentationWindow->contentItem(), QStringLiteral("btn_document_iec104"));
        QVERIFY(protocolEntry);
        QVERIFY(clickItem(documentationWindow, protocolEntry));
        QTRY_COMPARE(documentation->property("topicId").toString(), QStringLiteral("iec104"));
        findField->setProperty("text", QStringLiteral("IOA"));
        QVERIFY(clickItem(documentationWindow, findButton));
        QTRY_COMPARE(body->property("selectedText").toString().toUpper(), QStringLiteral("IOA"));
        QVERIFY(!findStatus->property("text").toString().contains(QStringLiteral("未找到")));
        const int firstMatch = body->property("selectionStart").toInt();
        QVariant found;
        QVERIFY(QMetaObject::invokeMethod(documentationWindow, "findNext", Q_RETURN_ARG(QVariant, found)));
        QVERIFY(found.toBool());
        QTRY_COMPARE(body->property("selectedText").toString().toUpper(), QStringLiteral("IOA"));
        QVERIFY(body->property("selectionStart").toInt() > firstMatch);
        for (const QString &emptyQuery : {QString(), QStringLiteral("   ")}) {
            findField->setProperty("text", emptyQuery);
            QVERIFY(QMetaObject::invokeMethod(documentationWindow, "findNext", Q_RETURN_ARG(QVariant, found)));
            QVERIFY(!found.toBool());
            QTRY_VERIFY(findStatus->property("text").toString().contains(QStringLiteral("请输入查找内容")));
        }
        findField->setProperty("text", QStringLiteral("NO_SUCH_PROTOCOL_FIELD_314159"));
        QVERIFY(QMetaObject::invokeMethod(documentationWindow, "findNext", Q_RETURN_ARG(QVariant, found)));
        QVERIFY(!found.toBool());
        QTRY_VERIFY(findStatus->property("text").toString().contains(QStringLiteral("未找到")));
        QCOMPARE(body->property("selectedText").toString(), QString());

        // Reading settings must preserve article content and keep search usable.
        QString textBeforeResize;
        QVERIFY(QMetaObject::invokeMethod(body, "getText", Q_RETURN_ARG(QString, textBeforeResize),
                                           Q_ARG(int, 0), Q_ARG(int, body->property("length").toInt())));
        auto *largerFont = findVisualItem(documentationWindow->contentItem(), QStringLiteral("btn_document_font_larger"));
        auto *smallerFont = findVisualItem(documentationWindow->contentItem(), QStringLiteral("btn_document_font_smaller"));
        QVERIFY(largerFont && smallerFont);
        QCOMPARE(documentationWindow->property("readingFontSize").toInt(), 16);
        QVERIFY(clickItem(documentationWindow, largerFont));
        QTRY_COMPARE(documentationWindow->property("readingFontSize").toInt(), 17);
        QVERIFY(clickItem(documentationWindow, smallerFont));
        QTRY_COMPARE(documentationWindow->property("readingFontSize").toInt(), 16);
        QVERIFY(documentationWindow->setProperty("readingFontSize", 22));
        QTRY_VERIFY(!largerFont->isEnabled());
        QVERIFY(documentationWindow->setProperty("readingFontSize", 14));
        QTRY_VERIFY(!smallerFont->isEnabled());
        QVERIFY(documentationWindow->setProperty("readingFontSize", 16));
        QString textAfterResize;
        QVERIFY(QMetaObject::invokeMethod(body, "getText", Q_RETURN_ARG(QString, textAfterResize),
                                           Q_ARG(int, 0), Q_ARG(int, body->property("length").toInt())));
        QCOMPARE(textAfterResize, textBeforeResize);
        findField->setProperty("text", QStringLiteral("IOA"));
        QVERIFY(QMetaObject::invokeMethod(documentationWindow, "findNext", Q_RETURN_ARG(QVariant, found)));
        QVERIFY(found.toBool());
        QTRY_COMPARE(body->property("selectedText").toString().toUpper(), QStringLiteral("IOA"));
        findField->setProperty("text", QStringLiteral("NO_SUCH_PROTOCOL_FIELD_314159"));

        QList<QColor> documentBackgrounds;
        auto *documentSurface = findVisualItem(documentationWindow->contentItem(), QStringLiteral("surface_documentation_window"));
        QVERIFY(documentSurface);
        for (int theme : {0, 1, 2}) {
            workflow.setTheme(theme);
            QTRY_COMPARE(body->property("color").value<QColor>(), window->property("ink").value<QColor>());
            const QColor background = documentSurface->property("color").value<QColor>();
            QVERIFY(!documentBackgrounds.contains(background));
            documentBackgrounds.append(background);
            if (!captureDirectory.isEmpty()) {
                documentationWindow->setHeight(800);
                findField->setProperty("text", QString());
                QTest::mouseMove(documentationWindow, QPoint(10, 10));
                body->setProperty("cursorPosition", 0);
                QVERIFY(QMetaObject::invokeMethod(body, "deselect"));
                auto *viewport = findVisualItem(documentationWindow->contentItem(), QStringLiteral("flick_document_body"));
                QVERIFY(viewport && viewport->setProperty("contentY", 0));
                QTest::qWait(100);
                QVERIFY(documentationWindow->grabWindow().save(captureDirectory + QStringLiteral("/theme%1.png").arg(theme)));
                findField->setProperty("text", QStringLiteral("NO_SUCH_PROTOCOL_FIELD_314159"));
            }
        }
        {
            documentationWindow->resize(760, 720);
            QVERIFY(documentationWindow->setProperty("readingFontSize", 22));
            for (const QString &topic : {QStringLiteral("station"), QStringLiteral("mastersimulation"),
                                         QStringLiteral("masterpointmatch"), QStringLiteral("sequence"),
                                         QStringLiteral("iec104")}) {
                bool opened = false;
                QVERIFY(QMetaObject::invokeMethod(documentation, "openTopic", Q_RETURN_ARG(bool, opened),
                                                   Q_ARG(QString, topic)));
                QVERIFY(opened);
                QTRY_COMPARE(documentation->property("topicId").toString(), topic);
                QTest::qWait(100);
                if (!captureDirectory.isEmpty())
                    QVERIFY(documentationWindow->grabWindow().save(captureDirectory + QStringLiteral("/narrow-%1.png").arg(topic)));
                if (topic == QStringLiteral("iec104")) {
                    QVERIFY(QMetaObject::invokeMethod(documentationWindow, "navigateSection", Q_RETURN_ARG(QVariant, found),
                                                       Q_ARG(QVariant, QVariant(2))));
                    QVERIFY(found.toBool());
                    QTRY_COMPARE(body->property("selectedText").toString(), QStringLiteral("3. 常见类型标识 TI"));
                    QTest::qWait(100);
                    if (!captureDirectory.isEmpty())
                        QVERIFY(documentationWindow->grabWindow().save(captureDirectory + QStringLiteral("/narrow-iec104table.png")));
                    continue;
                }
                auto *sectionCombo = findVisualItem(documentationWindow->contentItem(), QStringLiteral("cmb_document_section"));
                int flowSection = -1;
                for (int index = 0; index < sectionCombo->property("count").toInt(); ++index) {
                    QVERIFY(sectionCombo->setProperty("currentIndex", index));
                    const QString heading = topic == QStringLiteral("station") ? QStringLiteral("1. 用途与接线")
                                                                               : QStringLiteral("数据流向与协议");
                    if (sectionCombo->property("currentText").toString() == heading) {
                        flowSection = index;
                        break;
                    }
                }
                QVERIFY(flowSection >= 0);
                QVERIFY(QMetaObject::invokeMethod(documentationWindow, "navigateSection", Q_RETURN_ARG(QVariant, found),
                                                   Q_ARG(QVariant, QVariant(flowSection))));
                QVERIFY(found.toBool());
                QTest::qWait(100);
                if (!captureDirectory.isEmpty())
                    QVERIFY(documentationWindow->grabWindow().save(captureDirectory + QStringLiteral("/narrow-%1flow.png").arg(topic)));
            }
            QVERIFY(documentationWindow->setProperty("readingFontSize", 16));
            bool opened = false;
            QVERIFY(QMetaObject::invokeMethod(documentation, "openTopic", Q_RETURN_ARG(bool, opened),
                                               Q_ARG(QString, QStringLiteral("iec104"))));
            QVERIFY(opened);
            findField->setProperty("text", QStringLiteral("NO_SUCH_PROTOCOL_FIELD_314159"));
        }
        const QString selectedBody = body->property("text").toString();
        QVERIFY(documentationWindow->close());
        QTRY_VERIFY(!documentationWindow->isVisible());
        QVERIFY(QMetaObject::invokeMethod(window, "showDocumentCenter"));
        QTRY_VERIFY(documentationWindow->isVisible());
        QCOMPARE(loader->property("item").value<QObject *>(), documentationWindow);
        QCOMPARE(documentation->property("topicId").toString(), QStringLiteral("iec104"));
        QCOMPARE(body->property("text").toString(), selectedBody);
        QCOMPARE(findField->property("text").toString(), QStringLiteral("NO_SUCH_PROTOCOL_FIELD_314159"));
        QVERIFY(window->close());
        QTRY_VERIFY(!documentationWindow->isVisible());
        QCOMPARE(warnings.size(), 0);
    }
    void documentationCenterWithoutProject()
    {
        WorkflowState workflow;
        ImportPageState imports;
        QQmlApplicationEngine engine;
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.setInitialProperties({{QStringLiteral("workflow"), QVariant::fromValue(&workflow)},
                                     {QStringLiteral("imports"), QVariant::fromValue(&imports)}});
        engine.load(QUrl(QStringLiteral("qrc:/qml/workflowshell.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        auto *projectManager = window->findChild<QObject *>(QStringLiteral("dlg_project_manager"));
        QVERIFY(projectManager);
        QTRY_VERIFY(projectManager->property("visible").toBool());
        QVERIFY(!imports.hasProject());
        auto *documentationButton = findVisualItem(window->contentItem(), QStringLiteral("btn_project_documentation"));
        QVERIFY(documentationButton);
        QVERIFY(documentationButton->isEnabled());
        QVERIFY(clickItem(window, documentationButton));
        auto *loader = window->findChild<QObject *>(QStringLiteral("loader_documentation"));
        QVERIFY(loader);
        QTRY_VERIFY(loader->property("item").value<QObject *>());
        auto *documentationWindow = qobject_cast<QQuickWindow *>(loader->property("item").value<QObject *>());
        QVERIFY(documentationWindow);
        QTRY_VERIFY(documentationWindow->isVisible());
        QCOMPARE(documentationWindow->modality(), Qt::NonModal);
        QVERIFY(projectManager->property("visible").toBool());
        QVERIFY(!imports.hasProject());
        auto *body = findVisualItem(documentationWindow->contentItem(), QStringLiteral("txb_document_body"));
        QVERIFY(body);
        QTRY_VERIFY(!body->property("text").toString().isEmpty());
        QVERIFY(documentationWindow->close());
        QTRY_VERIFY(!documentationWindow->isVisible());
        QVERIFY(projectManager->property("visible").toBool());
        QCOMPARE(warnings.size(), 0);
    }
    void sharedComboSelectionAndTableSignal()
    {
        MenuChoiceTableModel choices;
        QQmlApplicationEngine engine;
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.setInitialProperties({{QStringLiteral("choiceModel"), QVariant::fromValue(static_cast<QObject *>(&choices))}});
        engine.loadData(
            "import QtQuick\n"
            "import QtQuick.Controls\n"
            "import \"qrc:/qml/controls\" as Ui\n"
            "ApplicationWindow {\n"
            "    required property var choiceModel\n"
            "    width: 360; height: 360; visible: true\n"
            "    QtObject {\n"
            "        id: menuColors\n"
            "        readonly property bool dark: false\n"
            "        readonly property color surface: \"white\"\n"
            "        readonly property color ink: \"#0f172a\"\n"
            "        readonly property color muted: \"#64748b\"\n"
            "        readonly property color edge: \"#e2e8f0\"\n"
            "        readonly property color accent: \"#1677ff\"\n"
            "        function themeColor(standard, light, dark) { return light }\n"
            "    }\n"
            "    Ui.Combo {\n"
            "        objectName: \"cmb_shared_menu\"\n"
            "        x: 20; y: 20; width: 200\n"
            "        colors: menuColors\n"
            "        model: [\"A&B\", \"<b>通过</b>\", \"失败\"]\n"
            "    }\n"
            "    Ui.ValueTable {\n"
            "        objectName: \"panel_shared_choices\"\n"
            "        x: 20; y: 100; width: 320; height: 220\n"
            "        colors: menuColors\n"
            "        tableModel: choiceModel\n"
            "        choiceColumn: 0\n"
            "        editable: true\n"
            "    }\n"
            "}\n", QUrl(QStringLiteral("qrc:/qml/sharedmenuinteractions.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        auto *combo = findVisualItem(window->contentItem(), QStringLiteral("cmb_shared_menu"));
        QVERIFY(combo);
        auto *popup = combo->property("popup").value<QObject *>();
        QVERIFY(popup);
        QSignalSpy activated(combo, SIGNAL(activated(int)));
        QVERIFY(activated.isValid());
        QCOMPARE(combo->property("currentIndex").toInt(), 0);
        QVERIFY(clickItem(window, combo));
        QTRY_VERIFY(popup->property("opened").toBool());
        const QStringList labels{QStringLiteral("A&B"), QStringLiteral("<b>通过</b>"), QStringLiteral("失败")};
        for (int index = 0; index < 3; ++index) {
            QTRY_VERIFY(popupListItemAt(popup, index));
            QCOMPARE(popupListItemAt(popup, index)->property("checked").toBool(), index == 0);
            auto *label = popupListItemAt(popup, index)->property("contentItem").value<QQuickItem *>();
            QVERIFY(label);
            QCOMPARE(label->property("text").toString(), labels.at(index));
            QCOMPARE(label->property("textFormat").toInt(), int(Qt::PlainText));
        }
        QVERIFY(clickItem(window, popupListItemAt(popup, 1)));
        QTRY_COMPARE(combo->property("currentIndex").toInt(), 1);
        QTRY_VERIFY(!popup->property("visible").toBool());
        QCOMPARE(activated.size(), 1);
        QCOMPARE(activated.at(0).at(0).toInt(), 1);

        QVERIFY(clickItem(window, combo));
        QTRY_VERIFY(popup->property("opened").toBool());
        QTRY_VERIFY(popupListItemAt(popup, 1));
        QVERIFY(clickItem(window, popupListItemAt(popup, 1)));
        QTRY_VERIFY(!popup->property("visible").toBool());
        QCOMPARE(combo->property("currentIndex").toInt(), 1);
        QCOMPARE(activated.size(), 2);
        QCOMPARE(activated.at(1).at(0).toInt(), 1);
        QVERIFY(clickItem(window, combo));
        QTRY_VERIFY(popup->property("opened").toBool());
        for (int index = 0; index < 3; ++index) {
            QTRY_VERIFY(popupListItemAt(popup, index));
            QCOMPARE(popupListItemAt(popup, index)->property("checked").toBool(), index == 1);
        }
        QTest::keyClick(window, Qt::Key_Down);
        QTRY_COMPARE(combo->property("highlightedIndex").toInt(), 2);
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(combo->property("currentIndex").toInt(), 2);
        QTRY_VERIFY(!popup->property("visible").toBool());
        QCOMPARE(activated.size(), 3);
        QCOMPARE(activated.at(2).at(0).toInt(), 2);
        QVERIFY(clickItem(window, combo));
        QTRY_VERIFY(popup->property("opened").toBool());
        for (int index = 0; index < 3; ++index) {
            QTRY_VERIFY(popupListItemAt(popup, index));
            QCOMPARE(popupListItemAt(popup, index)->property("checked").toBool(), index == 2);
        }
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!popup->property("visible").toBool());
        QCOMPARE(activated.size(), 3);

        auto *panel = findVisualItem(window->contentItem(), QStringLiteral("panel_shared_choices"));
        auto *table = findVisualItem(window->contentItem(), QStringLiteral("tbv_mode_points"));
        QVERIFY(panel && table);
        auto *header = findVisualItem(window->contentItem(), QStringLiteral("header_mode_points"));
        auto *columnMenu = window->findChild<QObject *>(QStringLiteral("menu_mode_columns"));
        QVERIFY(header && columnMenu);
        const auto openColumnMenu = [&] {
            QTest::mouseClick(window, Qt::RightButton, Qt::NoModifier,
                              header->mapToScene(QPointF(40, header->height() / 2)).toPoint());
        };
        openColumnMenu();
        QTRY_VERIFY(columnMenu->property("opened").toBool());
        QTRY_VERIFY(popupListItemAt(columnMenu, 0));
        auto *onlyColumn = popupListItemAt(columnMenu, 0);
        QCOMPARE(onlyColumn->property("text").toString(), QStringLiteral("结果"));
        QVERIFY(onlyColumn->property("checked").toBool());
        QVERIFY(!onlyColumn->isEnabled());
        QVERIFY(QMetaObject::invokeMethod(panel, "toggleColumn", Q_ARG(QVariant, 0)));
        QVERIFY(QMetaObject::invokeMethod(panel, "toggleColumn", Q_ARG(QVariant, -1)));
        QVERIFY(QMetaObject::invokeMethod(panel, "toggleColumn", Q_ARG(QVariant, 1)));
        QCOMPARE(panel->property("visibleColumnCount").toInt(), 1);
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!columnMenu->property("visible").toBool());

        choices.setEmpty(true);
        QTRY_COMPARE(table->property("rows").toInt(), 0);
        openColumnMenu();
        QTRY_VERIFY(columnMenu->property("opened").toBool());
        QTRY_VERIFY(popupListItemAt(columnMenu, 0));
        QCOMPARE(popupListItemAt(columnMenu, 0)->property("text").toString(), QStringLiteral("结果"));
        QVERIFY(!popupListItemAt(columnMenu, 0)->isEnabled());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!columnMenu->property("visible").toBool());
        choices.setEmpty(false);
        QTRY_COMPARE(table->property("rows").toInt(), 1);
        QSignalSpy choiceSelected(panel, SIGNAL(choiceSelected(int,int)));
        QVERIFY(choiceSelected.isValid());
        QQuickItem *cell = nullptr;
        QTRY_VERIFY(QMetaObject::invokeMethod(table, "itemAtCell", Q_RETURN_ARG(QQuickItem *, cell), Q_ARG(QPoint, QPoint(0, 0))) && cell);
        QQuickItem *choiceCombo = nullptr;
        for (auto *child : cell->childItems())
            if (child->property("popup").isValid()) choiceCombo = child;
        QVERIFY(choiceCombo);
        auto *choicePopup = choiceCombo->property("popup").value<QObject *>();
        QVERIFY(choicePopup);
        QVERIFY(clickItem(window, choiceCombo));
        QTRY_VERIFY(choicePopup->property("opened").toBool());
        QTRY_VERIFY(popupListItemAt(choicePopup, 2));
        QVERIFY(clickItem(window, popupListItemAt(choicePopup, 2)));
        QTRY_VERIFY(!choicePopup->property("visible").toBool());
        QCOMPARE(choiceCombo->property("currentIndex").toInt(), 2);
        QCOMPARE(choiceSelected.size(), 1);
        QCOMPARE(choiceSelected.at(0).at(0).toInt(), 0);
        QCOMPARE(choiceSelected.at(0).at(1).toInt(), 2);
        QCOMPARE(warnings.size(), 0);
    }
    void sharedSegmentedSelection()
    {
        QQmlApplicationEngine engine;
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.loadData(
            "import QtQuick\n"
            "import QtQuick.Controls\n"
            "import \"qrc:/qml/controls\" as Ui\n"
            "ApplicationWindow {\n"
            "    width: 360; height: 180; visible: true; color: \"white\"\n"
            "    QtObject {\n"
            "        id: segmentedColors\n"
            "        readonly property color surface: \"white\"\n"
            "        readonly property color accent: \"#1677ff\"\n"
            "        readonly property color muted: \"#7c8ba1\"\n"
            "        function themeColor(standard, light, dark) { return light }\n"
            "    }\n"
            "    Ui.Segmented {\n"
            "        objectName: \"tab_shared_type\"\n"
            "        x: 20; y: 30; colors: segmentedColors\n"
            "        model: [\"遥信\", \"遥测\"]\n"
            "    }\n"
            "}\n", QUrl(QStringLiteral("qrc:/qml/sharedsegmented.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        auto *selector = findVisualItem(window->contentItem(), QStringLiteral("tab_shared_type"));
        auto *yx = findVisualItem(window->contentItem(), QStringLiteral("tab_shared_type_0"));
        auto *yc = findVisualItem(window->contentItem(), QStringLiteral("tab_shared_type_1"));
        QVERIFY(selector && yx && yc);
        QSignalSpy activated(selector, SIGNAL(activated(int)));
        QVERIFY(activated.isValid());
        QCOMPARE(selector->property("count").toInt(), 2);
        QCOMPARE(selector->property("currentIndex").toInt(), 0);
        QVERIFY(yx->property("checked").toBool());
        QVERIFY(!yc->property("checked").toBool());
        QCOMPARE(yx->property("text").toString(), QStringLiteral("遥信"));
        QCOMPARE(yc->property("text").toString(), QStringLiteral("遥测"));
        const QSizeF size(selector->width(), selector->height());
        QVERIFY(clickItem(window, yc));
        QCOMPARE(selector->property("currentIndex").toInt(), 1);
        QVERIFY(!yx->property("checked").toBool());
        QVERIFY(yc->property("checked").toBool());
        QCOMPARE(activated.size(), 1);
        QCOMPARE(activated.first().first().toInt(), 1);
        QTest::keyClick(window, Qt::Key_Left);
        QCOMPARE(selector->property("currentIndex").toInt(), 0);
        QTest::keyClick(window, Qt::Key_Right);
        QCOMPARE(selector->property("currentIndex").toInt(), 1);
        QCOMPARE(QSizeF(selector->width(), selector->height()), size);
        QVERIFY(QMetaObject::invokeMethod(selector, "activate", Q_ARG(QVariant, -1)));
        QVERIFY(QMetaObject::invokeMethod(selector, "activate", Q_ARG(QVariant, 2)));
        QCOMPARE(selector->property("currentIndex").toInt(), 1);
        const int eventCount = activated.size();
        selector->setEnabled(false);
        QVERIFY(QMetaObject::invokeMethod(selector, "activate", Q_ARG(QVariant, 0)));
        QCOMPARE(selector->property("currentIndex").toInt(), 1);
        QCOMPARE(activated.size(), eventCount);
        selector->setEnabled(true);
        QVERIFY(clickItem(window, yx));
        const auto capture = qEnvironmentVariable("PMG_QML_SEGMENTED_CAPTURE");
        if (!capture.isEmpty()) {
            const QRect bounds(selector->mapToScene(QPointF()).toPoint(), size.toSize());
            QVERIFY(window->grabWindow().copy(bounds).save(capture));
        }
        QVERIFY(selector->setProperty("model", QVariantList{}));
        QTRY_COMPARE(selector->property("count").toInt(), 0);
        QVERIFY(QMetaObject::invokeMethod(selector, "activate", Q_ARG(QVariant, 0)));
        QCOMPARE(activated.size(), eventCount + 1);
        QCOMPARE(warnings.size(), 0);
    }
    void servicesPopupAndTransferDialog()
    {
        WorkflowState workflow;
        ImportPageState imports;
        QTemporaryDir directory;
        QTemporaryDir source;
        QVERIFY(createProject(directory.path(), QStringLiteral("服务入口测试站"), true, true));
        QVERIFY(prepareCompletedStation(directory.path()));
        const QString cime = source.filePath(QStringLiteral("points.e"));
        QVERIFY(writeFile(cime, cimeContent()));
        QQmlApplicationEngine engine;
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.setInitialProperties({{QStringLiteral("workflow"), QVariant::fromValue(&workflow)},
                                     {QStringLiteral("imports"), QVariant::fromValue(&imports)}});
        engine.load(QUrl(QStringLiteral("qrc:/qml/workflowshell.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        imports.openProject(QUrl::fromLocalFile(directory.path()));
        QTRY_VERIFY(!imports.busy());
        QVERIFY(imports.hasProject());
        auto *transfer = qobject_cast<FileTransferState *>(imports.fileTransfer());
        auto *services = findVisualItem(window->contentItem(), QStringLiteral("btn_services"));
        auto *popup = window->findChild<QObject *>(QStringLiteral("popup_services"));
        auto *dialog = window->findChild<QObject *>(QStringLiteral("dlg_sftp_transfer"));
        QVERIFY(transfer && services && popup && dialog);
        QVERIFY(!findVisualItem(window->contentItem(), QStringLiteral("btn_import_sftp")));
        QVERIFY(!popup->property("modal").toBool());
        const QString captureDirectory = qEnvironmentVariable("PMG_QML_SERVICES_CAPTURE_DIR");
        if (!captureDirectory.isEmpty()) {
            QVERIFY(QDir().mkpath(captureDirectory));
            QTest::qWait(100);
            QVERIFY(window->grabWindow().save(captureDirectory + QStringLiteral("/normal.png")));
        }
        // The global entry remains usable from the report step.
        QTRY_VERIFY(workflow.canEnter(4));
        workflow.setCurrentPage(4);
        QTRY_VERIFY(services->isVisible() && services->isEnabled());
        QTest::qWait(50);
        QVERIFY(clickItem(window, services));
        QTRY_VERIFY(popup->property("visible").toBool());
        auto *openSftp = findVisualItem(window->contentItem(), QStringLiteral("btn_service_sftp"));
        QVERIFY(openSftp && openSftp->isEnabled());
        QTRY_VERIFY(itemIsInsideWindow(window, openSftp));
        if (!captureDirectory.isEmpty()) {
            QTest::qWait(100);
            QVERIFY(window->grabWindow().save(captureDirectory + QStringLiteral("/popup.png")));
        }
        QVERIFY(clickItem(window, services));
        QTRY_VERIFY(!popup->property("visible").toBool());
        QVERIFY(clickItem(window, services));
        QTRY_VERIFY(popup->property("visible").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!popup->property("visible").toBool());
        QVERIFY(clickItem(window, services));
        QTRY_VERIFY(popup->property("visible").toBool());
        QVERIFY(clickItem(window, openSftp));
        QTRY_VERIFY(dialog->property("visible").toBool());
        QVERIFY(!popup->property("visible").toBool());
        QCOMPARE(workflow.currentPage(), 4);
        auto *host = findVisualItem(window->contentItem(), QStringLiteral("le_sftp_host"));
        auto *user = findVisualItem(window->contentItem(), QStringLiteral("le_sftp_user"));
        auto *remote = findVisualItem(window->contentItem(), QStringLiteral("le_sftp_remote"));
        auto *local = findVisualItem(window->contentItem(), QStringLiteral("le_sftp_local"));
        auto *start = findVisualItem(window->contentItem(), QStringLiteral("btn_sftp_transfer"));
        auto *unavailable = findVisualItem(window->contentItem(), QStringLiteral("lbl_sftp_unavailable"));
        auto *status = findVisualItem(window->contentItem(), QStringLiteral("lbl_sftp_status"));
        auto *result = findVisualItem(window->contentItem(), QStringLiteral("lbl_sftp_message"));
        auto *badge = findVisualItem(window->contentItem(), QStringLiteral("lbl_services_status"));
        QVERIFY(host && user && remote && local && start && unavailable && status && result && badge);
        QVERIFY(host->setProperty("text", QStringLiteral("bad host")));
        QVERIFY(user->setProperty("text", QStringLiteral("operator")));
        QVERIFY(remote->setProperty("text", QStringLiteral("/files/source.scd")));
        const QString target = source.filePath(QStringLiteral("download.scd"));
        QVERIFY(local->setProperty("text", target));
        QVERIFY(start->isEnabled());
        QVERIFY(clickItem(window, start));
        QTRY_VERIFY(transfer->failed());
        QVERIFY(!transfer->busy());
        QVERIFY(!transfer->message().isEmpty());
        QTRY_COMPARE(status->property("text").toString(), transfer->statusText());
        QTRY_COMPARE(result->property("text").toString(), transfer->message());
        QVERIFY(result->isVisible());
        QTRY_VERIFY(badge->isVisible());
        QCOMPARE(badge->property("text").toString(), QStringLiteral("!"));
        const QString validationError = transfer->message();
        if (!captureDirectory.isEmpty()) {
            QTest::qWait(100);
            QVERIFY(window->grabWindow().save(captureDirectory + QStringLiteral("/detail.png")));
        }
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!dialog->property("visible").toBool());
        workflow.setCurrentPage(0);
        QVERIFY(clickItem(window, services));
        QTRY_VERIFY(popup->property("visible").toBool());
        QVERIFY(clickItem(window, openSftp));
        QTRY_VERIFY(dialog->property("visible").toBool());
        QCOMPARE(host->property("text").toString(), QStringLiteral("bad host"));
        QCOMPARE(user->property("text").toString(), QStringLiteral("operator"));
        QCOMPARE(remote->property("text").toString(), QStringLiteral("/files/source.scd"));
        QCOMPARE(local->property("text").toString(), target);
        QCOMPARE(transfer->message(), validationError);
        QCOMPARE(result->property("text").toString(), validationError);
        QVERIFY(result->isVisible());
        QVERIFY(transfer->failed());
        imports.importCime(QUrl::fromLocalFile(cime));
        QVERIFY(imports.importing());
        QVERIFY(!transfer->canTransfer());
        QVERIFY(!start->isEnabled());
        QVERIFY(!transfer->unavailableReason().isEmpty());
        QVERIFY(unavailable->isVisible());
        QCOMPARE(unavailable->property("text").toString(), transfer->unavailableReason());
        QTRY_VERIFY(!imports.busy());
        QVERIFY2(imports.error().isEmpty(), qPrintable(imports.error()));
        auto *successDialog = window->findChild<QObject *>(QStringLiteral("dlg_workflow_message"));
        QVERIFY(successDialog);
        QTRY_VERIFY(successDialog->property("visible").toBool());
        QCOMPARE(successDialog->property("title").toString(), QStringLiteral("导入成功"));
        QVERIFY(QMetaObject::invokeMethod(successDialog, "close"));
        auto *currentCime = window->findChild<QObject *>(QStringLiteral("lbl_cime_current"));
        QVERIFY(currentCime);
        QTRY_VERIFY(currentCime->property("text").toString().contains(QStringLiteral("points.e")));
        QTRY_VERIFY(transfer->canTransfer() && start->isEnabled());
        QTRY_VERIFY(!unavailable->isVisible());
        QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
        window->resize(820, 600);
        QTest::qWait(100);
        const QRectF windowBounds(QPointF(0, 0), QSizeF(window->size()));
        const QRectF servicesBounds(services->mapToScene(QPointF()), QSizeF(services->width(), services->height()));
        QVERIFY(windowBounds.contains(servicesBounds));
        for (int page = 0; page < workflow.pages().size(); ++page) {
            auto *step = findVisualItem(window->contentItem(), QStringLiteral("btn_page_%1").arg(page));
            QVERIFY(step && step->isVisible());
            const QRectF stepBounds(step->mapToScene(QPointF()), QSizeF(step->width(), step->height()));
            QVERIFY(windowBounds.contains(stepBounds));
            QVERIFY(!stepBounds.intersects(servicesBounds));
        }
        QVERIFY(clickItem(window, services));
        QTRY_VERIFY(popup->property("visible").toBool());
        QVERIFY(windowBounds.contains(popupBounds(popup)));
        QVERIFY(clickItem(window, openSftp));
        QTRY_VERIFY(dialog->property("visible").toBool());
        QVERIFY(windowBounds.contains(popupBounds(dialog)));
        QVERIFY(popupBounds(dialog).top() >= dialog->property("titleBarHeight").toInt());
        auto *viewport = findVisualItem(window->contentItem(), QStringLiteral("view_sftp_fields"));
        QVERIFY(viewport);
        auto *flickable = viewport->property("contentItem").value<QQuickItem *>();
        QVERIFY(flickable);
        QVERIFY(flickable->setProperty("contentY", qMax(0.0, flickable->property("contentHeight").toReal() - flickable->height())));
        QTRY_VERIFY(start->mapToItem(viewport, QPointF()).y() >= 0);
        QTRY_VERIFY(start->mapToItem(viewport, QPointF()).y() + start->height() <= viewport->height());
        if (!captureDirectory.isEmpty()) {
            QTest::qWait(100);
            QVERIFY(window->grabWindow().save(captureDirectory + QStringLiteral("/narrow.png")));
        }
        QCOMPARE(warnings.size(), 0);
    }
    void transferSurvivesDialogCloseAndProtectsSession()
    {
        QTemporaryDir directory;
        QTemporaryDir second;
        QTemporaryDir fakeDirectory;
        QVERIFY(createProject(directory.path(), QStringLiteral("传输测试站"), true, true));
        QVERIFY(createProject(second.path(), QStringLiteral("第二站")));
        const QString program = fakeDirectory.filePath(QStringLiteral("sftp"));
        QVERIFY(QFile::copy(QCoreApplication::applicationFilePath(), program));
        QVERIFY(QFile::setPermissions(program, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        const QByteArray previousPath = qgetenv("PATH");
        const QByteArray previousReady = qgetenv("PMG_QML_SFTP_READY");
        const QByteArray previousMode = qgetenv("PMG_QML_SFTP_MODE");
        auto restoreEnvironment = qScopeGuard([&] {
            qputenv("PATH", previousPath);
            if (previousReady.isNull()) qunsetenv("PMG_QML_SFTP_READY");
            else qputenv("PMG_QML_SFTP_READY", previousReady);
            if (previousMode.isNull()) qunsetenv("PMG_QML_SFTP_MODE");
            else qputenv("PMG_QML_SFTP_MODE", previousMode);
        });
        const QString ready = fakeDirectory.filePath(QStringLiteral("ready"));
        qputenv("PATH", fakeDirectory.path().toLocal8Bit() + QDir::listSeparator().toLatin1() + previousPath);
        qputenv("PMG_QML_SFTP_READY", ready.toLocal8Bit());
        qputenv("PMG_QML_SFTP_MODE", "wait");
        WorkflowState workflow;
        ImportPageState imports;
        QQmlApplicationEngine engine;
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.setInitialProperties({{QStringLiteral("workflow"), QVariant::fromValue(&workflow)},
                                     {QStringLiteral("imports"), QVariant::fromValue(&imports)}});
        engine.load(QUrl(QStringLiteral("qrc:/qml/workflowshell.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        imports.openProject(QUrl::fromLocalFile(directory.path()));
        QTRY_VERIFY(!imports.busy());
        QVERIFY(imports.hasProject());
        auto *transfer = qobject_cast<FileTransferState *>(imports.fileTransfer());
        auto *services = findVisualItem(window->contentItem(), QStringLiteral("btn_services"));
        auto *popup = window->findChild<QObject *>(QStringLiteral("popup_services"));
        auto *dialog = window->findChild<QObject *>(QStringLiteral("dlg_sftp_transfer"));
        QVERIFY(transfer && services && popup && dialog);
        QTest::qWait(50);
        QVERIFY(clickItem(window, services));
        QTRY_VERIFY(popup->property("visible").toBool());
        auto *openSftp = findVisualItem(window->contentItem(), QStringLiteral("btn_service_sftp"));
        QVERIFY(openSftp);
        QVERIFY(clickItem(window, openSftp));
        QTRY_VERIFY(dialog->property("visible").toBool());
        const QString target = fakeDirectory.filePath(QStringLiteral("download.scd"));
        transfer->transfer(QStringLiteral("host"), 22, QStringLiteral("operator"), {},
                           QStringLiteral("/files/source.scd"), target, false);
        QVERIFY(transfer->busy());
        QTRY_VERIFY(QFile::exists(ready)); // The fake process is running, beyond asynchronous preparation.
        auto *cancel = findVisualItem(window->contentItem(), QStringLiteral("btn_sftp_cancel"));
        auto *badge = findVisualItem(window->contentItem(), QStringLiteral("lbl_services_status"));
        QVERIFY(cancel && badge);
        QVERIFY(cancel->isEnabled());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QVERIFY(transfer->busy());
        QVERIFY(badge->isVisible());
        QCOMPARE(badge->property("text").toString(), QStringLiteral("…"));
        imports.closeProject();
        QVERIFY(imports.hasProject());
        QCOMPARE(imports.projectDirectory(), directory.path());
        QVERIFY(!imports.error().isEmpty());
        imports.openProject(QUrl::fromLocalFile(second.path()));
        QCOMPARE(imports.projectDirectory(), directory.path());
        QVERIFY(transfer->busy());
        QVERIFY(!window->close());
        QVERIFY(window->isVisible());
        auto *message = window->findChild<QObject *>(QStringLiteral("dlg_workflow_message"));
        QVERIFY(message && message->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(message, "close"));
        QVERIFY(clickItem(window, services));
        QTRY_VERIFY(popup->property("visible").toBool());
        QVERIFY(clickItem(window, openSftp));
        QTRY_VERIFY(dialog->property("visible").toBool());
        QVERIFY(cancel->isEnabled());
        QVERIFY(clickItem(window, cancel));
        QTRY_VERIFY(!transfer->busy());
        QVERIFY(!transfer->failed());
        QVERIFY(!transfer->message().isEmpty());
        QCOMPARE(transfer->statusText(), QStringLiteral("已取消"));
        QVERIFY(!QFileInfo::exists(target));
        QTRY_VERIFY(transfer->canTransfer());
        imports.openProject(QUrl::fromLocalFile(second.path()));
        QTRY_VERIFY(!imports.busy());
        QCOMPARE(imports.projectDirectory(), second.path());
        QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
        // Opening the next project also starts asynchronous channel/report snapshot reads.
        QTRY_VERIFY(!imports.network()->property("busy").toBool());
        QTRY_VERIFY(!imports.report()->property("busy").toBool());
        QVERIFY(window->close());
        QCOMPARE(warnings.size(), 0);
    }
    void fileTransferStatus_data()
    {
        QTest::addColumn<QString>("mode");
        QTest::addColumn<QString>("expectedStatus");
        QTest::addColumn<bool>("expectedFailed");
        QTest::newRow("successful-download") << QStringLiteral("download") << QStringLiteral("已完成") << false;
        QTest::newRow("process-failure") << QStringLiteral("failure") << QStringLiteral("失败") << true;
        QTest::newRow("missing-client") << QStringLiteral("missing") << QStringLiteral("失败") << true;
        QTest::newRow("invalid-parameters") << QStringLiteral("invalid") << QStringLiteral("失败") << true;
    }
    void fileTransferStatus()
    {
        QFETCH(QString, mode);
        QFETCH(QString, expectedStatus);
        QFETCH(bool, expectedFailed);
        QTemporaryDir directory;
        const QByteArray previousPath = qgetenv("PATH");
        const QByteArray previousMode = qgetenv("PMG_QML_SFTP_MODE");
        auto restoreEnvironment = qScopeGuard([&] {
            qputenv("PATH", previousPath);
            if (previousMode.isNull()) qunsetenv("PMG_QML_SFTP_MODE");
            else qputenv("PMG_QML_SFTP_MODE", previousMode);
        });
        if (mode == QStringLiteral("download") || mode == QStringLiteral("failure")) {
            const QString program = directory.filePath(QStringLiteral("sftp"));
            QVERIFY(QFile::copy(QCoreApplication::applicationFilePath(), program));
            QVERIFY(QFile::setPermissions(program, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
            qputenv("PATH", directory.path().toLocal8Bit() + QDir::listSeparator().toLatin1() + previousPath);
        } else {
            qputenv("PATH", directory.path().toLocal8Bit());
        }
        qputenv("PMG_QML_SFTP_MODE", mode.toUtf8());
        ImportPageState imports;
        auto *transfer = qobject_cast<FileTransferState *>(imports.fileTransfer());
        QVERIFY(transfer);
        QSignalSpy changed(transfer, &FileTransferState::changed);
        QCOMPARE(transfer->statusText(), QStringLiteral("待传输"));
        QVERIFY(!transfer->failed());
        QVERIFY(transfer->canTransfer());
        const QString target = directory.filePath(QStringLiteral("download.scd"));
        // A previous input error must be cleared when a fresh, valid attempt starts.
        transfer->transfer(QStringLiteral("bad host"), 22, QStringLiteral("operator"), {},
                           QStringLiteral("/source"), target, false);
        QVERIFY(transfer->failed());
        QCOMPARE(transfer->statusText(), QStringLiteral("失败"));
        const QString inputError = transfer->message();
        QVERIFY(!inputError.isEmpty());
        transfer->transfer(QStringLiteral("host"), mode == QStringLiteral("invalid") ? 0 : 22,
                           QStringLiteral("operator"), {}, QStringLiteral("/source"), target, false);
        if (mode == QStringLiteral("download") || mode == QStringLiteral("failure")) {
            QVERIFY(transfer->busy());
            QVERIFY(!transfer->failed());
            QCOMPARE(transfer->statusText(), QStringLiteral("传输中"));
            QVERIFY(transfer->message() != inputError);
        }
        QTRY_VERIFY(!transfer->busy());
        QCOMPARE(transfer->statusText(), expectedStatus);
        QCOMPARE(transfer->failed(), expectedFailed);
        QVERIFY(!transfer->message().isEmpty());
        QVERIFY(transfer->canTransfer());
        QVERIFY(changed.size() >= 2);
        if (mode == QStringLiteral("download")) {
            QFile output(target);
            QVERIFY(output.open(QIODevice::ReadOnly));
            QCOMPARE(output.readAll(), QByteArray("remote source"));
        } else {
            QVERIFY(!QFileInfo::exists(target));
        }
        if (mode == QStringLiteral("missing"))
            QVERIFY(transfer->message().contains(QStringLiteral("未找到系统 OpenSSH sftp")));
    }
    void reportExportBlocksFileTransfer()
    {
        QTemporaryDir directory;
        QTemporaryDir output;
        QVERIFY(createProject(directory.path(), QStringLiteral("报告传输互斥测试站"), true, true));
        QVERIFY(executeSql(directory.path(), QStringLiteral(
            "UPDATE point_mapping SET check_status='PASS',last_test_time='2026-10-09 12:00:00',"
            "test_value_sent='合',test_value_recv='合',acceptor_name='本地操作员',channel_results='远动机 1' "
            "WHERE scd_point_id IS NOT NULL")));
        ImportPageState imports;
        imports.openProject(QUrl::fromLocalFile(directory.path()));
        QTRY_VERIFY(!imports.busy());
        QVERIFY(imports.hasProject());
        auto *report = qobject_cast<ReportPageState *>(imports.report());
        auto *transfer = qobject_cast<FileTransferState *>(imports.fileTransfer());
        QVERIFY(report && transfer);
        report->refresh();
        QTRY_VERIFY(report->canExport());
        QVERIFY(transfer->canTransfer());
        QSignalSpy changed(transfer, &FileTransferState::changed);
        const QString path = output.filePath(QStringLiteral("report.xlsx"));
        report->exportReport(QUrl::fromLocalFile(path));
        QVERIFY(report->exporting());
        QVERIFY(!transfer->canTransfer());
        QVERIFY(transfer->unavailableReason().contains(QStringLiteral("报告")));
        QVERIFY(transfer->unavailableReason().contains(QStringLiteral("封存导出")));
        const int changedWhileExporting = changed.size();
        QVERIFY(changedWhileExporting > 0);
        transfer->transfer(QStringLiteral("host"), 22, QStringLiteral("operator"), {},
                           QStringLiteral("/source"), output.filePath(QStringLiteral("download.scd")), false);
        QVERIFY(!transfer->busy());
        QCOMPARE(transfer->message(), transfer->unavailableReason());
        QTRY_VERIFY(!report->exporting());
        QVERIFY2(QFileInfo::exists(path), qPrintable(report->message()));
        QVERIFY(QFileInfo::exists(path + QStringLiteral(".sha256.json")));
        QVERIFY(transfer->canTransfer());
        QVERIFY(transfer->unavailableReason().isEmpty());
        QVERIFY(changed.size() > changedWhileExporting);
    }
    void readOnlyProjectOverview()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        QVERIFY(createProject(directory.path()));
        QFile database(directory.filePath(QStringLiteral("project.db")));
        QVERIFY(database.open(QIODevice::ReadOnly));
        const auto before = database.readAll();
        database.close();
        const auto connections = QSqlDatabase::connectionNames();
        const auto result = ProjectOverviewReader::read(directory.path());
        QVERIFY2(result.isValid(), qPrintable(result.error));
        QCOMPARE(result.name, QStringLiteral("测试站"));
        QCOMPARE(result.files.size(), 1);
        QCOMPARE(result.files.first().value(QStringLiteral("version")).toString(), QStringLiteral("2"));
        QCOMPARE(result.counts.value(2).value(QStringLiteral("遥信")), 2);
        QCOMPARE(result.counts.value(2).value(QStringLiteral("遥测")), 1);
        QCOMPARE(QSqlDatabase::connectionNames(), connections);
        QVERIFY(database.open(QIODevice::ReadOnly));
        QCOMPARE(database.readAll(), before);
    }
    void invalidProject_data()
    {
        QTest::addColumn<QString>("mutation");
        QTest::newRow("empty-project") << QStringLiteral("DELETE FROM project");
        QTest::newRow("missing-files-table") << QStringLiteral("DROP TABLE project_file");
        QTest::newRow("missing-points-table") << QStringLiteral("DROP TABLE rcd_point");
        QTest::newRow("duplicate-current-file") << QStringLiteral("UPDATE project_file SET is_current=1");
    }
    void invalidProject()
    {
        QFETCH(QString, mutation);
        QTemporaryDir directory;
        QVERIFY(createProject(directory.path()));
        QVERIFY(executeSql(directory.path(), mutation));
        const auto result = ProjectOverviewReader::read(directory.path());
        QVERIFY(!result.isValid());
        QVERIFY(!result.error.isEmpty());
    }
    void missingAndCorruptDatabase()
    {
        QTemporaryDir directory;
        QVERIFY(!ProjectOverviewReader::read(directory.path()).isValid());
        QVERIFY(!QFile::exists(directory.filePath(QStringLiteral("project.db"))));
        QFile corrupt(directory.filePath(QStringLiteral("project.db")));
        QVERIFY(corrupt.open(QIODevice::WriteOnly));
        corrupt.write("not a database");
        corrupt.close();
        QVERIFY(!ProjectOverviewReader::read(directory.path()).isValid());
        QVERIFY(!ProjectOverviewReader::read(QString()).isValid());
    }
    void projectWithoutImportsAndMultipleProjects()
    {
        QTemporaryDir directory;
        QVERIFY(createProject(directory.path()));
        QVERIFY(executeSql(directory.path(), QStringLiteral("DELETE FROM project_file")));
        const auto empty = ProjectOverviewReader::read(directory.path());
        QVERIFY2(empty.isValid(), qPrintable(empty.error));
        QVERIFY(empty.files.isEmpty());
        // A malformed external database can lack the single-project CHECK constraint.
        QVERIFY(executeSql(directory.path(), QStringLiteral("PRAGMA foreign_keys=OFF")));
        QVERIFY(executeSql(directory.path(), QStringLiteral("DROP TABLE project")));
        QVERIFY(executeSql(directory.path(), QStringLiteral("CREATE TABLE project(id INTEGER,name TEXT,point_match_mode TEXT)")));
        QVERIFY(executeSql(directory.path(), QStringLiteral("INSERT INTO project VALUES(1,'one','station_remote_check'),(2,'two','station_remote_check')")));
        const auto multiple = ProjectOverviewReader::read(directory.path());
        QVERIFY(!multiple.isValid());
        QVERIFY(!multiple.error.isEmpty());
    }
    void projectSessionLifecycle()
    {
        QTemporaryDir first;
        QTemporaryDir second;
        QTemporaryDir missing;
        QVERIFY(createProject(first.path()));
        QVERIFY(createProject(second.path(), QStringLiteral("第二站")));
        ImportPageState state;
        QCOMPARE(state.files().size(), 4);
        for (const auto &file : state.files())
            QVERIFY(file.toMap().value(QStringLiteral("counts")).toMap().isEmpty());
        state.openProject(QUrl::fromLocalFile(first.path()));
        QVERIFY(state.busy());
        QTRY_VERIFY(!state.busy());
        QVERIFY(state.hasProject());
        QCOMPARE(state.files().at(1).toMap().value(QStringLiteral("fileName")).toString(), QStringLiteral("当前.rcd"));
        const auto counts = state.files().at(1).toMap().value(QStringLiteral("counts")).toMap();
        QCOMPARE(counts.value(QStringLiteral("遥信")).toInt(), 2);
        QCOMPARE(counts.value(QStringLiteral("遥测")).toInt(), 1);
        QCOMPARE(counts.value(QStringLiteral("遥控")).toInt(), 0);
        QCOMPARE(counts.value(QStringLiteral("遥调")).toInt(), 0);
        state.openProject(QUrl::fromLocalFile(missing.path()));
        QTRY_VERIFY(!state.busy());
        QVERIFY(!state.error().isEmpty());
        QCOMPARE(state.projectName(), QStringLiteral("测试站"));
        QCOMPARE(state.files().at(1).toMap().value(QStringLiteral("counts")).toMap(), counts);
        state.openProject(QUrl(QStringLiteral("https://example.com/project")));
        QVERIFY(!state.busy());
        QCOMPARE(state.projectName(), QStringLiteral("测试站"));
        state.openProject(QUrl::fromLocalFile(second.path()));
        QTRY_VERIFY(!state.busy());
        QCOMPARE(state.projectName(), QStringLiteral("第二站"));
        QVERIFY(state.error().isEmpty());
        state.refresh();
        state.closeProject();
        QTRY_VERIFY(!state.busy());
        QVERIFY(!state.hasProject());
        QVERIFY(!state.files().at(1).toMap().value(QStringLiteral("loaded")).toBool());
        QVERIFY(state.files().at(1).toMap().value(QStringLiteral("counts")).toMap().isEmpty());
        state.openProject(QUrl::fromLocalFile(first.path()));
        QTRY_VERIFY(!state.busy());
        QCOMPARE(state.projectName(), QStringLiteral("测试站"));
        const auto connections = QSqlDatabase::connectionNames();
        {
            ImportPageState closing;
            closing.openProject(QUrl::fromLocalFile(second.path()));
        }
        QCOMPARE(QSqlDatabase::connectionNames(), connections);
    }
    void cimeImportCommitAndReplace()
    {
        QTemporaryDir directory;
        QTemporaryDir source;
        QVERIFY(createProject(directory.path(), QStringLiteral("测试站"), true));
        const QString path = source.filePath(QStringLiteral("points.e"));
        QVERIFY(writeFile(path, cimeContent()));
        const auto first = CimeImportTask::run(directory.path(), path);
        QVERIFY2(first.committed, qPrintable(first.error));
        QCOMPARE(first.saved, 2);
        const auto overview = ProjectOverviewReader::read(directory.path());
        QVERIFY(overview.isValid());
        QCOMPARE(overview.counts.value(3).value(QStringLiteral("遥信")), 1);
        QCOMPARE(overview.counts.value(3).value(QStringLiteral("遥测")), 1);
        const auto firstFile = currentCime(overview);
        QCOMPARE(firstFile.value(QStringLiteral("version")).toString(), QStringLiteral("1"));
        QFile snapshot(firstFile.value(QStringLiteral("file_path")).toString());
        QVERIFY(snapshot.open(QIODevice::ReadOnly));
        QCOMPARE(snapshot.readAll(), cimeContent());
        snapshot.close();
        const auto second = CimeImportTask::run(directory.path(), path);
        QVERIFY2(second.committed, qPrintable(second.error));
        const auto replacement = ProjectOverviewReader::read(directory.path());
        QCOMPARE(currentCime(replacement).value(QStringLiteral("version")).toString(), QStringLiteral("2"));
        QCOMPARE(replacement.counts.value(3), overview.counts.value(3));
        QVERIFY(QFile::exists(snapshot.fileName()));
        QCOMPARE(QDir(directory.filePath(QStringLiteral("files/cime"))).entryList(QDir::Dirs | QDir::NoDotAndDotDot).size(), 2);
    }
    void cimeImportRollback_data()
    {
        QTest::addColumn<QString>("failure");
        QTest::newRow("invalid-content") << QStringLiteral("invalid");
        QTest::newRow("no-points") << QStringLiteral("empty");
        QTest::newRow("write-error") << QStringLiteral("points");
        QTest::newRow("registration-error") << QStringLiteral("registration");
        QTest::newRow("missing-source") << QStringLiteral("missing");
    }
    void cimeImportRollback()
    {
        QFETCH(QString, failure);
        QTemporaryDir directory;
        QTemporaryDir source;
        QVERIFY(createProject(directory.path(), QStringLiteral("测试站"), true));
        const QString path = source.filePath(QStringLiteral("points.e"));
        QVERIFY(writeFile(path, cimeContent()));
        QVERIFY(CimeImportTask::run(directory.path(), path).committed);
        const auto original = ProjectOverviewReader::read(directory.path());
        if (failure == QStringLiteral("invalid")) QVERIFY(writeFile(path, "invalid data"));
        if (failure == QStringLiteral("empty")) QVERIFY(writeFile(path, "<Substation::SB>\n# 1 station Station /Station\n</Substation::SB>\n"));
        if (failure == QStringLiteral("missing")) QVERIFY(QFile::remove(path));
        if (failure == QStringLiteral("points"))
            QVERIFY(executeSql(directory.path(), QStringLiteral("CREATE TRIGGER fail_write BEFORE INSERT ON cime_records BEGIN SELECT RAISE(ABORT,'injected write failure'); END")));
        if (failure == QStringLiteral("registration"))
            QVERIFY(executeSql(directory.path(), QStringLiteral("CREATE TRIGGER fail_register BEFORE INSERT ON project_file BEGIN SELECT RAISE(ABORT,'injected registration failure'); END")));
        const auto failed = CimeImportTask::run(directory.path(), path);
        QVERIFY(!failed.committed);
        QVERIFY(!failed.error.isEmpty());
        const auto after = ProjectOverviewReader::read(directory.path());
        QCOMPARE(currentCime(after), currentCime(original));
        QCOMPARE(after.counts, original.counts);
        QCOMPARE(QDir(directory.filePath(QStringLiteral("files/cime"))).entryList(QDir::Dirs | QDir::NoDotAndDotDot).size(), 1);
    }
    void cimeImportGuardsAndSession()
    {
        QTemporaryDir directory;
        QTemporaryDir withoutScd;
        QTemporaryDir source;
        QVERIFY(createProject(directory.path(), QStringLiteral("测试站"), true));
        QVERIFY(createProject(withoutScd.path()));
        const QString path = source.filePath(QStringLiteral("points.e"));
        QVERIFY(writeFile(path, cimeContent()));
        QVERIFY(!CimeImportTask::run(withoutScd.path(), path).committed);
        QLockFile lock(directory.filePath(QStringLiteral(".qmlimport.lock")));
        QVERIFY(lock.tryLock(0));
        QVERIFY(!CimeImportTask::run(directory.path(), path).committed);
        lock.unlock();
        ImportPageState state;
        QSignalSpy importSuccess(&state, &ImportPageState::importSucceeded);
        state.importCime(QUrl::fromLocalFile(path));
        QVERIFY(!state.busy());
        QVERIFY(!state.error().isEmpty());
        QCOMPARE(importSuccess.size(), 0);
        state.openProject(QUrl::fromLocalFile(directory.path()));
        QTRY_VERIFY(!state.busy());
        QVERIFY(state.canImportCime());
        state.importCime(QUrl::fromLocalFile(path));
        QVERIFY(state.importing());
        state.closeProject();
        state.openProject(QUrl::fromLocalFile(withoutScd.path()));
        state.importCime(QUrl::fromLocalFile(path));
        QCOMPARE(state.projectDirectory(), directory.path());
        QTRY_VERIFY(!state.busy());
        QVERIFY(!state.importing());
        QVERIFY2(state.error().isEmpty(), qPrintable(state.error()));
        QCOMPARE(importSuccess.size(), 1);
        QVERIFY(state.status().contains(QStringLiteral("CIME 导入成功")));
        QCOMPARE(state.importFolder(), QUrl::fromLocalFile(source.path()));
        QVERIFY(state.files().at(3).toMap().value(QStringLiteral("loaded")).toBool());
        QCOMPARE(state.files().at(3).toMap().value(QStringLiteral("version")).toString(), QStringLiteral("1"));
        const auto oldFiles = state.files();
        state.importCime(QUrl::fromLocalFile(source.filePath(QStringLiteral("missing.e"))));
        QTRY_VERIFY(!state.busy());
        QVERIFY(!state.error().isEmpty());
        QCOMPARE(state.files(), oldFiles);
        QCOMPARE(importSuccess.size(), 1);
        const auto connections = QSqlDatabase::connectionNames();
        {
            ImportPageState finishing;
            finishing.openProject(QUrl::fromLocalFile(directory.path()));
            QTRY_VERIFY(!finishing.busy());
            finishing.importCime(QUrl::fromLocalFile(path));
            QVERIFY(finishing.importing());
        }
        QCOMPARE(QSqlDatabase::connectionNames(), connections);
        QCOMPARE(currentCime(ProjectOverviewReader::read(directory.path())).value(QStringLiteral("version")).toString(), QStringLiteral("2"));
    }
    void fileContentReaderAndFilters()
    {
        QTemporaryDir directory;
        QVERIFY(createProject(directory.path(), QStringLiteral("点位工程"), true));
        QVERIFY(executeSql(directory.path(), "INSERT INTO ied(id,name) VALUES(1,'IED_A'),(2,'IED_B'),(3,'EMPTY')"));
        QVERIFY(executeSql(directory.path(), "INSERT INTO scd_point(project_id,ied_id,ied_name,point_type,reference,description) VALUES(1,1,'IED_A',1,'IED_A/Alarm.stVal','报警'),(1,2,'IED_B',2,'IED_B/Voltage.mag','电压')"));
        QVERIFY(executeSql(directory.path(), "UPDATE rcd_point SET name='Alarm',reference='IED_A/Alarm.stVal',negative=1 WHERE id=1"));
        QVERIFY(executeSql(directory.path(), "INSERT INTO rcd_merged_member(project_id,rcd_point_id,sequence_no,reference,is_selected) VALUES(1,1,1,'IED_A/member.stVal',1)"));
        QVERIFY(executeSql(directory.path(), "INSERT INTO project_file(file_type,version,file_name,file_path) VALUES(3,'1','model.e','/missing/model.e'),(4,'1','points.xlsx','/missing/points.xlsx')"));
        QVERIFY(executeSql(directory.path(), "INSERT INTO master_point(project_id,master_point_no,name,point_type,ioa,asdu,ratio) VALUES(1,10,'电压',2,100,1,2.5)"));
        QVERIFY(executeSql(directory.path(), "INSERT INTO cime_records(cime_type,mrid,name,path_name,file_md5) VALUES('Substation','station','测试站','/station','hash')"));
        const auto connections = QSqlDatabase::connectionNames();
        const auto scd = FileContentReader::read(directory.path(), 1);
        QVERIFY2(scd.error.isEmpty(), qPrintable(scd.error));
        QCOMPARE(scd.rows.size(), 2); QCOMPARE(scd.ieds.size(), 3);
        QCOMPARE(scd.rows.first().cells.at(2), QStringLiteral("IED_A/Alarm.stVal"));
        FileContentModel model;
        model.replace(scd.rows);
        model.filter(" voltage ", QStringLiteral("遥测"), "IED_B");
        QCOMPARE(model.rowCount(), 1);
        model.filter("Voltage", QStringLiteral("遥信"), "IED_B");
        QCOMPARE(model.rowCount(), 0);
        model.filter("", "", "EMPTY"); QCOMPARE(model.rowCount(), 0);
        model.filter("", "", ""); QCOMPARE(model.rowCount(), 2);
        QVERIFY(!model.data(model.index(99), Qt::UserRole + 1).isValid());
        const auto rcd = FileContentReader::read(directory.path(), 2);
        QVERIFY2(rcd.error.isEmpty(), qPrintable(rcd.error));
        QCOMPARE(rcd.rows.size(), 3);
        QCOMPARE(rcd.rows.first().cells.at(6), QStringLiteral("是"));
        QVERIFY(rcd.rows.first().details.contains("IED_A/member.stVal"));
        const auto master = FileContentReader::read(directory.path(), 4);
        QVERIFY2(master.error.isEmpty(), qPrintable(master.error));
        QCOMPARE(master.rows.size(), 1); QCOMPARE(master.rows.first().cells.at(5), QStringLiteral("2.5"));
        const auto cime = FileContentReader::read(directory.path(), 3);
        QVERIFY2(cime.error.isEmpty(), qPrintable(cime.error));
        QCOMPARE(cime.rows.size(), 1); QCOMPARE(cime.rows.first().type, QStringLiteral("Substation"));
        QVERIFY(executeSql(directory.path(), "DELETE FROM master_point"));
        const auto empty = FileContentReader::read(directory.path(), 4);
        QVERIFY(empty.error.isEmpty()); QVERIFY(empty.rows.isEmpty());
        QVERIFY(!FileContentReader::read(directory.path(), 0).error.isEmpty());
        QVERIFY(!FileContentReader::read(directory.filePath("missing"), 1).error.isEmpty());
        QVERIFY(!QFileInfo::exists(directory.filePath("missing/project.db")));
        QVERIFY(executeSql(directory.path(), "UPDATE project_file SET is_current=0 WHERE file_type=4"));
        QVERIFY(!FileContentReader::read(directory.path(), 4).error.isEmpty());
        QVERIFY(executeSql(directory.path(), "UPDATE project_file SET is_current=1 WHERE file_type=2"));
        QVERIFY(!FileContentReader::read(directory.path(), 2).error.isEmpty());
        QVERIFY(executeSql(directory.path(), "DROP TABLE scd_point"));
        const auto broken = FileContentReader::read(directory.path(), 1);
        QVERIFY(!broken.error.isEmpty()); QVERIFY(broken.rows.isEmpty()); QVERIFY(broken.ieds.isEmpty());
        QCOMPARE(QSqlDatabase::connectionNames(), connections);
    }
    void fileContentRequestLifecycle()
    {
        QTemporaryDir directory;
        QVERIFY(createProject(directory.path(), QStringLiteral("测试站"), true));
        ImportPageState imports;
        auto *content = qobject_cast<FileContentState *>(imports.fileContent());
        QVERIFY(content);
        content->openFile(2); QVERIFY(!content->error().isEmpty());
        imports.openProject(QUrl::fromLocalFile(directory.path()));
        QTRY_VERIFY(!imports.busy()); QVERIFY(imports.hasProject());
        content->openFile(1);
        content->openFile(2);
        QTRY_VERIFY(!content->loading());
        QVERIFY2(content->error().isEmpty(), qPrintable(content->error()));
        QCOMPARE(content->total(), 3);
        QCOMPARE(content->headers().first(), QStringLiteral("点号"));
        content->openFile(2);
        content->clear();
        QTest::qWait(100);
        QVERIFY(!content->loading()); QCOMPARE(content->total(), 0);
        content->openFile(2);
        imports.closeProject();
        QTest::qWait(100);
        QVERIFY(!content->loading()); QCOMPARE(content->total(), 0);
        QVERIFY(content->headers().isEmpty());
    }
    void communicationStatusFollowsPage()
    {
        QTemporaryDir directory;
        QVERIFY(createProject(directory.path()));
        WorkflowState state;
        ImportPageState imports;
        QQmlApplicationEngine engine;
        engine.setInitialProperties({{"workflow", QVariant::fromValue(&state)},
                                     {"imports", QVariant::fromValue(&imports)}});
        engine.load(QUrl(QStringLiteral("qrc:/qml/workflowshell.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        imports.openProject(QUrl::fromLocalFile(directory.path()));
        QTRY_VERIFY(!imports.busy());
        QVERIFY(imports.hasProject());
        // Exercise presentation independently of workflow prerequisite validation.
        auto *binding = window->findChild<QObject *>(QStringLiteral("binding_workflow_navigation"));
        QVERIFY(binding && binding->setProperty("when", false));
        WorkflowPrerequisites prerequisites;
        prerequisites.hasProject = true;
        prerequisites.mode = ProjectMode::kStationRemoteCheck;
        prerequisites.fileTypes = {1, 2, 4};
        prerequisites.reportAvailable = true;
        state.setNavigation(prerequisites.navigation());
        auto *statusBar = findVisualItem(window->contentItem(), QStringLiteral("bar_workflow_status"));
        auto *communication = findVisualItem(window->contentItem(), QStringLiteral("lbl_workflow_communication"));
        auto *taskStatus = findVisualItem(window->contentItem(), QStringLiteral("lbl_workflow_task_status"));
        QVERIFY(statusBar && communication && taskStatus);
        QVERIFY(!communication->property("text").toString().isEmpty());
        for (int page : {4, 0, 1, 4, 1, 0}) {
            state.setCurrentPage(page);
            QCOMPARE(state.currentPage(), page);
            QTRY_VERIFY(statusBar->isVisible());
            QTRY_VERIFY(taskStatus->isVisible());
            QTRY_COMPARE(communication->isVisible(), page == 4);
        }
    }
    void windowTitleFollowsActiveProject()
    {
        WorkflowState state;
        ImportPageState imports;
        QQmlApplicationEngine engine;
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.setInitialProperties({{QStringLiteral("workflow"), QVariant::fromValue(&state)},
                                     {QStringLiteral("imports"), QVariant::fromValue(&imports)}});
        engine.load(QUrl(QStringLiteral("qrc:/qml/workflowshell.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        auto *label = window->findChild<QObject *>(QStringLiteral("lbl_window_title"));
        QVERIFY(label);
        QCOMPARE(window->title(), QStringLiteral("自动对点向导"));
        for (const auto &mode : {ProjectMode::kStationRemoteCheck, ProjectMode::kMasterStationSimulation,
                                ProjectMode::kMasterStationPointMatch, ProjectMode::kSequenceForwarding}) {
            QTemporaryDir directory;
            const QString name = QStringLiteral("工程-") + QString::fromUtf8(mode);
            QVERIFY(createProject(directory.path(), name));
            QVERIFY(executeSql(directory.path(), QStringLiteral("UPDATE project SET point_match_mode='%1'").arg(QString::fromUtf8(mode))));
            imports.openProject(QUrl::fromLocalFile(directory.path()));
            QTRY_VERIFY(!imports.busy());
            QVERIFY(imports.hasProject());
            const QString expected = QStringLiteral("自动对点向导 — %1 【%2】")
                .arg(name, ProjectMode::displayName(QString::fromUtf8(mode)));
            QTRY_COMPARE(window->title(), expected);
            QCOMPARE(label->property("text").toString(), expected);
            // Failed switches must retain the current project's title.
            imports.openProject(QUrl::fromLocalFile(directory.filePath(QStringLiteral("missing"))));
            QTRY_VERIFY(!imports.busy());
            QVERIFY(!imports.error().isEmpty());
            QCOMPARE(window->title(), expected);
        }
        imports.closeProject();
        QTRY_COMPARE(window->title(), QStringLiteral("自动对点向导"));
        QCOMPARE(label->property("text").toString(), window->title());
        QCOMPARE(warnings.size(), 0);
    }
    void windowControls()
    {
        WorkflowState state;
        ImportPageState imports;
        QQmlApplicationEngine engine;
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.setInitialProperties({{QStringLiteral("workflow"), QVariant::fromValue(&state)},
                                     {QStringLiteral("imports"), QVariant::fromValue(&imports)}});
        engine.load(QUrl(QStringLiteral("qrc:/qml/workflowshell.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(window->property("customChrome").toBool());
        QVERIFY(window->flags().testFlag(Qt::FramelessWindowHint));
        const auto find = [](auto &&self, QQuickItem *item, const QString &name) -> QQuickItem * {
            if (item->objectName() == name) return item;
            for (auto *child : item->childItems()) if (auto *found = self(self, child, name)) return found;
            return nullptr;
        };
        auto *maximize = find(find, window->contentItem(), QStringLiteral("btn_window_maximize"));
        auto *minimize = find(find, window->contentItem(), QStringLiteral("btn_window_minimize"));
        auto *drag = find(find, window->contentItem(), QStringLiteral("area_window_drag"));
        auto *close = find(find, window->contentItem(), QStringLiteral("btn_window_close"));
        QVERIFY(maximize && minimize && drag && close);
        QVERIFY(drag->isEnabled());
        const auto click = [window](QQuickItem *item) {
            QTest::qWait(50);
            QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                              item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint());
        };
        const auto maximized = [window] {
            return window->visibility() == QWindow::Maximized
                || (QGuiApplication::platformName() == QStringLiteral("windows")
                    && window->visibility() == QWindow::FullScreen);
        };
        click(maximize); QTRY_VERIFY(maximized());
        QTRY_COMPARE(maximize->property("text").toString(), QStringLiteral("还原"));
        click(maximize); QTRY_COMPARE(window->visibility(), QWindow::Windowed);
        QTRY_COMPARE(maximize->property("text").toString(), QStringLiteral("最大化"));
#ifdef Q_OS_WIN
        // Qt can report a maximized frameless window as FullScreen on Windows.
        window->showFullScreen();
        QTRY_COMPARE(window->visibility(), QWindow::FullScreen);
        QTRY_COMPARE(maximize->property("text").toString(), QStringLiteral("还原"));
        click(maximize); QTRY_COMPARE(window->visibility(), QWindow::Windowed);
        if (QGuiApplication::platformName() == QStringLiteral("windows")) {
            QVERIFY(QTest::qWaitForWindowExposed(window));
            const auto nativeClick = [window](QQuickItem *item) {
                const HWND hwnd = reinterpret_cast<HWND>(window->winId());
                const QPointF logical = item->mapToScene(QPointF(item->width() / 2, item->height() / 2));
                const QPoint client = (logical * window->devicePixelRatio()).toPoint();
                POINT screen{client.x(), client.y()};
                if (!ClientToScreen(hwnd, &screen)) return false;
                if (SendMessageW(hwnd, WM_NCHITTEST, 0, MAKELPARAM(screen.x, screen.y)) != HTCLIENT)
                    return false;
                const LPARAM position = MAKELPARAM(client.x(), client.y());
                SendMessageW(hwnd, WM_MOUSEMOVE, 0, position);
                SendMessageW(hwnd, WM_LBUTTONDOWN, MK_LBUTTON, position);
                SendMessageW(hwnd, WM_LBUTTONUP, 0, position);
                return true;
            };
            QVERIFY(nativeClick(maximize));
            QTRY_VERIFY(maximized());
            QTRY_COMPARE(maximize->property("text").toString(), QStringLiteral("还原"));
            QTest::qWait(50);
            QVERIFY(nativeClick(maximize));
            QTRY_COMPARE(window->visibility(), QWindow::Windowed);
        }
#endif
        QTest::mouseDClick(window, Qt::LeftButton, Qt::NoModifier, drag->mapToScene(QPointF(80, 23)).toPoint());
        QTRY_VERIFY(maximized());
        click(maximize); QTRY_COMPARE(window->visibility(), QWindow::Windowed);
        click(minimize); QTRY_COMPARE(window->visibility(), QWindow::Minimized);
        window->showNormal(); QTRY_COMPARE(window->visibility(), QWindow::Windowed);
        click(close); QTRY_VERIFY(!window->isVisible());
        QCOMPARE(warnings.size(), 0);
    }
    void windowChromeTracksWindowGeometry()
    {
        WorkflowState state;
        ImportPageState imports;
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        QVERIFY(createProject(directory.path()));
        imports.openProject(QUrl::fromLocalFile(directory.path()));
        QTRY_VERIFY(!imports.busy());
        QVERIFY(imports.hasProject());
        QQmlApplicationEngine engine;
        engine.setInitialProperties({{QStringLiteral("workflow"), QVariant::fromValue(&state)},
                                     {QStringLiteral("imports"), QVariant::fromValue(&imports)}});
        engine.load(QUrl(QStringLiteral("qrc:/qml/workflowshell.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QCOMPARE(window->size(), QSize(1440, 900));
        QCOMPARE(window->minimumSize(), QSize(1440, 900));
        auto *titleBar = window->findChild<QQuickItem *>(QStringLiteral("frm_window_titlebar"));
        QVERIFY(titleBar);
        if (!window->property("customChrome").toBool()) return;
        for (const QSize size : {QSize(1440, 900), QSize(1800, 1000), QSize(1600, 900)}) {
            window->resize(size);
            QTRY_COMPARE(window->size(), size);
            QTRY_COMPARE(titleBar->mapToScene(QPointF()), QPointF(0, 0));
            QTRY_COMPARE(titleBar->width(), qreal(size.width()));
        }
    }
    void qmlBindingsAndLifetime()
    {
        WorkflowState state;
        QTemporaryDir directory;
        QTemporaryDir source;
        const QString cime = source.filePath(QStringLiteral("points.e"));
        QVERIFY(writeFile(cime, cimeContent()));
        QVERIFY(createProject(directory.path(), QStringLiteral("测试站"), true, true));
        QVERIFY(prepareCompletedStation(directory.path()));
        for (int cycle = 0; cycle < 2; ++cycle) {
            ImportPageState imports;
            QQmlApplicationEngine engine;
            QSignalSpy warnings(&engine, &QQmlEngine::warnings);
            engine.setInitialProperties({{QStringLiteral("workflow"), QVariant::fromValue(&state)},
                                         {QStringLiteral("imports"), QVariant::fromValue(&imports)}});
            engine.load(QUrl(QStringLiteral("qrc:/qml/workflowshell.qml")));
            QVERIFY(!engine.rootObjects().isEmpty());
            auto *root = engine.rootObjects().first();
            auto *title = root->findChild<QObject *>(QStringLiteral("lbl_page_title"));
            QVERIFY(title);
            auto *window = qobject_cast<QQuickWindow *>(root);
            QVERIFY(window);
            // Repeater delegates belong to the visual tree, not necessarily the QObject tree.
            const auto findItem = [](auto &&self, QQuickItem *item, const QString &name) -> QQuickItem * {
                if (item->objectName() == name)
                    return item;
                for (auto *child : item->childItems()) {
                    if (auto *found = self(self, child, name))
                        return found;
                }
                return nullptr;
            };
            auto *importButton = findItem(findItem, window->contentItem(), QStringLiteral("btn_page_0"));
            QVERIFY(importButton);
            auto *projectManager = root->findChild<QObject *>(QStringLiteral("dlg_project_manager"));
            QVERIFY(projectManager);
            auto *blockingProgress = root->findChild<QObject *>(QStringLiteral("overlay_blocking_progress"));
            QVERIFY(blockingProgress);
            QVERIFY(!blockingProgress->property("visible").toBool());
            QTRY_VERIFY(projectManager->property("visible").toBool());
            QVERIFY(!importButton->isVisible());
            QVERIFY(window->flags().testFlag(Qt::FramelessWindowHint));
            auto *maximize = findItem(findItem, window->contentItem(), QStringLiteral("btn_window_maximize"));
            auto *minimize = findItem(findItem, window->contentItem(), QStringLiteral("btn_window_minimize"));
            auto *closeControl = findItem(findItem, window->contentItem(), QStringLiteral("btn_window_close"));
            auto *dragArea = findItem(findItem, window->contentItem(), QStringLiteral("area_window_drag"));
            QVERIFY(maximize && minimize && closeControl && dragArea);
            auto *chrome = root->findChild<QuickWindowChrome *>(QStringLiteral("adapter_window_chrome"));
            QVERIFY(chrome);
            QCOMPARE(chrome->cornerRadius(), 12);
            const auto clickControl = [window](QQuickItem *item) {
                QTest::qWait(50); // Allow layout to follow the window-state transition.
                QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                                  item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint());
            };
            // A modal startup page must not swallow the window controls.
            clickControl(maximize);
            QTRY_COMPARE(window->visibility(), QWindow::Maximized);
            clickControl(maximize);
            QTRY_COMPARE(window->visibility(), QWindow::Windowed);
            QTest::mouseDClick(window, Qt::LeftButton, Qt::NoModifier,
                              dragArea->mapToScene(QPointF(80, 23)).toPoint());
            QTRY_COMPARE(window->visibility(), QWindow::Maximized);
            clickControl(maximize);
            QTRY_COMPARE(window->visibility(), QWindow::Windowed);
            clickControl(minimize);
            QTRY_COMPARE(window->visibility(), QWindow::Minimized);
            window->showNormal();
            QTRY_COMPARE(window->visibility(), QWindow::Windowed);
            QVERIFY(projectManager->property("visible").toBool());
            clickControl(closeControl);
            QTRY_VERIFY(!window->isVisible());
            window->showNormal();
            QTRY_VERIFY(window->isVisible());
            imports.openProject(QUrl::fromLocalFile(directory.path()));
            QTRY_VERIFY(!imports.busy());
            QVERIFY(imports.hasProject());
            QTRY_VERIFY(!projectManager->property("visible").toBool());
            QTRY_VERIFY2(state.canEnter(4), qPrintable(state.blockedReason(4)));
            state.setCurrentPage(4);
            QTRY_VERIFY(importButton->isVisible() && importButton->isEnabled());
            clickControl(importButton); // Wait for startup-popup/window layout transitions before hit testing.
            QTRY_COMPARE(state.currentPage(), 0);
            imports.openProject(QUrl::fromLocalFile(directory.path()));
            QTRY_VERIFY(!imports.busy());
            QVERIFY(imports.hasProject());
            QCoreApplication::processEvents();
            state.setCurrentPage(2);
            QQuickItem *settingsButton = nullptr;
            QTRY_VERIFY((settingsButton = findItem(findItem, window->contentItem(), QStringLiteral("btn_network_settings")))
                        && settingsButton->isVisible() && settingsButton->isEnabled());
            clickControl(settingsButton);
            auto *settingsDialog = root->findChild<QObject *>(QStringLiteral("dlg_network_settings"));
            QVERIFY(settingsDialog);
            QTRY_VERIFY(settingsDialog->property("visible").toBool());
            auto *cancelSettings = findItem(findItem, window->contentItem(), QStringLiteral("btn_network_settings_cancel"));
            QVERIFY(cancelSettings);
            clickControl(cancelSettings);
            QTRY_VERIFY(!settingsDialog->property("visible").toBool());
            state.setCurrentPage(0);
            auto *detailsButton = findItem(findItem, window->contentItem(), QStringLiteral("btn_file_details_1"));
            QVERIFY(detailsButton);
            QVERIFY(detailsButton->isEnabled());
            QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                              detailsButton->mapToScene(QPointF(detailsButton->width() / 2,
                                                                detailsButton->height() / 2)).toPoint());
            auto *dialog = root->findChild<QObject *>(QStringLiteral("dlg_import_file"));
            QVERIFY(dialog);
            QTRY_VERIFY(dialog->property("visible").toBool());
            auto *path = dialog->findChild<QObject *>(QStringLiteral("txt_import_file_path"));
            QVERIFY(path);
            QCOMPARE(path->property("text").toString(), QStringLiteral("/current.rcd"));
            auto *content = qobject_cast<FileContentState *>(imports.fileContent());
            QVERIFY(content);
            QTRY_VERIFY(!content->loading());
            QVERIFY2(content->error().isEmpty(), qPrintable(content->error()));
            QCOMPARE(content->total(), 3);
            auto *viewerWindow = qobject_cast<QQuickWindow *>(dialog);
            QVERIFY(viewerWindow);
            auto *pointsView = findItem(findItem, viewerWindow->contentItem(), QStringLiteral("lsv_file_content_points"));
            QVERIFY(pointsView);
            QTRY_COMPARE(pointsView->property("count").toInt(), 3);
            auto *searchField = dialog->findChild<QObject *>(QStringLiteral("le_file_content_search"));
            QVERIFY(searchField);
            searchField->setProperty("text", "no-such-point");
            QTRY_COMPARE(pointsView->property("count").toInt(), 0);
            searchField->setProperty("text", "");
            QTRY_COMPARE(pointsView->property("count").toInt(), 3);
            if (cycle == 0 && qEnvironmentVariableIsSet("PMG_QML_CONTENT_CAPTURE")) {
                QTest::qWait(100);
                QVERIFY(viewerWindow->grabWindow().save(qEnvironmentVariable("PMG_QML_CONTENT_CAPTURE")));
            }
            QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
            imports.importCime(QUrl::fromLocalFile(cime));
            QVERIFY(imports.importing());
            clickControl(closeControl);
            QVERIFY(window->isVisible());
            QTRY_VERIFY(!imports.busy());
            QVERIFY2(imports.error().isEmpty(), qPrintable(imports.error()));
            auto *message = root->findChild<QObject *>(QStringLiteral("dlg_workflow_message"));
            QVERIFY(message);
            QVERIFY(message->property("visible").toBool());
            QVERIFY(QMetaObject::invokeMethod(message, "close"));
            if (cycle == 0 && qEnvironmentVariableIsSet("PMG_QML_CAPTURE")) {
                window->resize(1920, 1000);
                QTest::qWait(250);
                QVERIFY(window->grabWindow().save(qEnvironmentVariable("PMG_QML_CAPTURE")));
            }
            if (cycle == 0) {
                const QString captureDirectory = qEnvironmentVariable("PMG_QML_LAYOUT_CAPTURE_DIR");
                for (const QSize size : {QSize(1280, 900), QSize(820, 600)}) {
                    window->resize(size);
                    for (int page = 0; page < state.pages().size(); ++page) {
                        state.setCurrentPage(page);
                        QTest::qWait(30);
                        QVERIFY(window->isVisible());
                        auto *context = root->findChild<QObject *>(QStringLiteral("row_project_context"));
                        QVERIFY(!context);
                        if (page == 0) {
                            auto *viewport = findItem(findItem, window->contentItem(), QStringLiteral("view_import_files"));
                            QVERIFY(viewport);
                            qreal totalHeight = 0;
                            for (int index = 0; index < 4; ++index) {
                                auto *card = findItem(findItem, window->contentItem(), QStringLiteral("card_import_file_%1").arg(index));
                                QVERIFY(card);
                                QVERIFY(card->height() >= card->implicitHeight());
                                totalHeight += card->height();
                            }
                            const qreal available = viewport->property("availableHeight").toReal();
                            QVERIFY(totalHeight >= available - 1);
                            if (size.width() >= 1052)
                                QVERIFY(qAbs(totalHeight - available) < 2);
                        }
                        if (!captureDirectory.isEmpty())
                            QVERIFY(window->grabWindow().save(captureDirectory + QStringLiteral("/page%1-%2.png").arg(page).arg(size.width())));
                    }
                }
                window->resize(1920, 1000);
                state.setTheme(2);
                state.setCurrentPage(0);
                QTest::qWait(30);
                if (!captureDirectory.isEmpty())
                    QVERIFY(window->grabWindow().save(captureDirectory + QStringLiteral("/import-dark.png")));
                state.setTheme(0);
            }
            imports.closeProject();
            QTRY_VERIFY(!imports.hasProject());
            QTRY_VERIFY(projectManager->property("visible").toBool());
            QVERIFY(!importButton->isVisible());
            QVERIFY(prepareCompletedStation(directory.path(), false));
            imports.openProject(QUrl::fromLocalFile(directory.path()));
            QTRY_VERIFY(!imports.busy());
            QVERIFY(imports.hasProject());
            QTRY_VERIFY(!projectManager->property("visible").toBool());
            state.setCurrentPage(2);
            auto *networkPage = root->findChild<QObject *>(QStringLiteral("page_network"));
            auto *reportPage = root->findChild<QObject *>(QStringLiteral("page_report"));
            QVERIFY(networkPage);
            QVERIFY(reportPage);
            QTRY_VERIFY(networkPage->property("visible").toBool());
            QVERIFY(!reportPage->property("visible").toBool());
            QVERIFY(importButton->isVisible() && importButton->isEnabled());
            QVERIFY(QQmlProperty::write(blockingProgress, QStringLiteral("visible"), true, &engine));
            QTRY_VERIFY(blockingProgress->property("visible").toBool());
            QTest::qWait(75);
            QVERIFY(blockingProgress->property("visible").toBool());
            auto *startupOverlay = qobject_cast<QQuickItem *>(blockingProgress);
            QVERIFY(startupOverlay);
            QVERIFY(startupOverlay->width() >= window->width() - 2);
            QVERIFY(startupOverlay->height() >= window->height() - 2);
            clickControl(importButton);
            QVERIFY(blockingProgress->property("visible").toBool());
            QCOMPARE(state.currentPage(), 2);
            QVERIFY(QQmlProperty::write(blockingProgress, QStringLiteral("visible"), false, &engine));
            QTRY_VERIFY(!blockingProgress->property("visible").toBool());
            clickControl(importButton);
            QTRY_COMPARE(state.currentPage(), 0);
            state.setCurrentPage(2);
            state.setTheme(2);
            QTRY_VERIFY(root->property("dark").toBool());
            state.setTheme(1);
            QTRY_VERIFY(!root->property("dark").toBool());
            QTRY_VERIFY(state.canEnter(4));
            state.setCurrentPage(4);
            QTRY_VERIFY(reportPage->property("visible").toBool());
            QVERIFY(!networkPage->property("visible").toBool());
            QCOMPARE(title->property("text").toString(), QStringLiteral("执行报告"));
            QCoreApplication::processEvents();
            QCOMPARE(warnings.size(), 0);
        }
    }
};
int main(int argc, char **argv)
{
    // Reuse this executable as a deterministic OpenSSH process substitute; no network is accessed.
    if (argc > 1 && QByteArray(argv[1]) == "-b" && qEnvironmentVariableIsSet("PMG_QML_SFTP_MODE")) {
        QCoreApplication app(argc, argv);
        QFile input;
        if (!input.open(stdin, QIODevice::ReadOnly)) return 10;
        const QByteArray batch = input.readAll();
        if (!batch.startsWith("get ") || !app.arguments().contains(QStringLiteral("-oStrictHostKeyChecking=yes"))) return 11;
        const QString mode = qEnvironmentVariable("PMG_QML_SFTP_MODE");
        if (mode == QStringLiteral("failure")) return 1;
        if (mode == QStringLiteral("wait")) {
            QFile ready(qEnvironmentVariable("PMG_QML_SFTP_READY"));
            if (!ready.open(QIODevice::WriteOnly) || ready.write(batch) != batch.size()) return 12;
            ready.close();
            return app.exec(); // Remain in flight until the tested cancel path terminates the process.
        }
        if (mode != QStringLiteral("download")) return 13;
        const auto match = QRegularExpression(QStringLiteral("get \"[^\"]+\" \"([^\"]+)\"\\n"))
                               .match(QString::fromUtf8(batch));
        if (!match.hasMatch()) return 14;
        QFile output(match.captured(1));
        if (!output.open(QIODevice::WriteOnly) || output.write("remote source") != 13) return 15;
        return 0;
    }
    QGuiApplication app(argc, argv);
    QmlShellTest test;
    return QTest::qExec(&test, argc, argv);
}
#include "qmlshelltest.moc"
