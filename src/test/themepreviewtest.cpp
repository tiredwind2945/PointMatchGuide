// 主题入口仅有展示交互：验证资源、菜单勾选和弹出行为，不启动主程序。
#include "custom_widgets/themepreviewbutton.h"

#include <QAction>
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QMenu>
#include <QPushButton>
#include <QSignalSpy>
#include <QtTest>

class ThemePreviewTest : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase();
    void resourcesAndDefaultSelection();
    void previewDoesNotChangeApplicationTheme();
    void menuSmokeAndVisualCapture();
};

void ThemePreviewTest::initTestCase()
{
    // Windows offscreen 平台不枚举系统字体，截图验证可显式注入本机字体。
    const QString fontPath = qEnvironmentVariable("PMG_THEME_FONT");
    if (!fontPath.isEmpty()) {
        const int id = QFontDatabase::addApplicationFont(fontPath);
        QVERIFY(id >= 0);
        qApp->setFont(QFont(QFontDatabase::applicationFontFamilies(id).first(), 10));
    }
}

void ThemePreviewTest::resourcesAndDefaultSelection()
{
    ThemePreviewButton button;
    QCOMPARE(button.size(), QSize(44, 34));
    QCOMPARE(button.popupMode(), QToolButton::InstantPopup);
    QVERIFY(!button.icon().isNull());
    const auto actions = button.menu()->actions();
    QCOMPARE(actions.size(), 2);
    QCOMPARE(actions[0]->text(), QStringLiteral("浅色模式"));
    QCOMPARE(actions[1]->text(), QStringLiteral("深色模式"));
    QVERIFY(actions[0]->isChecked());
    QVERIFY(!actions[1]->isChecked());
    for (const auto *action : actions)
        QVERIFY(!action->icon().isNull());
    QVERIFY(!QPixmap(QStringLiteral(":/theme/check.svg")).isNull());
}

void ThemePreviewTest::previewDoesNotChangeApplicationTheme()
{
    ThemePreviewButton button;
    const QPalette originalPalette = qApp->palette();
    const QString originalStyles = qApp->styleSheet();
    const auto actions = button.menu()->actions();
    QSignalSpy triggered(button.menu(), &QMenu::triggered);
    actions[1]->trigger();
    QCOMPARE(triggered.count(), 1);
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

void ThemePreviewTest::menuSmokeAndVisualCapture()
{
    // 复用真实主窗口 QSS 验证局部按钮样式不受全局深色样式干扰。
    QFile styleFile(QStringLiteral(PMG_THEME_SOURCE_DIR "/resources/qss/qss.qss"));
    QVERIFY(styleFile.open(QIODevice::ReadOnly));
    QWidget header;
    header.setObjectName(QStringLiteral("MainWindow"));
    header.setStyleSheet(QString::fromUtf8(styleFile.readAll()));
    QHBoxLayout layout(&header);
    QPushButton apps(QStringLiteral("全部应用"));
    ThemePreviewButton button;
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
        QVERIFY(header.grab().save(captureDir + QStringLiteral("/header.png")));
        QVERIFY(button.menu()->grab().save(captureDir + QStringLiteral("/menu.png")));
    }
    button.menu()->hide();
    QVERIFY(!button.menu()->isVisible());
}

QTEST_MAIN(ThemePreviewTest)
#include "themepreviewtest.moc"
