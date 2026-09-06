// 独立主题服务与真实菜单测试；只使用临时设置，不启动主程序。
#include "themepreviewtest.h"
#include "ui/widgets/themepreviewbutton.h"
#include "ui/theme/thememanager.h"
#include "ui/theme/themestyle.h"

#include <powercomm/equipmenticons/EquipmentIcons.h>

#include <QAction>
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QMenu>
#include <QPushButton>
#include <QSignalSpy>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

void ThemePreviewTest::initTestCase()
{
    powercomm::equipmenticons::initialize();
    // Windows offscreen 平台不枚举系统字体，截图验证可显式注入本机字体。
    const QString fontPath = qEnvironmentVariable("PMG_THEME_FONT");
    if (!fontPath.isEmpty()) {
        const int id = QFontDatabase::addApplicationFont(fontPath);
        QVERIFY(id >= 0);
        qApp->setFont(QFont(QFontDatabase::applicationFontFamilies(id).first(), 10));
    }
}

void ThemePreviewTest::cleanup()
{
    // 每个用例恢复标准主题，不让全局 QApplication 状态串扰下一用例。
    const auto standard = loadThemeStyle(AppTheme::Standard);
    QVERIFY(standard);
    qApp->setPalette(standard->palette);
    qApp->setStyleSheet(standard->styleSheet);
    qApp->setProperty("appTheme", "standard");
}

void ThemePreviewTest::resourcesAndDefaultSelection()
{
    ThemePreviewButton button;
    QCOMPARE(button.size(), QSize(44, 34));
    QCOMPARE(button.popupMode(), QToolButton::InstantPopup);
    QVERIFY(!button.icon().isNull());
    const auto actions = button.menu()->actions();
    QCOMPARE(actions.size(), 3);
    QCOMPARE(actions[0]->text(), QStringLiteral("标准"));
    QCOMPARE(actions[1]->text(), QStringLiteral("浅色模式"));
    QCOMPARE(actions[2]->text(), QStringLiteral("深色模式"));
    QVERIFY(actions[0]->isChecked());
    QVERIFY(!actions[1]->isChecked());
    QVERIFY(!actions[2]->isChecked());
    QCOMPARE(button.currentTheme(), AppTheme::Standard);
    for (const auto *action : actions)
        QVERIFY(!action->icon().isNull());
    QCOMPARE(actions[0]->property("themeIcon").toString(), QStringLiteral("palettemenu"));
    QCOMPARE(QPixmap(QStringLiteral(":/theme/palette.svg")).size(), QSize(30, 20));
    QCOMPARE(QPixmap(QStringLiteral(":/theme/palettemenu.svg")).size(), QSize(18, 18));
    QCOMPARE(QPixmap(QStringLiteral(":/theme/sun.svg")).size(), QSize(18, 18));
    QCOMPARE(QPixmap(QStringLiteral(":/theme/moon.svg")).size(), QSize(18, 18));
    QVERIFY(!QPixmap(QStringLiteral(":/theme/check.svg")).isNull());
}

void ThemePreviewTest::consolidatedResourceAliases()
{
    // 资源合并不能改变已有调用路径；同时检查导入图标和许可证没有遗漏。
    const QStringList equipmentIcons{
        ":/equipment/primary/transformer.svg", ":/equipment/primary/circuitbreaker.svg",
        ":/equipment/primary/disconnector.svg", ":/equipment/primary/earthingswitch.svg",
        ":/equipment/primary/busbar.svg", ":/equipment/primary/currenttransformer.svg",
        ":/equipment/primary/voltagetransformer.svg", ":/equipment/primary/surgearrester.svg",
        ":/equipment/primary/reactor.svg", ":/equipment/primary/capacitor.svg",
        ":/equipment/primary/gis.svg",
        ":/equipment/secondary/protection.svg", ":/equipment/secondary/measurementcontrol.svg",
        ":/equipment/secondary/intelligentterminal.svg", ":/equipment/secondary/mergingunit.svg",
        ":/equipment/secondary/automatictransfer.svg", ":/equipment/secondary/faultrecorder.svg",
        ":/equipment/secondary/synchronizing.svg", ":/equipment/secondary/energymeter.svg",
        ":/equipment/secondary/protectioncontrol.svg", ":/equipment/secondary/dcmonitoring.svg",
        ":/equipment/secondary/networkrecording.svg",
        ":/equipment/automation/monitoringbackend.svg", ":/equipment/automation/telecontrol.svg",
        ":/equipment/automation/gateway.svg", ":/equipment/automation/switch.svg",
        ":/equipment/automation/router.svg", ":/equipment/automation/firewall.svg",
        ":/equipment/automation/verticalencryption.svg", ":/equipment/automation/timesync.svg",
        ":/equipment/automation/scadaserver.svg", ":/equipment/automation/protocolconverter.svg",
        ":/equipment/auxiliary/dcpanel.svg", ":/equipment/auxiliary/battery.svg",
        ":/equipment/auxiliary/ups.svg", ":/equipment/auxiliary/fireprotection.svg",
        ":/equipment/auxiliary/bulletcamera.svg", ":/equipment/auxiliary/domecamera.svg",
        ":/equipment/auxiliary/accesscontrol.svg",
        ":/equipment/auxiliary/airconditioner.svg", ":/equipment/auxiliary/environmentmonitoring.svg",
        ":/equipment/auxiliary/oilchromatography.svg", ":/equipment/auxiliary/sf6monitoring.svg",
        ":/equipment/auxiliary/waterimmersion.svg", ":/equipment/auxiliary/windspeed.svg",
        ":/equipment/auxiliary/winddirection.svg", ":/equipment/auxiliary/temperaturehumidity.svg",
        ":/equipment/auxiliary/smoke.svg", ":/equipment/auxiliary/infraredintrusion.svg",
        ":/equipment/auxiliary/doorcontact.svg", ":/equipment/auxiliary/illuminance.svg",
        ":/equipment/auxiliary/rainsnow.svg", ":/equipment/auxiliary/auxiliarycontroller.svg",
        ":/equipment/auxiliary/oxygensensor.svg", ":/equipment/auxiliary/hydrogensensor.svg",
        ":/equipment/auxiliary/waterlevelsensor.svg", ":/equipment/auxiliary/lightingcontroller.svg",
        ":/equipment/auxiliary/firealarmcontroller.svg", ":/equipment/auxiliary/nvr.svg",
        ":/equipment/auxiliary/inspectionrobot.svg"};
    const QStringList paths{
        ":/resources/qss/qss.qss", ":/resources/appicon.svg",
        ":/resources/stategrid_h1_green.svg", ":/resources/stategrid_h1_white.svg",
        ":/resources/wiscomlogo.png",
        ":/dict/device.dict", ":/p61850/basic_type.txt",
        ":/theme/light.json", ":/theme/dark.json", ":/theme/light.qss", ":/theme/dark.qss",
        ":/theme/palette.svg", ":/theme/palettemenu.svg", ":/theme/sun.svg",
        ":/theme/moon.svg", ":/theme/check.svg",
        ":/import/importpage.qss", ":/import/document.svg", ":/import/location.svg",
        ":/import/eye.svg", ":/import/upload.svg", ":/import/info.svg", ":/import/chartcolumn.svg",
        ":/import/fluentlicense.txt", ":/import/lucidelicense.txt"};
    for (const auto &path : paths + equipmentIcons) {
        QFile resource(path);
        QVERIFY2(resource.open(QIODevice::ReadOnly), qPrintable(path));
        QVERIFY2(resource.size() > 0, qPrintable(path));
    }
    for (const auto &path : equipmentIcons)
        QCOMPARE(QPixmap(path).size(), QSize(64, 64));
    QVERIFY(!QFile::exists(":/theme/missing-resource.svg"));
}

void ThemePreviewTest::unboundButtonOnlyRequestsTheme()
{
    ThemePreviewButton button;
    const QPalette originalPalette = qApp->palette();
    const QString originalStyles = qApp->styleSheet();
    const auto actions = button.menu()->actions();
    QSignalSpy triggered(button.menu(), &QMenu::triggered);
    QSignalSpy requested(&button, &ThemePreviewButton::themeRequested);
    actions[1]->trigger();
    QCOMPARE(triggered.count(), 1);
    QCOMPARE(requested.count(), 1);
    QCOMPARE(requested.first().first().value<AppTheme>(), AppTheme::Light);
    QVERIFY(!actions[0]->isChecked());
    QVERIFY(actions[1]->isChecked());
    // 重复选择保持互斥，关闭/重建控件不保存选中状态。
    actions[1]->trigger();
    QVERIFY(actions[1]->isChecked());
    QCOMPARE(qApp->palette(), originalPalette);
    QCOMPARE(qApp->styleSheet(), originalStyles);
    ThemePreviewButton anotherButton;
    QVERIFY(anotherButton.menu()->actions()[0]->isChecked());
}

void ThemePreviewTest::themeResources_data()
{
    QTest::addColumn<AppTheme>("theme");
    QTest::addColumn<QString>("id");
    QTest::addColumn<QColor>("background");
    QTest::newRow("standard") << AppTheme::Standard << QString("standard") << QColor("#222d5a");
    QTest::newRow("light") << AppTheme::Light << QString("light") << QColor("#f7f9fc");
    QTest::newRow("dark") << AppTheme::Dark << QString("dark") << QColor("#11171e");
}

void ThemePreviewTest::themeResources()
{
    QFETCH(AppTheme, theme); QFETCH(QString, id); QFETCH(QColor, background);
    QCOMPARE(appThemeId(theme), id);
    QVERIFY(appThemeFromId(id));
    QCOMPARE(*appThemeFromId(id), theme);
    QString error;
    const auto style = loadThemeStyle(theme, &error);
    QVERIFY2(style, qPrintable(error)); // 每个标准颜色都必须在浅/深色板中有映射。
    QCOMPARE(style->palette.color(QPalette::Window), background);
    QFile standard(":/resources/qss/qss.qss");
    QVERIFY(standard.open(QIODevice::ReadOnly));
    const auto original = QString::fromUtf8(standard.readAll());
    if (theme == AppTheme::Standard) QCOMPARE(style->styleSheet, original);
    else {
        QVERIFY(style->styleSheet != original);
        QVERIFY(!style->styleSheet.contains("#222d5a"));
        QVERIFY(!style->styleSheet.contains("#0a235c"));
        QVERIFY(!style->styleSheet.contains("#0d2b63"));
    }
}

void ThemePreviewTest::invalidPalette_data()
{
    QTest::addColumn<QString>("source");
    QTest::addColumn<QByteArray>("json");
    const QString source = "QWidget { color: #123456; }";
    QTest::newRow("empty-style") << QString() << QByteArray();
    QTest::newRow("whitespace-style") << QString(" \n") << QByteArray();
    QTest::newRow("malformed-json") << source << QByteArray("{");
    QTest::newRow("wrong-root") << source << QByteArray("[]");
    QTest::newRow("missing-object") << source << QByteArray("{}");
    QTest::newRow("unmapped-color") << source << QByteArray(R"({"colors":{}})");
    QTest::newRow("bad-value") << source << QByteArray(R"({"colors":{"#123456":"red"}})");
    QTest::newRow("bad-key") << source << QByteArray(R"({"colors":{"invalid":"#ffffff"}})");
    QTest::newRow("non-string") << source << QByteArray(R"({"colors":{"#123456":42}})");
}

void ThemePreviewTest::invalidPalette()
{
    QFETCH(QString, source); QFETCH(QByteArray, json);
    QString error;
    QVERIFY(!composeThemeStyle(source, json, QString(), &error));
    QVERIFY(!error.isEmpty());
}

void ThemePreviewTest::singlePassColorReplacement()
{
    // 转换目标同时也是源色时不可被再次替换；支持标准 QSS 中的大写十六进制。
    const QString source = "QWidget { color:#AABBCC; background:#ddeeff; padding:9px; }";
    const auto style = composeThemeStyle(source,
        R"({"colors":{"#aabbcc":"#ddeeff","#ddeeff":"#112233"}})", "/* extra */");
    QVERIFY(style);
    QCOMPARE(style->styleSheet,
        QString("QWidget { color:#ddeeff; background:#112233; padding:9px; }\n/* extra */"));
    QVERIFY(!appThemeFromId("unknown"));
    QVERIFY(!appThemeFromId(QString()));
    QVERIFY(appThemeId(static_cast<AppTheme>(99)).isEmpty());
}

void ThemePreviewTest::settingsAndBoundButtons()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath("appearance.ini");
    {
        QSettings settings(path, QSettings::IniFormat);
        settings.setValue("unrelated/value", 42);
        settings.setValue("appearance/theme", "unknown-old-theme");
        ThemeManager manager(*qApp, settings);
        QCOMPARE(ThemeManager::applicationInstance(), &manager);
        QVERIFY(manager.restore());
        QCOMPARE(manager.currentTheme(), AppTheme::Standard);
        ThemePreviewButton first, second;
        manager.bind(&first); manager.bind(&second); manager.bind(nullptr);
        // 显式选择标准应修复未知设置值，即使视觉上没有变化。
        first.menu()->actions()[0]->trigger();
        QCOMPARE(settings.value("appearance/theme").toString(), QString("standard"));
        QSignalSpy changed(&manager, &ThemeManager::themeChanged);
        for (int index : {1, 2, 0, 1}) {
            first.menu()->actions()[index]->trigger();
            const auto theme = first.menu()->actions()[index]->data().value<AppTheme>();
            QCOMPARE(manager.currentTheme(), theme);
            QCOMPARE(second.currentTheme(), theme);
            QCOMPARE(first.currentTheme(), theme);
            QVERIFY(second.menu()->actions()[index]->isChecked());
            QCOMPARE(settings.value("appearance/theme").toString(), appThemeId(theme));
            QCOMPARE(qApp->property("appTheme").toString(), appThemeId(theme));
            for (int other = 0; other < 3; ++other)
                QCOMPARE(first.menu()->actions()[other]->isChecked(), other == index);
        }
        QCOMPARE(changed.count(), 4);
        first.menu()->actions()[1]->trigger();
        QCOMPARE(changed.count(), 4); // 重复选择不重复 polish 所有窗口。
        ThemePreviewButton late;
        manager.bind(&late);
        QCOMPARE(late.currentTheme(), AppTheme::Light);
        QCOMPARE(settings.value("unrelated/value").toInt(), 42);
    }
    QVERIFY(!ThemeManager::applicationInstance());
    // 模拟退出再启动，独立 QSettings 实例从临时磁盘设置恢复。
    QSettings restored(path, QSettings::IniFormat);
    ThemeManager manager(*qApp, restored);
    QVERIFY(manager.restore());
    QCOMPARE(manager.currentTheme(), AppTheme::Light);
    QCOMPARE(qApp->palette().color(QPalette::Window), QColor("#f7f9fc"));
}

void ThemePreviewTest::invalidThemeDoesNotMutateApplication()
{
    QTemporaryDir directory;
    QSettings settings(directory.filePath("appearance.ini"), QSettings::IniFormat);
    ThemeManager manager(*qApp, settings);
    QVERIFY(manager.restore());
    QCOMPARE(manager.currentTheme(), AppTheme::Standard);
    QVERIFY(!settings.contains("appearance/theme"));
    QVERIFY(manager.setTheme(AppTheme::Dark));
    const auto style = qApp->styleSheet();
    const auto palette = qApp->palette();
    QSignalSpy failed(&manager, &ThemeManager::themeChangeFailed);
    QSignalSpy changed(&manager, &ThemeManager::themeChanged);
    QVERIFY(!manager.setTheme(static_cast<AppTheme>(99)));
    QCOMPARE(failed.count(), 1);
    QCOMPARE(changed.count(), 0);
    QCOMPARE(qApp->styleSheet(), style);
    QCOMPARE(qApp->palette(), palette);
    QCOMPARE(settings.value("appearance/theme").toString(), QString("dark"));
}

void ThemePreviewTest::menuSmokeAndVisualCapture_data()
{
    themeResources_data();
}

void ThemePreviewTest::menuSmokeAndVisualCapture()
{
    QFETCH(AppTheme, theme); QFETCH(QString, id);
    QTemporaryDir directory;
    QSettings settings(directory.filePath("appearance.ini"), QSettings::IniFormat);
    ThemeManager manager(*qApp, settings);
    QVERIFY(manager.setTheme(theme));
    QWidget header;
    header.setObjectName(QStringLiteral("MainWindow"));
    QHBoxLayout layout(&header);
    QPushButton apps(QStringLiteral("进入主页"));
    ThemePreviewButton button;
    manager.bind(&button);
    layout.addStretch();
    layout.addWidget(&apps);
    layout.addWidget(&button);
    header.resize(330, 66);
    header.show();
    QTRY_VERIFY(header.isVisible());
    button.menu()->popup(button.mapToGlobal(QPoint(button.width() - 210, button.height() + 4)));
    QTRY_VERIFY(button.menu()->isVisible());
    for (auto *action : button.menu()->actions())
        QVERIFY(button.menu()->actionGeometry(action).height() >= 30);

    const QString captureDir = qEnvironmentVariable("PMG_THEME_CAPTURE_DIR");
    if (!captureDir.isEmpty()) {
        QVERIFY(QDir().mkpath(captureDir));
        QVERIFY(header.grab().save(captureDir + "/header-" + id + ".png"));
        QVERIFY(button.menu()->grab().save(captureDir + "/menu-" + id + ".png"));
    }
    button.menu()->hide();
    QVERIFY(!button.menu()->isVisible());
}

QTEST_MAIN(ThemePreviewTest)
