#include "ui/widgets/tableclipboard.h"
#include "pointmatch/common/models/pointmatchtablemodel.h"

#include <QClipboard>
#include <QMimeData>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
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
        QCOMPARE(menu->property("cellText").toString(), QString());
        copy = menu->findChild<QObject *>("menu_table_copy_cell"); QVERIFY(copy);
        QVERIFY(QMetaObject::invokeMethod(copy, "triggered"));
        QCOMPARE(QGuiApplication::clipboard()->text(), QString());
        copy = menu->findChild<QObject *>("menu_table_copy_row"); QVERIFY(copy);
        QVERIFY(QMetaObject::invokeMethod(copy, "triggered"));
        QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("新行\t\t隐藏 Reference\t尾列"));
        QVERIFY(QMetaObject::invokeMethod(menu, "close"));
        QTest::mouseClick(root.get(), Qt::LeftButton, Qt::NoModifier,
            cell(view, 0)->mapToScene(QPointF(20, 20)).toPoint());
        QCOMPARE(clicked.count(), 1);
        model.load({"名称", "选项", "引用", "尾列"}, {});
        QTRY_COMPARE(view->property("rows").toInt(), 0);
        rightClick(root.get(), view);
        QVERIFY(!menu->property("visible").toBool());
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
