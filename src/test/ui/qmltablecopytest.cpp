#include "ui/widgets/tableclipboard.h"
#include "pointmatch/common/models/pointmatchtablemodel.h"

#include <QClipboard>
#include <QMimeData>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQmlExpression>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QtTest>
#include <memory>

class QmlTableCopyTest : public QObject
{
    Q_OBJECT
    static std::unique_ptr<QQuickWindow> window(QQmlEngine &engine, const QByteArray &body)
    {
        QQmlComponent component(&engine);
        component.setData(
            "\n"
            "            import QtQuick\n"
            "            import QtQuick.Controls\n"
            "            import \"qrc:/qml/controls\" as Ui\n"
            "            ApplicationWindow {\n"
            "                width: 900; height: 600; visible: true\n"
            "                QtObject {\n"
            "                    id: theme\n"
            "                    property color surface: \"white\"\n"
            "                    property color color: \"#f8fafc\"\n"
            "                    property color edge: \"#dddddd\"\n"
            "                    property color ink: \"#222222\"\n"
            "                    property color muted: \"#777777\"\n"
            "                    property color accent: \"#0088cc\"\n"
            "                    property color primaryFill: \"#0088cc\"\n"
            "                    function themeColor(standard, light, dark) { return light }\n"
            "                }\n"
            "        \n" + body + "}", QUrl("qrc:/qml/tablecopytest.qml"));
        if (component.isError()) qWarning() << component.errors();
        return std::unique_ptr<QQuickWindow>(qobject_cast<QQuickWindow *>(component.create()));
    }
    static QQuickItem *cell(QQuickItem *table, int column, int row = 0)
    {
        QQuickItem *result = nullptr;
        QMetaObject::invokeMethod(table, "itemAtCell", Q_RETURN_ARG(QQuickItem *, result), Q_ARG(QPoint, QPoint(column, row)));
        return result;
    }
    static void rightClick(QQuickWindow *window, QQuickItem *item)
    {
        QTest::mouseClick(window, Qt::RightButton, Qt::NoModifier,
                          item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint());
    }
    static QQuickItem *findItem(QQuickItem *parent, const QString &name)
    {
        if (parent->objectName() == name) return parent;
        for (auto *child : parent->childItems())
            if (auto *found = findItem(child, name)) return found;
        return nullptr;
    }
    static PointMatchTableRow row(const QString &key, const QString &name)
    {
        PointMatchTableRow result;
        result.key = key;
        result.cells = {name, "过期的显示文本", "隐藏 Reference", "尾列"};
        result.choices = {QVariantMap{{"text", "未测"}}, QVariantMap{{"text", "通过"}}};
        result.choice = 1;
        result.choiceEnabled = true;
        return result;
    }
private slots:
    void initTestCase() { QQuickStyle::setStyle("Basic"); }
    void buttonToolTipFollowsPointerAndKeyboardFocus()
    {
        QQmlEngine engine;
        auto root=window(engine,R"QML(
            Ui.Button { objectName: "btn_first"; x: 100; y: 100; colors: theme; text: "清空显示"; toolTipText: "清空当前显示" }
            Ui.Button { objectName: "btn_second"; x: 300; y: 100; colors: theme; text: "下一项"; toolTipText: "下一项说明" }
        )QML");
        QVERIFY(root);QVERIFY(QTest::qWaitForWindowExposed(root.get()));root->requestActivate();
        auto *first=root->findChild<QQuickItem*>("btn_first");QVERIFY(first);
        auto *second=root->findChild<QQuickItem*>("btn_second");QVERIFY(second);
        auto *firstTip=root->findChild<QObject*>("tip_btn_first");QVERIFY(firstTip);
        auto *secondTip=root->findChild<QObject*>("tip_btn_second");QVERIFY(secondTip);
        const auto position=first->mapToScene(QPointF(first->width()/2,first->height()/2)).toPoint();
        QTest::mouseMove(root.get(),position);QTRY_VERIFY(firstTip->property("visible").toBool());
        QTest::mouseClick(root.get(),Qt::LeftButton,Qt::NoModifier,position);QTRY_VERIFY(first->hasActiveFocus());
        QTest::mouseMove(root.get(),QPoint(600,400));QTRY_VERIFY(!firstTip->property("visible").toBool());
        QTest::keyClick(root.get(),Qt::Key_Tab);QTRY_VERIFY(second->hasActiveFocus());
        QTRY_VERIFY(secondTip->property("visible").toBool());
        QTest::keyClick(root.get(),Qt::Key_Backtab);QTRY_VERIFY(first->hasActiveFocus());
        QTRY_VERIFY(firstTip->property("visible").toBool());QTRY_VERIFY(!secondTip->property("visible").toBool());
        QTest::keyClick(root.get(),Qt::Key_Tab);QTRY_VERIFY(!firstTip->property("visible").toBool());
    }
    void displayFilterExplainsActiveConditionAndHidesTipForMenu()
    {
        QQmlEngine engine;QSignalSpy warnings(&engine,&QQmlEngine::warnings);
        auto root=window(engine,R"QML(
            Ui.DisplayTools {
                x: 100; y: 100; width: 680; colors: theme
                filterObjectName: "btn_test_filter"
                exceptionActionObjectName: "act_test_exceptions"
                onExceptionsToggled: enabled => exceptionsOnly = enabled
            }
        )QML");
        QVERIFY(root);QVERIFY(QTest::qWaitForWindowExposed(root.get()));
        auto *filter=root->findChild<QQuickItem*>("btn_test_filter");QVERIFY(filter);
        auto *tip=root->findChild<QObject*>("tip_btn_test_filter");QVERIFY(tip);
        auto *menu=root->findChild<QObject*>("btn_test_filter_menu");QVERIFY(menu);
        auto *exception=root->findChild<QQuickItem*>("act_test_exceptions");QVERIFY(exception);
        const auto middle=[](QQuickItem *item){return item->mapToScene(QPointF(item->width()/2,item->height()/2)).toPoint();};
        QCOMPARE(filter->property("text").toString(),QString("筛选"));
        for(bool only:{true,false}){
            QTest::mouseMove(root.get(),middle(filter));QTRY_VERIFY(tip->property("visible").toBool());
            QTest::mouseClick(root.get(),Qt::LeftButton,Qt::NoModifier,middle(filter));
            QTRY_VERIFY(menu->property("opened").toBool());QTRY_VERIFY(!tip->property("visible").toBool());
            QTest::mouseClick(root.get(),Qt::LeftButton,Qt::NoModifier,middle(exception));
            QTRY_VERIFY(!menu->property("visible").toBool());
            QCOMPARE(filter->property("exceptionsOnly").toBool(),only);
            QCOMPARE(filter->property("text").toString(),only?QString("筛选·异常"):QString("筛选"));
        }
        QCOMPARE(warnings.size(),0);
    }
    void clearToolTipStaysNearItsButton()
    {
        QQmlEngine engine;QSignalSpy warnings(&engine,&QQmlEngine::warnings);
        auto root=window(engine,R"QML(
            Item {
                x: 120; y: 100; width: parent.width - 144; height: 36
                Ui.DisplayTools {
                    anchors.fill: parent; colors: theme
                    clearObjectName: "btn_test_clear"
                    filterObjectName: "btn_test_filter"
                    clearToolTipText: "清空全部点的校核结果显示和计数。\n点表、搜索、筛选条件及已保存证据和报告保留。"
                }
            }
        )QML");
        QVERIFY(root);QVERIFY(QTest::qWaitForWindowExposed(root.get()));
        auto *clear=root->findChild<QQuickItem*>("btn_test_clear");QVERIFY(clear);
        auto *tip=root->findChild<QObject*>("tip_btn_test_clear");QVERIFY(tip);
        const auto capture=qEnvironmentVariable("PMG_CLEAR_TOOLTIP_CAPTURE_DIR");
        for(const auto &size:{QSize(1440,900),QSize(820,600),QSize(600,420)}){
            root->resize(size);QTest::qWait(50);
            for(bool enabled:{true,false}){
                QVERIFY(clear->setProperty("enabled",enabled));
                QTest::mouseMove(root.get(),QPoint(1,1));QTRY_VERIFY(!tip->property("visible").toBool());
                const auto buttonBounds=QRectF(clear->mapToScene(QPointF()),clear->size());
                QTest::mouseMove(root.get(),buttonBounds.center().toPoint());
                QTRY_VERIFY(tip->property("visible").toBool());
                auto *text=tip->property("contentItem").value<QQuickItem*>();QVERIFY(text && text->parentItem());
                auto *popup=text->parentItem();
                const auto tooltipBounds=QRectF(popup->mapToScene(QPointF()),popup->size());
                if(!capture.isEmpty())QVERIFY(root->grabWindow().save(capture+QString("/clear-%1-%2.png").arg(size.width()).arg(enabled)));
                QVERIFY(tooltipBounds.left()<=buttonBounds.center().x());
                QVERIFY(tooltipBounds.right()>=buttonBounds.center().x());
                QVERIFY(tooltipBounds.top()>=buttonBounds.bottom());
                QVERIFY(tooltipBounds.top()<buttonBounds.bottom()+clear->height());
                QVERIFY(QRectF(QPointF(),QSizeF(size)).contains(tooltipBounds));
            }
        }
        QCOMPARE(warnings.size(),0);
    }
    void bayOptionsOnlyInvalidateForMetadata()
    {
        PointMatchTableModel model;PointMatchTableFilter filter;filter.setSourceModel(&model);
        QSignalSpy changed(&model,&PointMatchTableModel::bayOptionsChanged);
        auto first=row("first","a");first.bayId=10;first.bayName="B";
        auto second=row("second","b");second.bayId=20;second.bayName="A";
        model.load({"名称"},{first,second});QCOMPARE(changed.size(),1);
        const auto original=filter.bayOptions();QCOMPARE(original.size(),4);
        QCOMPARE(original[2].toMap().value("id").toInt(),20);
        for(int i=0;i<100;++i){first.status="PASS";first.cells={QString::number(i)};model.apply(first);
            QCOMPARE(filter.bayOptions(),original);}
        QCOMPARE(changed.size(),1);
        auto duplicate=row("third","c");duplicate.bayId=10;duplicate.bayName="C";model.apply(duplicate);
        QCOMPARE(changed.size(),2);QCOMPARE(filter.bayOptions().last().toMap().value("name").toString(),QString("C"));
        duplicate.bayId=0;duplicate.bayName.clear();model.apply(duplicate);
        QCOMPARE(changed.size(),3);QCOMPARE(filter.bayOptions().last().toMap().value("name").toString(),QString("B"));
        second.bayName="Z";model.apply(second);QCOMPARE(changed.size(),4);
        QCOMPARE(filter.bayOptions().last().toMap().value("id").toInt(),20);
        first.bayId=0;model.apply(first);QCOMPARE(filter.bayOptions().size(),3);
        model.load({"名称"},{});QCOMPARE(filter.bayOptions().size(),2);QCOMPARE(filter.rowCount(),0);
        PointMatchTableFilter empty;QCOMPARE(empty.bayOptions(),filter.bayOptions());
    }
    void sharedStatusPresentation_data()
    {
        QTest::addColumn<QString>("status"); QTest::addColumn<QString>("availability");
        QTest::addColumn<QString>("expectedStatus"); QTest::addColumn<QString>("expectedText");
        QTest::addColumn<bool>("manual");
        QTest::newRow("pending") << QString("PENDING") << QString("READY") << QString("UNTESTED") << QString("待执行") << false;
        QTest::newRow("blocked") << QString("UNAVAILABLE") << QString("BLOCKED") << QString("BLOCKED") << QString("不可执行") << false;
        QTest::newRow("waiting") << QString("PENDING") << QString("WAITING") << QString("BLOCKED") << QString("不可执行") << false;
        for (const auto& status : QStringList{"IN_PROGRESS", "SENDING"})
            QTest::newRow(qPrintable(status)) << status << QString("READY") << QString("SENDING") << QString("执行中") << false;
        for (const auto& status : QStringList{"UPDATED", "COMPLETED", "ACCEPTED", "PASS"})
            QTest::newRow(qPrintable(status)) << status << QString("WAITING") << QString("PASS") << QString("模型已更新") << false;
        for (const auto& status : QStringList{"SEND_FAILED", "FAILED", "TIMEOUT", "UNKNOWN", "PARTIAL", "CANCELLED", "FAIL", "SKIP", "INVALID_STATE"})
            QTest::newRow(qPrintable(status)) << status << QString("BLOCKED") << QString("FAIL") << QString("异常") << false;
        for (const auto& status : QStringList{"PAUSED", "OUT_OF_SCOPE", "UNTESTED", ""})
            QTest::newRow(qPrintable("pending-" + status)) << status << QString("READY") << QString("UNTESTED") << QString("待执行") << false;
        for (const auto& status : QStringList{"UNMAPPED", "AMBIGUOUS", "UNEXPECTED"})
            QTest::newRow(qPrintable(status)) << status << QString("BLOCKED") << QString("BLOCKED") << QString("不可执行") << false;
        QTest::newRow("manual-await-sample") << QString("PENDING") << QString("WAITING") << QString("UNTESTED") << QString("待接收") << true;
        QTest::newRow("manual-requires-confirmation") << QString("PENDING") << QString("READY") << QString("UNTESTED") << QString("待人工确认") << true;
        QTest::newRow("manual-confirmed") << QString("PASS") << QString("READY") << QString("PASS") << QString("通过（人工确认）") << true;
        QTest::newRow("manual-failed") << QString("FAIL") << QString("WAITING") << QString("FAIL") << QString("异常") << true;
        QTest::newRow("manual-unexpected") << QString("UNEXPECTED") << QString("BLOCKED") << QString("BLOCKED") << QString("不可校核") << true;
    }
    void sharedStatusPresentation()
    {
        QFETCH(QString, status); QFETCH(QString, availability); QFETCH(QString, expectedStatus);
        QFETCH(QString, expectedText); QFETCH(bool, manual);
        PointMatchTableRow point;
        point.key = "point"; point.status = status; point.availability = availability;
        point.cells = {"原始点名", "原始阶段说明", "具体证据"};
        if (availability != "READY") point.availabilityReason = "执行条件说明";
        PointMatchTableModel model;
        model.setStatusPresentation(manual ? PointMatchTableModel::StatusPresentation::ManualConfirmation
            : PointMatchTableModel::StatusPresentation::ModelUpdate, 1, 2);
        model.load({"名称", "状态", "问题说明"}, {point});
        QCOMPARE(model.data(model.index(0, 0)).toString(), point.cells[0]);
        QCOMPARE(model.data(model.index(0, 0), Qt::UserRole + 4).toString(), status);
        QCOMPARE(model.data(model.index(0, 1), Qt::UserRole + 4).toString(), expectedStatus);
        QCOMPARE(model.data(model.index(0, 1)).toString(), expectedText);
        const auto detail = model.data(model.index(0, 2)).toString();
        QVERIFY(detail.contains(point.cells[2]));
        if (!manual && (expectedStatus == "PASS" || expectedStatus == "FAIL")) QVERIFY(detail.contains(point.cells[1]));
        if ((expectedStatus == "BLOCKED" || expectedStatus == "UNTESTED") && !point.availabilityReason.isEmpty())
            QVERIFY(detail.contains(point.availabilityReason));
        QCOMPARE(model.data(model.index(0, 1), Qt::UserRole + 7).toString(), detail);
        QCOMPARE(model.row(point.key).status, status);
        QCOMPARE(model.row(point.key).cells, point.cells);
        QVERIFY(!model.data(model.index(-1, 1)).isValid());
    }
    void statusIconsStayInTheirColumn()
    {
        PointMatchTableModel model;
        QVector<PointMatchTableRow> rows;
        const QStringList statuses{"BLOCKED", "UNTESTED", "SENDING", "PASS", "FAIL"};
        const QStringList labels{"不可校核", "待校核", "合位校核中", "通过", "异常"};
        const QStringList tones{"disabled", "", "progress", "success", "failure"};
        for (int i = 0; i < statuses.size(); ++i) {
            PointMatchTableRow point;
            point.key = QString::number(i);
            point.cells = {point.key, QString("主站点 %1").arg(i), "—", labels[i]};
            point.status = statuses[i];
            point.availability = i == 1 ? "READY" : "BLOCKED";
            point.availabilityReason = "测试条件诊断";
            rows.append(point);
        }
        model.load({"主站点号", "主站点名", "映射状态", "自动校核"}, rows);
        QQmlEngine engine;
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.rootContext()->setContextProperty("statusModel", &model);
        auto root = window(engine, R"QML(
            Ui.ValueTable {
                objectName: "status_table"; anchors.fill: parent
                tableModel: statusModel; colors: theme
                widths: [100, 260, 140, 220]; frozenColumnCount: 2
                statusColumn: 3; statusIcons: true; availabilityIndicators: false
            }
        )QML");
        QVERIFY(root); QVERIFY(QTest::qWaitForWindowExposed(root.get()));
        auto *panel = root->findChild<QObject *>("status_table");
        auto *view = root->findChild<QQuickItem *>("tbv_mode_points");
        auto *frozen = root->findChild<QQuickItem *>("tbv_mode_frozen_points");
        QVERIFY(panel && view && frozen);
        for (int i = 0; i < statuses.size(); ++i) {
            QTRY_VERIFY(cell(view, 3, i) && cell(frozen, 1, i));
            auto *statusCell = cell(view, 3, i);
            QCOMPARE(statusCell->property("tone").toString(), tones[i]);
            QVERIFY(statusCell->property("hasStatusIcon").toBool());
            auto *icon = statusCell->findChild<QQuickItem *>(QString("img_mode_status_%1").arg(i));
            QVERIFY(icon && icon->isVisible());
            QTRY_COMPARE(icon->property("status").toInt(), 1); // Image.Ready: also validates QRC packaging.
            QCOMPARE(cell(frozen, 1, i)->property("display").toString(), rows[i].cells[1]);
            QVERIFY(!cell(frozen, 1, i)->property("hasAvailabilityMark").toBool());
            QVERIFY(!cell(frozen, 1, i)->property("hasStatusIcon").toBool());
            QCOMPARE(cell(frozen, 1, i)->property("tone").toString(), QString());
        }
        const auto capture = qEnvironmentVariable("PMG_STATUS_COLUMN_CAPTURE");
        if (!capture.isEmpty()) QVERIFY(root->grabWindow().save(capture));
        QVERIFY(panel->setProperty("hiddenColumns", QVariantMap{{"3", true}}));
        QTRY_VERIFY(!cell(view, 3, 0) || !cell(view, 3, 0)->isVisible());
        QCOMPARE(panel->property("availabilityMarkerColumn").toInt(), -1);
        QVERIFY(!cell(frozen, 1, 0)->property("hasAvailabilityMark").toBool());
        QVERIFY(panel->setProperty("hiddenColumns", QVariantMap{}));
        root->resize(420, 600);
        QVERIFY(view->setProperty("contentX", 0));
        QTRY_VERIFY(view->property("rightColumn").toInt() < 3);
        QTRY_VERIFY(cell(frozen, 1, 0));
        QCOMPARE(panel->property("availabilityMarkerColumn").toInt(), -1);
        QVERIFY(!cell(frozen, 1, 0)->property("hasAvailabilityMark").toBool());
        QCOMPARE(warnings.size(), 0);
    }
    void rowAvailabilityKeepsResultsAndRepairActions()
    {
        PointMatchTableModel model;
        PointMatchTableRow ready, blocked, waiting;
        ready.key = "ready"; ready.cells = {"1", "可执行遥信", "", "待执行"}; ready.status = "PENDING";
        blocked.key = "blocked"; blocked.cells = {"2", "缺少映射的遥信", "所选子信号", "不可执行"};
        blocked.status = "UNAVAILABLE"; blocked.availability = "BLOCKED";
        blocked.availabilityReason = "所选子信号未唯一关联 SCD；可重新选择子信号。";
        blocked.choices = {QVariantMap{{"text", "待修复子信号"}}, QVariantMap{{"text", "有效子信号"}}};
        blocked.choice = 0; blocked.choiceEnabled = true;
        waiting.key = "waiting"; waiting.cells = {"3", "目标未就绪的遥信", "", "上次执行失败"};
        waiting.status = "FAIL"; waiting.availability = "WAITING"; waiting.availabilityReason = "目标 IED 未连接";
        model.load({"点号", "点名", "子信号", "执行结果"}, {ready, blocked, waiting});
        QQmlEngine engine;
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.rootContext()->setContextProperty("availabilityModel", &model);
        auto root = window(engine, R"QML(
            Ui.ValueTable {
                objectName: "availability_table"; anchors.fill: parent
                tableModel: availabilityModel; colors: theme
                widths: [100, 300, 240, 200]; frozenColumnCount: 2
                statusColumn: 3; choiceColumn: 2; editable: true
            }
        )QML");
        QVERIFY(root); QVERIFY(QTest::qWaitForWindowExposed(root.get()));
        auto *view = root->findChild<QQuickItem *>("tbv_mode_points");
        auto *frozen = root->findChild<QQuickItem *>("tbv_mode_frozen_points");
        auto *panel = root->findChild<QObject *>("availability_table");
        QVERIFY(view && frozen && panel);
        QTRY_VERIFY(cell(frozen, 1, 2) && cell(view, 3, 2) && cell(view, 2, 1));
        QCOMPARE(cell(frozen, 1, 0)->property("pointAvailability").toString(), QString("READY"));
        QVERIFY(!cell(frozen, 1, 0)->property("hasAvailabilityMark").toBool());
        QVERIFY(cell(frozen, 1, 1)->property("hasAvailabilityMark").toBool());
        QCOMPARE(cell(frozen, 1, 1)->property("availabilityText").toString(), QString("不可执行"));
        QCOMPARE(cell(frozen, 1, 1)->property("availabilityReason").toString(), blocked.availabilityReason);
        QCOMPARE(cell(view, 3, 1)->property("tone").toString(), QString("warning"));
        QCOMPARE(cell(view, 3, 2)->property("tone").toString(), QString("failure"));
        QVERIFY(cell(view, 2, 1)->isEnabled());
        QVERIFY(cell(view, 2, 1)->property("choiceEnabled").toBool());
        const auto capture = qEnvironmentVariable("PMG_ROW_AVAILABILITY_CAPTURE");
        if (!capture.isEmpty()) QVERIFY(root->grabWindow().save(capture));
        QVERIFY(panel->setProperty("hiddenColumns", QVariantMap{{"1", true}, {"3", true}}));
        QTRY_COMPARE(panel->property("availabilityMarkerColumn").toInt(), 0);
        QTRY_VERIFY(cell(frozen, 0, 1) && cell(frozen, 0, 1)->property("hasAvailabilityMark").toBool());
        rightClick(root.get(), cell(frozen, 0, 1));
        auto *menu = root->findChild<QObject *>("menu_table_copy"); QVERIFY(menu);
        QTRY_VERIFY(menu->property("visible").toBool());
        QCOMPARE(menu->property("cellText").toString(), QString("2"));
        QVERIFY(QMetaObject::invokeMethod(menu, "close"));
        blocked.availability = "READY"; blocked.availabilityReason.clear(); blocked.status = "PENDING";
        model.apply(blocked);
        QTRY_VERIFY(!cell(frozen, 0, 1)->property("hasAvailabilityMark").toBool());
        waiting.availability = "READY"; waiting.availabilityReason.clear(); model.apply(waiting);
        QVERIFY(panel->setProperty("hiddenColumns", QVariantMap{}));
        QTRY_VERIFY(cell(view, 3, 2));
        QTRY_COMPARE(cell(view, 3, 2)->property("tone").toString(), QString("failure"));
        waiting.availability = "WAITING"; waiting.availabilityReason = "目标 IED 未连接"; model.apply(waiting);
        QVERIFY(panel->setProperty("frozenColumnCount", 0)); root->resize(400, 600);
        QTRY_VERIFY(view->width() < 500);
        QVERIFY(view->setProperty("contentX", 440));
        QTRY_VERIFY(view->property("leftColumn").toInt() >= 2);
        QTRY_COMPARE(panel->property("availabilityMarkerColumn").toInt(), 3);
        QTRY_VERIFY(cell(view, 3, 2) && cell(view, 3, 2)->property("hasAvailabilityMark").toBool());
        QCOMPARE(cell(view, 3, 2)->property("tone").toString(), QString("failure"));
        QCOMPARE(warnings.size(), 0);
    }
    void copyCell_data()
    {
        QTest::addColumn<QString>("text");
        QTest::newRow("unicode") << QStringLiteral("完整中文 🚀 00123");
        QTest::newRow("empty") << QString();
        QTest::newRow("whitespace") << QStringLiteral("  原文\t\r\n尾部  ");
        QTest::newRow("long") << QString(6000, QChar(u'中'));
    }
    void copyCell()
    {
        QFETCH(QString, text);
        QGuiApplication::clipboard()->setText("previous");
        TableClipboard adapter;
        adapter.copyCell(text);
        QCOMPARE(QGuiApplication::clipboard()->text(), text);
    }
    void rowFormatsAndInvalidInput()
    {
        TableClipboard adapter;
        adapter.copyRow({"00123", "", "中文\t字段", "第一行\r\n第二行", "\"<&>"});
        const auto *mime = QGuiApplication::clipboard()->mimeData();
        QVERIFY(mime);
        QCOMPARE(mime->text(), QStringLiteral("00123\t\t\"中文\t字段\"\t\"第一行\r\n第二行\"\t\"\"\"<&>\""));
        QVERIFY(mime->hasHtml());
        QVERIFY(mime->html().contains("<td style=\"white-space:pre-wrap\"></td>"));
        QVERIFY(mime->html().contains("第一行<br>第二行"));
        QVERIFY(mime->html().contains("&quot;&lt;&amp;&gt;"));
        const auto text = mime->text();
        adapter.copyRow({});
        QCOMPARE(QGuiApplication::clipboard()->text(), text);
        PointMatchTableModel model;
        model.load({"名称", "选项", "引用", "尾列"}, {row("A", "甲"), row("B", "乙")});
        PointMatchTableFilter filter;
        filter.setSourceModel(&model);
        filter.filter(0, "乙", false);
        QCOMPARE(adapter.rowTexts(&filter, 0, {1}), QStringList({"乙", "隐藏 Reference", "尾列"}));
        QVERIFY(adapter.rowTexts(nullptr, 0).isEmpty());
        QVERIFY(adapter.rowTexts(&filter, -1).isEmpty());
        QVERIFY(adapter.rowTexts(&filter, 1).isEmpty());
        QVERIFY(adapter.rowTexts(&filter, 0, {0, 1, 2, 3}).isEmpty());
    }
    void sharedTableKeepsCopyTargetAcrossReset()
    {
        PointMatchTableModel model;
        const QString fullText = QStringLiteral("乙") + QString(200, QChar(u'长'));
        model.load({"名称", "选项", "引用", "尾列"}, {row("A", "甲"), row("B", fullText)});
        PointMatchTableFilter filter;
        filter.setSourceModel(&model);
        filter.filter(0, "乙", false);
        QQmlEngine engine;
        engine.rootContext()->setContextProperty("copyModel", &filter);
        auto root = window(engine,
            "\n"
            "            Ui.ValueTable {\n"
            "                objectName: \"copy_table\"; anchors.fill: parent\n"
            "                tableModel: copyModel; colors: theme; choiceColumn: 1; editable: true\n"
            "                widths: [180, 180, 180, 180]; defaultHiddenColumns: ({1: true, 2: true})\n"
            "            }\n"
            "        \n");
        QVERIFY(root);
        QVERIFY(QTest::qWaitForWindowExposed(root.get()));
        auto *view = root->findChild<QQuickItem *>("tbv_mode_points"); QVERIFY(view);
        auto *panel = root->findChild<QObject *>("copy_table"); QVERIFY(panel);
        QSignalSpy clicked(panel, SIGNAL(rowClicked(int,int)));
        QSignalSpy doubleClicked(panel, SIGNAL(rowDoubleClicked(int,int)));
        QSignalSpy chosen(panel, SIGNAL(choiceSelected(int,int)));
        QTRY_VERIFY(cell(view, 0));
        QVERIFY(!cell(view, 1));
        auto *menu = root->findChild<QObject *>("menu_table_copy"); QVERIFY(menu);
        rightClick(root.get(), cell(view, 0));
        QTRY_VERIFY(menu->property("visible").toBool());
        QCOMPARE(clicked.count(), 0); QCOMPARE(doubleClicked.count(), 0); QCOMPARE(chosen.count(), 0);
        QCOMPARE(menu->property("cellText").toString(), fullText);
        model.load({"名称", "选项", "引用", "尾列"}, {row("C", "新行")});
        auto *copy = menu->findChild<QObject *>("menu_table_copy_row"); QVERIFY(copy);
        QVERIFY(QMetaObject::invokeMethod(copy, "triggered"));
        QCOMPARE(QGuiApplication::clipboard()->text(), fullText + "\t通过\t隐藏 Reference\t尾列");
        QVERIFY(QMetaObject::invokeMethod(menu, "close"));
        filter.filter(0, {}, false);
        QVERIFY(panel->setProperty("hiddenColumns", QVariantMap{{"2", true}}));
        QTRY_VERIFY(cell(view, 1));
        rightClick(root.get(), cell(view, 1));
        QTRY_VERIFY(menu->property("visible").toBool());
        QCOMPARE(chosen.count(), 0);
        QCOMPARE(menu->property("cellText").toString(), QStringLiteral("通过"));
        copy = menu->findChild<QObject *>("menu_table_copy_cell"); QVERIFY(copy);
        QVERIFY(QMetaObject::invokeMethod(copy, "triggered"));
        QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("通过"));
        QVERIFY(QMetaObject::invokeMethod(menu, "close"));
        QObject *choiceControl = nullptr;
        for (auto *child : cell(view, 1)->findChildren<QObject *>())
            if (child->property("currentText").isValid()) { choiceControl = child; break; }
        QVERIFY(choiceControl);
        QVERIFY(choiceControl->setProperty("currentIndex", 0));
        QCOMPARE(choiceControl->property("currentText").toString(), QStringLiteral("未测"));
        rightClick(root.get(), cell(view, 0));
        QTRY_VERIFY(menu->property("visible").toBool());
        copy = menu->findChild<QObject *>("menu_table_copy_row"); QVERIFY(copy);
        QVERIFY(QMetaObject::invokeMethod(copy, "triggered"));
        QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("新行\t未测\t隐藏 Reference\t尾列"));
        QVERIFY(QMetaObject::invokeMethod(menu, "close"));
        auto unselected = row("C", "新行");
        unselected.choice = -1;
        unselected.cells[1] = "—";
        model.apply(unselected);
        QTRY_COMPARE(cell(view, 1)->property("choice").toInt(), -1);
        rightClick(root.get(), cell(view, 1));
        QTRY_VERIFY(menu->property("visible").toBool());
        QCOMPARE(cell(view, 1)->property("currentChoiceText").toString(), QStringLiteral("未选择"));
        QCOMPARE(menu->property("cellText").toString(), QStringLiteral("未选择"));
        copy = menu->findChild<QObject *>("menu_table_copy_cell"); QVERIFY(copy);
        QVERIFY(QMetaObject::invokeMethod(copy, "triggered"));
        QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("未选择"));
        copy = menu->findChild<QObject *>("menu_table_copy_row"); QVERIFY(copy);
        QVERIFY(QMetaObject::invokeMethod(copy, "triggered"));
        QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("新行\t未选择\t隐藏 Reference\t尾列"));
        QVERIFY(QMetaObject::invokeMethod(menu, "close"));
        unselected.choices.clear();
        unselected.choiceEnabled = false;
        unselected.cells[1] = "无子信号";
        model.apply(unselected);
        QTRY_VERIFY(!choiceControl->property("visible").toBool());
        bool placeholderVisible = false;
        for (auto *item : cell(view, 1)->findChildren<QQuickItem *>())
            if (item->isVisible() && item->property("text").toString() == QStringLiteral("无子信号"))
                placeholderVisible = true;
        QVERIFY(placeholderVisible);
        rightClick(root.get(), cell(view, 1));
        QTRY_VERIFY(menu->property("visible").toBool());
        QCOMPARE(menu->property("cellText").toString(), QStringLiteral("无子信号"));
        copy = menu->findChild<QObject *>("menu_table_copy_row"); QVERIFY(copy);
        QVERIFY(QMetaObject::invokeMethod(copy, "triggered"));
        QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("新行\t无子信号\t隐藏 Reference\t尾列"));
        QVERIFY(QMetaObject::invokeMethod(menu, "close"));
        QTest::mouseClick(root.get(), Qt::LeftButton, Qt::NoModifier,
            cell(view, 0)->mapToScene(QPointF(20, 20)).toPoint());
        QCOMPARE(clicked.count(), 1);
        model.load({"名称", "选项", "引用", "尾列"}, {});
        QTRY_COMPARE(view->property("rows").toInt(), 0);
        rightClick(root.get(), view);
        QVERIFY(!menu->property("visible").toBool());
    }
    void sharedTableShowsAutomaticVerificationStatus()
    {
        PointMatchTableModel model;
        PointMatchTableRow point;
        point.key = "master-1";
        point.cells = {"测试遥信", "本轮结论"};
        model.load({"主站点名", "结论"}, {point});
        QQmlEngine engine;
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.rootContext()->setContextProperty("statusModel", &model);
        auto root = window(engine, R"QML(
            Ui.ValueTable {
                anchors.fill: parent
                tableModel: statusModel; colors: theme; statusColumn: 1
            }
        )QML");
        QVERIFY(root);
        QVERIFY(QTest::qWaitForWindowExposed(root.get()));
        auto *view = root->findChild<QQuickItem *>("tbv_mode_points"); QVERIFY(view);
        QTRY_VERIFY(cell(view, 0) && cell(view, 1));
        for (const auto &status : QVector<QPair<QString, QString>>{
                 {"PASS", "success"}, {"FAIL", "failure"}, {"SKIP", "failure"},
                 {"UNKNOWN", "warning"}, {"UNTESTED", ""}}) {
            point.status = status.first;
            model.apply(point);
            QTRY_COMPARE(cell(view, 1)->property("tone").toString(), status.second);
            QCOMPARE(cell(view, 0)->property("tone").toString(), QString());
        }
        QCOMPARE(warnings.size(), 0);
    }
    void nestedScrollBarsKeepIndependentMouseTargets()
    {
        PointMatchTableModel model;
        QVector<PointMatchTableRow> rows;
        for (int i = 0; i < 81; ++i)
            rows.append(row(QString::number(i), QString("滚动点%1").arg(i)));
        model.load({"名称", "选项", "引用", "尾列"}, rows);
        QQmlEngine engine;
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.rootContext()->setContextProperty("scrollModel", &model);
        auto root = window(engine, R"QML(
            ScrollView {
                id: outer
                objectName: "view_nested_scroll"
                anchors.fill: parent
                property bool overflowing: true
                contentWidth: availableWidth
                contentHeight: overflowing ? availableHeight * 2 : availableHeight
                rightPadding: ScrollBar.vertical.visible ? ScrollBar.vertical.width : 0
                clip: true
                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                ScrollBar.vertical: Ui.ScrollBar {
                    objectName: "scb_nested_outer_vertical"
                    colors: theme
                    policy: ScrollBar.AsNeeded
                    parent: outer
                    anchors.right: parent.right
                    y: outer.topPadding
                    height: outer.availableHeight
                }
                Ui.ValueTable {
                    width: outer.availableWidth
                    height: outer.availableHeight
                    tableModel: scrollModel
                    colors: theme
                    widths: [180, 180, 180, 180]
                }
            }
        )QML");
        QVERIFY(root);
        QVERIFY(QTest::qWaitForWindowExposed(root.get()));
        auto *outer = root->findChild<QQuickItem *>("view_nested_scroll");
        auto *outerBar = root->findChild<QQuickItem *>("scb_nested_outer_vertical");
        auto *table = root->findChild<QQuickItem *>("tbv_mode_points");
        auto *innerBar = root->findChild<QQuickItem *>("scb_mode_points_vertical");
        QVERIFY(outer && outerBar && table && innerBar);
        auto *outerContent = qobject_cast<QQuickItem *>(outer->property("contentItem").value<QObject *>());
        QVERIFY(outerContent);
        QTRY_COMPARE(table->property("rows").toInt(), 81);
        QTRY_VERIFY(outerBar->isVisible() && innerBar->isVisible());
        QTRY_VERIFY(outerBar->property("size").toReal() < 1);
        QTRY_VERIFY(innerBar->property("size").toReal() < 0.5);
        QTRY_COMPARE(outer->property("rightPadding").toReal(), outerBar->width());
        QQmlExpression horizontalPolicy(QQmlEngine::contextForObject(outer), outer,
            QStringLiteral("ScrollBar.horizontal.policy === ScrollBar.AlwaysOff"));
        QVERIFY(horizontalPolicy.evaluate().toBool());
        QVERIFY2(!horizontalPolicy.hasError(), qPrintable(horizontalPolicy.error().toString()));
        const auto bounds = [](QQuickItem *item) {
            return QRectF(item->mapToScene(QPointF()), QSizeF(item->width(), item->height()));
        };
        QTRY_VERIFY(!bounds(innerBar).intersects(bounds(outerBar)));
        QVERIFY(QRectF(QPointF(), QSizeF(root->size())).contains(bounds(innerBar)));
        const auto clickTrack = [&](QQuickItem *bar) {
            const QPoint position = bar->mapToScene(QPointF(bar->width() / 2, bar->height() * 0.75)).toPoint();
            QTest::mousePress(root.get(), Qt::LeftButton, Qt::NoModifier, position);
            QTest::qWait(30);
            const bool pressed = bar->property("pressed").toBool();
            QTest::mouseRelease(root.get(), Qt::LeftButton, Qt::NoModifier, position);
            return pressed;
        };
        const auto dragThumb = [&](QQuickItem *bar) {
            auto *thumb = qobject_cast<QQuickItem *>(bar->property("contentItem").value<QObject *>());
            if (!thumb || thumb->width() <= 0 || thumb->height() <= 0) return false;
            const QPoint start = thumb->mapToScene(QPointF(thumb->width() / 2, thumb->height() / 2)).toPoint();
            const QPoint end = start - QPoint(0, int(bar->height() * 0.15));
            QTest::mousePress(root.get(), Qt::LeftButton, Qt::NoModifier, start);
            QTest::qWait(30);
            const bool pressed = bar->property("pressed").toBool();
            QTest::mouseMove(root.get(), start + (end - start) / 2, 30);
            QTest::mouseMove(root.get(), end, 30);
            QTest::mouseRelease(root.get(), Qt::LeftButton, Qt::NoModifier, end);
            return pressed;
        };
        const qreal initialOuterY = outerContent->property("contentY").toReal();
        const qreal initialTableY = table->property("contentY").toReal();
        QVERIFY(clickTrack(innerBar));
        QTRY_VERIFY(table->property("contentY").toReal() > initialTableY + 20);
        QTRY_COMPARE(outerContent->property("contentY").toReal(), initialOuterY);
        const qreal beforeInnerDrag = table->property("contentY").toReal();
        QVERIFY(dragThumb(innerBar));
        QTRY_VERIFY(table->property("contentY").toReal() < beforeInnerDrag - 20);
        QTRY_COMPARE(outerContent->property("contentY").toReal(), initialOuterY);
        const qreal tableY = table->property("contentY").toReal();
        qInfo() << "nested inner track/drag" << initialTableY << beforeInnerDrag << tableY
                << "outer unchanged" << initialOuterY;
        QVERIFY(clickTrack(outerBar));
        QTRY_VERIFY(outerContent->property("contentY").toReal() > initialOuterY + 20);
        QTRY_COMPARE(table->property("contentY").toReal(), tableY);
        const qreal beforeOuterDrag = outerContent->property("contentY").toReal();
        QVERIFY(dragThumb(outerBar));
        QTRY_VERIFY(outerContent->property("contentY").toReal() < beforeOuterDrag - 20);
        QTRY_COMPARE(table->property("contentY").toReal(), tableY);
        qInfo() << "nested outer track/drag" << initialOuterY << beforeOuterDrag
                << outerContent->property("contentY") << "table unchanged" << tableY;
        QVERIFY(outer->setProperty("overflowing", false));
        QTRY_VERIFY(outerBar->property("size").toReal() >= 1);
        QTRY_VERIFY(!outerBar->isVisible());
        QTRY_COMPARE(outer->property("rightPadding").toReal(), qreal(0));
        QTRY_COMPARE(outerContent->property("contentY").toReal(), qreal(0));
        QTRY_VERIFY(innerBar->isVisible());
        QVERIFY(clickTrack(innerBar));
        QTRY_VERIFY(table->property("contentY").toReal() > tableY + 20);
        QTRY_COMPARE(outerContent->property("contentY").toReal(), qreal(0));
        QQmlExpression policy(QQmlEngine::contextForObject(outer), outer,
            QStringLiteral("ScrollBar.AlwaysOff"));
        QVERIFY(outerBar->setProperty("policy", policy.evaluate()));
        QVERIFY2(!policy.hasError(), qPrintable(policy.error().toString()));
        QTRY_VERIFY(!outerBar->isVisible());
        policy.setExpression(QStringLiteral("ScrollBar.AlwaysOn"));
        QVERIFY(outerBar->setProperty("policy", policy.evaluate()));
        QVERIFY2(!policy.hasError(), qPrintable(policy.error().toString()));
        QTRY_VERIFY(outerBar->isVisible());
        QTRY_COMPARE(outer->property("rightPadding").toReal(), outerBar->width());
        QTRY_VERIFY(!bounds(innerBar).intersects(bounds(outerBar)));
        QCOMPARE(warnings.count(), 0);
    }
    void coherenceFrozenColumnUsesDisplayedPoint()
    {
        QQmlEngine engine;
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        auto root = window(engine,
            "\n"
            "            QtObject {\n"
            "                id: validation; objectName: \"mock_validation\"\n"
            "                property bool completed: true\n"
            "                property bool running: false\n"
            "                property var coherencePoints: [{point:7, name:\"点名\", type:\"遥信\", rcd:\"RCD引用\", scd:\"SCD引用\", ied:\"IED\",\n"
            "                    masterPoint:13, masterName:\"主站点\", ioa:100, role:\"pass\", masterApplicable:true, reasons:[], reason:\"隐藏原因\", detail:\"详情\"}]\n"
            "            }\n"
            "            Loader {\n"
            "                anchors.fill: parent\n"
            "                Component.onCompleted: setSource(\"qrc:/qml/coherencepanel.qml\", {colors:theme, validation:validation})\n"
            "            }\n"
            "        \n");
        QVERIFY(root);
        QVERIFY(QTest::qWaitForWindowExposed(root.get()));
        auto *panel = root->findChild<QObject *>("panel_coherence"); QTRY_VERIFY(panel);
        QVERIFY(panel->setProperty("hiddenColumns", QVariantMap{{"10", true}}));
        auto *list = root->findChild<QQuickItem *>("lsv_coherence_results"); QVERIFY(list);
        QVERIFY(list->setProperty("contentX", 400));
        QQuickItem *button = nullptr;
        QTRY_VERIFY((button = findItem(root->contentItem(), "btn_coherence_detail")));
        rightClick(root.get(), button);
        auto *menu = panel->findChild<QObject *>("menu_table_copy"); QVERIFY(menu);
        QTRY_VERIFY(menu->property("visible").toBool());
        QCOMPARE(menu->property("cellText").toString(), QStringLiteral("7"));
        auto *copy = menu->findChild<QObject *>("menu_table_copy_row"); QVERIFY(copy);
        QVERIFY(QMetaObject::invokeMethod(copy, "triggered"));
        QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("7\t点名\t遥信\tRCD引用\tSCD引用\tIED\t13\t主站点\t100\t通过\t隐藏原因"));
        QCOMPARE(warnings.count(), 0);
    }
    void plainCellsKeepEditingAndFreezeValues()
    {
        QQmlEngine engine;
        auto root = window(engine,
            "\n"
            "            property var values: [\"单元格\", \"隐藏数据\"]\n"
            "            property int clicks: 0\n"
            "            Ui.TableCopyMenu { id: sharedCopyMenu; colors: theme }\n"
            "            TextField {\n"
            "                objectName: \"editor\"; width: 220; height: 44; text: \"可编辑\"\n"
            "                Ui.TableCopyHandler { copyMenu: sharedCopyMenu; cellText: parent.text; rowProvider: () => [parent.text, values[1]] }\n"
            "            }\n"
            "            Rectangle {\n"
            "                objectName: \"plain_cell\"; y: 60; width: 220; height: 44\n"
            "                MouseArea { anchors.fill: parent; onClicked: clicks++ }\n"
            "                Ui.TableCopyHandler { copyMenu: sharedCopyMenu; cellText: values[0]; rowProvider: () => values }\n"
            "            }\n"
            "        \n");
        QVERIFY(root);
        QVERIFY(QTest::qWaitForWindowExposed(root.get()));
        auto *item = root->findChild<QQuickItem *>("plain_cell"); QVERIFY(item);
        auto *menu = root->findChild<QObject *>("menu_table_copy"); QVERIFY(menu);
        rightClick(root.get(), item);
        QTRY_VERIFY(menu->property("visible").toBool());
        QCOMPARE(root->property("clicks").toInt(), 0);
        QVERIFY(root->setProperty("values", QStringList{"更新", "更新隐藏"}));
        auto *copy = menu->findChild<QObject *>("menu_table_copy_row"); QVERIFY(copy);
        QVERIFY(QMetaObject::invokeMethod(copy, "triggered"));
        QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("单元格\t隐藏数据"));
        QVERIFY(QMetaObject::invokeMethod(menu, "close"));
        auto *editor = root->findChild<QQuickItem *>("editor"); QVERIFY(editor);
        rightClick(root.get(), editor);
        QTRY_VERIFY(menu->property("visible").toBool());
        QCOMPARE(editor->property("text").toString(), QStringLiteral("可编辑"));
        auto *copyCell = qobject_cast<QQuickItem *>(menu->findChild<QObject *>("menu_table_copy_cell")); QVERIFY(copyCell);
        QTest::mouseClick(root.get(), Qt::LeftButton, Qt::NoModifier,
            copyCell->mapToScene(QPointF(copyCell->width() / 2, copyCell->height() / 2)).toPoint());
        QTRY_VERIFY(!menu->property("visible").toBool());
        QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("可编辑"));
        editor->forceActiveFocus();
        QTest::keyClick(root.get(), Qt::Key_End);
        QTest::keyClick(root.get(), Qt::Key_X);
        QCOMPARE(editor->property("text").toString(), QStringLiteral("可编辑x"));
    }
};

QTEST_MAIN(QmlTableCopyTest)
#include "qmltablecopytest.moc"
