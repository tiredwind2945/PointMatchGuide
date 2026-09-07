#include "uistyletest.h"
#include "ui_mainwindow.h"
#include "ui/widgets/windowchrome.h"
#include "ui_projectmanagerdialog.h"
#include "ui_projecteditdialog.h"
#include "ui_logindialog.h"
#include "ui_usermanagerdialog.h"
#include "ui_masteroffsetdialog.h"
#include "ui/pages/import/importpagewidget.h"
#include "ui/pages/import/importfilerow.h"
#include "ui/widgets/stepbar.h"
#include "ui/widgets/wrappinglabel.h"
#include "ui/widgets/themepreviewbutton.h"
#include "ui/theme/themedicon.h"
#include "ui/theme/thememanager.h"
#include <QtTest>
#include <QtWidgets>

namespace {
void settle(QWidget &widget, const QSize &size)
{
    widget.resize(size);
    widget.show();
    QTest::qWait(60); // Deferred import-page width calculation and layout requests.
}
void prepareMain(Ui::MainWindow &ui)
{
    // 顶栏布局使用与主窗口一致的 Logo 尺寸和入口显隐。
    ui.lbl_logo->setPixmap(QPixmap(":/resources/wiscomlogo.png")
        .scaled(150,50,Qt::KeepAspectRatio,Qt::SmoothTransformation));
    ui.lbl_titlebar_icon->setPixmap(QPixmap(":/resources/appicon.svg")
        .scaled(24,24,Qt::KeepAspectRatio,Qt::SmoothTransformation));
    ui.btn_login->hide();
#if !defined(Q_OS_LINUX) && !defined(Q_OS_WIN)
    ui.frm_window_titlebar->hide();
#endif
    ui.stepBar->setStepTitles({QStringLiteral("数据导入"),QStringLiteral("静态校验"),
        QStringLiteral("通道配置"),QStringLiteral("自动对点"),QStringLiteral("验收报告")});
}

// Render explicit states without moving the desktop cursor or activating windows.
QImage buttonImage(QAbstractButton &button, QStyle::State state)
{
    button.setEnabled(state.testFlag(QStyle::State_Enabled));
    button.ensurePolished();
    QImage image(button.size(),QImage::Format_ARGB32_Premultiplied);
    image.fill(QColor("#222d5a"));
    QPainter painter(&image);
    if (qobject_cast<QToolButton *>(&button)) {
        QStyleOptionToolButton option;
        option.initFrom(&button);
        option.state = state;
        option.text = button.text();
        option.toolButtonStyle = Qt::ToolButtonTextOnly;
        option.subControls = QStyle::SC_ToolButton;
        option.activeSubControls = QStyle::SC_ToolButton;
        button.style()->drawComplexControl(QStyle::CC_ToolButton,&option,&painter,&button);
    } else {
        QStyleOptionButton option;
        option.initFrom(&button);
        option.state = state;
        option.text = button.text();
        button.style()->drawControl(QStyle::CE_PushButton,&option,&painter,&button);
    }
    return image;
}
}

void UiStyleTest::initTestCase()
{
    QString font = qEnvironmentVariable("PMG_STYLE_FONT");
#ifdef Q_OS_WIN
    // Windows offscreen 不枚举系统字体；CTest 默认也加载中文字体。
    if (font.isEmpty()) font = QDir(qEnvironmentVariable("WINDIR")).filePath("Fonts/msyh.ttc");
#endif
    if (!font.isEmpty()) {
        const int id = QFontDatabase::addApplicationFont(font);
        QVERIFY(id >= 0);
        qApp->setFont(QFont(QFontDatabase::applicationFontFamilies(id).first(),10));
    }
    const QString file = qEnvironmentVariable("PMG_STYLE_QSS",
        QStringLiteral(PMG_STYLE_SOURCE_DIR "/resources/qss/qss.qss"));
    QFile style(file);
    QVERIFY(style.open(QIODevice::ReadOnly));
    qApp->setStyleSheet(QString::fromUtf8(style.readAll()));
    m_captureDir = qEnvironmentVariable("PMG_STYLE_CAPTURE_DIR");
    if (!m_captureDir.isEmpty()) QVERIFY(QDir().mkpath(m_captureDir));
}

void UiStyleTest::saveSnapshot(QWidget &widget, const QString &name)
{
    if (!m_captureDir.isEmpty())
        QVERIFY(widget.grab().save(QDir(m_captureDir).filePath(name + ".png")));
}

void UiStyleTest::formSnapshots()
{
    QWidget window;
    Ui::MainWindow ui;
    ui.setupUi(&window);
    prepareMain(ui);
    WindowChrome mainChrome(&window, ui.frm_window_titlebar, ui.lbl_window_title,
                            ui.btn_window_minimize, ui.btn_window_maximize,
                            ui.btn_window_close);
    for (int page = 0; page < ui.stk_main->count(); ++page) {
        ui.stk_main->setCurrentIndex(page);
        ui.stepBar->setCurrentStep(page+1);
        settle(window,QSize(1487,850));
        saveSnapshot(window,QString("main-%1").arg(page));
        qInfo() << "page" << page << "size" << window.size()
                << "minimum" << window.minimumSizeHint();
    }
    // Designer forms only: no recent-project database or login is accessed.
    QDialog projects;
    Ui::ProjectManagerDialog projectUi;
    projectUi.setupUi(&projects);
    projectUi.project_list->addItems({QStringLiteral("样例变电站 · 主厂站对点"),QStringLiteral("备用工程")});
    projectUi.project_list->setCurrentRow(0);
    projectUi.lbl_detailtitle->setText(QStringLiteral("样例变电站"));
    projectUi.lbl_stationval->setText(QStringLiteral("样例 220kV 变电站"));
    projectUi.lbl_descval->setText(QStringLiteral("自动对点工程：导入配置、校验点表并生成验收报告。"));
    projectUi.lbl_modeval->setText(QStringLiteral("主厂站对点"));
    projectUi.lbl_scdpathval->setText(QStringLiteral("D:/projects/sample/station.scd"));
    projectUi.splitter->setSizes({3000,6000});
    settle(projects,QSize(1100,720));
    saveSnapshot(projects,"projects");
    QDialog edit; Ui::ProjectEditDialog editUi; editUi.setupUi(&edit);
    settle(edit,edit.size()); saveSnapshot(edit,"projectedit");
    QDialog login; Ui::LoginDialog loginUi; loginUi.setupUi(&login);
    settle(login,login.size()); saveSnapshot(login,"login");
    QDialog users; Ui::UserManagerDialog usersUi; usersUi.setupUi(&users);
    settle(users,users.size()); saveSnapshot(users,"users");
    QDialog offset; Ui::MasterOffsetDialog offsetUi; offsetUi.setupUi(&offset);
    settle(offset,offset.size()); saveSnapshot(offset,"offset");
}

void UiStyleTest::typographyAndEditors()
{
    QDialog window;
    QVBoxLayout layout(&window);
    QLabel body(QStringLiteral("正文与数据表分开控制"));
    QLabel title(QStringLiteral("页面标题")); title.setProperty("role","pageTitle");
    QGroupBox group(QStringLiteral("分组标题"));
    QPushButton button(QStringLiteral("操作按钮"));
    QLineEdit input(QStringLiteral("输入值"));
    QTableWidget table(1,1);
    table.verticalHeader()->setDefaultSectionSize(24);
    auto editor = std::make_unique<QLineEdit>();
    auto *editorPtr = editor.get();
    table.setCellWidget(0,0,editor.release());
    for (auto *widget : QList<QWidget *>{&body,&title,&group,&button,&input,&table})
        layout.addWidget(widget);
    settle(window,QSize(800,500));
    QCOMPARE(body.font().pixelSize(),16);
    QCOMPARE(title.font().pixelSize(),24);
    QCOMPARE(group.font().pixelSize(),18);
    QCOMPARE(table.font().pixelSize(),13);
    QCOMPARE(table.horizontalHeader()->font().pixelSize(),13);
    QCOMPARE(editorPtr->font().pixelSize(),13);
    QCOMPARE(table.rowHeight(0),24);
    QVERIFY(button.height() >= 36);
    QVERIFY(input.height() >= 34);
    QVERIFY(editorPtr->minimumSizeHint().height() <= 24);
    button.setEnabled(false);
    QCOMPARE(button.palette().color(QPalette::Disabled,QPalette::ButtonText),QColor("#718bb0"));
}

void UiStyleTest::projectDetailsAndSmallWindow()
{
    QDialog dialog;
    Ui::ProjectManagerDialog ui;
    ui.setupUi(&dialog);
    ui.lbl_descval->setText(QString(400,QChar(0x7AD9)));
    ui.lbl_scdpathval->setText("D:/" + QString(250,QChar('a')) + "/station.scd");
    settle(dialog,QSize(920,620));
    QCOMPARE(ui.lbl_descval->font().pixelSize(),16);
    QCOMPARE(ui.lbl_descval->sizePolicy().horizontalPolicy(),QSizePolicy::Expanding);
    QCOMPARE(ui.lbl_detailtitle->font().pixelSize(),20);
    auto *area = dialog.findChild<QScrollArea *>("sa_project_details");
    QVERIFY(area);
    QVERIFY(area->verticalScrollBar()->maximum() > 0);
    QCOMPARE(area->horizontalScrollBar()->maximum(),0);
    QVERIFY(ui.lbl_descval->height() >= ui.lbl_descval->heightForWidth(ui.lbl_descval->width()));
    QVERIFY(ui.lbl_scdpathval->height() >= ui.lbl_scdpathval->heightForWidth(ui.lbl_scdpathval->width()));
    QVERIFY(dialog.rect().contains(ui.btn_openproject->mapTo(&dialog,QPoint(0,0))));
    QVERIFY(dialog.rect().contains(ui.btn_openproject->mapTo(&dialog,ui.btn_openproject->rect().bottomRight())));
    saveSnapshot(dialog,"projects-small-long");
}

void UiStyleTest::importLayout()
{
    ImportPageWidget page;
    ImportFileStatus status;
    status.filePath = "station.scd";
    status.fileName = QStringLiteral("站点配置.scd");
    status.pointCounts = {{QStringLiteral("遥信"),1280},{QStringLiteral("遥测"),640}};
    page.setFileStatus(1,status,true,false);
    for (const QSize size : {QSize(1774,887),QSize(1280,720),QSize(920,620),QSize(720,480)}) {
        settle(page,size);
        auto *area = page.findChild<QScrollArea *>("sa_import");
        const auto rows = page.findChildren<ImportFileRow *>();
        QCOMPARE(rows.size(),4);
        const int x = rows.first()->viewButton()->mapTo(&page,QPoint()).x();
        for (const auto *row : rows) {
            QCOMPARE(row->viewButton()->mapTo(&page,QPoint()).x(),x);
            QVERIFY(row->viewButton()->mapTo(row,QPoint()).x()+row->viewButton()->width() <= row->width());
        }
        if (size.width()>=920) QCOMPARE(area->horizontalScrollBar()->maximum(),0);
        else QVERIFY(area->horizontalScrollBar()->maximum()>0);
        QCOMPARE(page.grab().toImage().pixelColor(2,2),QColor("#222d5a"));
        saveSnapshot(page,QString("import-%1").arg(size.width()));
    }
}

void UiStyleTest::stepBarBounds()
{
    StepBar bar;
    bar.setStepTitles({QStringLiteral("数据导入"),QStringLiteral("静态校验"),
        QStringLiteral("通道配置"),QStringLiteral("自动对点"),QStringLiteral("验收报告")});
    settle(bar,QSize(900,64));
    QSignalSpy clicks(&bar,&StepBar::stepClicked);
    QTest::mouseClick(&bar,Qt::LeftButton,Qt::NoModifier,QPoint(810,32));
    QCOMPARE(clicks.count(),1);
    QCOMPARE(clicks.first().first().toInt(),5);
    bar.setStepCount(0); // Invalid count must not divide by zero during painting.
    bar.setCurrentStep(100);
    bar.grab();
    bar.setStepCount(5);
    bar.setCurrentStep(-1);
    bar.resize(320,64);
    bar.grab(); // Long titles are elided, never drawn into a neighbouring step.
}

void UiStyleTest::wrappingLabelTextAndResize()
{
    WrappingLabel label;
    label.setText(QString());
    QVERIFY(label.heightForWidth(0)>0);
    const QString original = "D:/"+QString(250,QChar('a'))+"/station.scd\n"+QStringLiteral("第二行说明");
    label.setText(original);
    settle(label,QSize(260,100));
    const int narrowHeight = label.minimumHeight();
    QVERIFY(narrowHeight>label.fontMetrics().lineSpacing()*3);
    QCOMPARE(label.text(),original); // 显示换行不插入软换行字符，不修改原始路径。
    label.resize(520,label.height());
    QTest::qWait(30);
    QVERIFY(label.minimumHeight()<narrowHeight);
    label.setText(QStringLiteral("短说明"));
    QTest::qWait(30);
    QCOMPARE(label.minimumHeight(),label.heightForWidth(label.width()));
    label.setProperty("text",QStringLiteral("属性更新\n同样换行"));
    QTest::qWait(30);
    QVERIFY(label.minimumHeight()>=2*label.fontMetrics().height());
}

void UiStyleTest::smallMainPages()
{
    QWidget window;
    Ui::MainWindow ui;
    ui.setupUi(&window);
    prepareMain(ui);
    WindowChrome mainChrome(&window, ui.frm_window_titlebar, ui.lbl_window_title,
                            ui.btn_window_minimize, ui.btn_window_maximize,
                            ui.btn_window_close);
    for (int page=0;page<ui.stk_main->count();++page) {
        ui.stk_main->setCurrentIndex(page);
        settle(window,QSize(1280,720));
        QCOMPARE(window.size(),QSize(1280,720));
        QCOMPARE(ui.stk_main->x(),9); // 不重复添加窗口边框 padding。
        QVERIFY(window.rect().contains(ui.stk_main->geometry()));
        saveSnapshot(window,QString("main-small-%1").arg(page));
    }
    QCOMPARE(ui.lbl_overview_title->font().pixelSize(),24);
    QCOMPARE(ui.lbl_rpt_title->font().pixelSize(),24);
    QCOMPARE(ui.lbl_rpt_total->font().pixelSize(),28);
}

void UiStyleTest::windowChromeState()
{
    QWidget window;
    Ui::MainWindow ui;
    ui.setupUi(&window);
    prepareMain(ui);
    ui.frm_window_titlebar->show();
    window.setWindowTitle(QStringLiteral("自动对点向导 — 示例工程 【顺序转发】"));

    WindowChrome chrome(&window, ui.frm_window_titlebar, ui.lbl_window_title,
                        ui.btn_window_minimize, ui.btn_window_maximize,
                        ui.btn_window_close);
    QCOMPARE(ui.lbl_window_title->text(), window.windowTitle());
    QVERIFY(!ui.btn_window_minimize->icon().isNull());
    QVERIFY(!ui.btn_window_maximize->icon().isNull());
    QVERIFY(!ui.btn_window_close->icon().isNull());
#if defined(Q_OS_LINUX) || defined(Q_OS_WIN)
    QCOMPARE(window.findChildren<QWidget *>(
                 QStringLiteral("window_resize_handle")).size(), 8);
#else
    QVERIFY(window.findChildren<QWidget *>(QStringLiteral("window_resize_handle")).isEmpty());
#endif

    window.setWindowTitle(QStringLiteral("已更新标题"));
    QCOMPARE(ui.lbl_window_title->text(), QStringLiteral("已更新标题"));
    QCOMPARE(ui.lbl_window_title->toolTip(), QStringLiteral("已更新标题"));

    window.setWindowTitle(QString(400, QLatin1Char('W')));
    QVERIFY(window.minimumSizeHint().width() <= 800);
    window.setWindowTitle(QStringLiteral("已更新标题"));

    settle(window, QSize(1280, 720));
    saveSnapshot(window, QStringLiteral("window-chrome"));
    QTest::mouseClick(ui.btn_window_maximize, Qt::LeftButton);
    QTRY_VERIFY(window.isMaximized());
    QCOMPARE(ui.btn_window_maximize->toolTip(), QStringLiteral("还原"));
    for (QWidget *handle : window.findChildren<QWidget *>(
             QStringLiteral("window_resize_handle")))
        QVERIFY(!handle->isVisible());

    QTest::mouseClick(ui.btn_window_maximize, Qt::LeftButton);
    QTRY_VERIFY(!window.isMaximized());
    QCOMPARE(ui.btn_window_maximize->toolTip(), QStringLiteral("最大化"));

    QTest::mouseClick(ui.btn_window_close, Qt::LeftButton);
    QTRY_VERIFY(!window.isVisible());
}

void UiStyleTest::buttonRolesOnForms()
{
    QWidget main; Ui::MainWindow mainUi; mainUi.setupUi(&main);
    QDialog login; Ui::LoginDialog loginUi; loginUi.setupUi(&login);
    QDialog users; Ui::UserManagerDialog usersUi; usersUi.setupUi(&users);
    QDialog projects; Ui::ProjectManagerDialog projectUi; projectUi.setupUi(&projects);
    QVERIFY(!main.findChild<QPushButton *>("btn_all_apps"));
    QVERIFY(!main.findChild<QPushButton *>("btn_project_manager"));
    QCOMPARE(main.findChildren<ThemePreviewButton *>().size(), 1);
    QVERIFY(qobject_cast<QToolButton *>(mainUi.btn_log));
    QCOMPARE(mainUi.btn_log->size(), QSize(34, 34));
    QCOMPARE(mainUi.btn_log->iconSize(), QSize(20, 20));
    QCOMPARE(mainUi.btn_log->toolButtonStyle(), Qt::ToolButtonIconOnly);
    QVERIFY(!mainUi.btn_log->menu());
    QCOMPARE(mainUi.btn_log->accessibleName(), QStringLiteral("日志"));
    QVERIFY(!QPixmap(QStringLiteral(":/theme/log.svg")).isNull());
    QVERIFY(!projects.findChild<QPushButton *>("btn_mainpage"));
    QCOMPARE(projectUi.btn_newproject->text(), QStringLiteral("新建工程"));
    QCOMPARE(projectUi.btn_all_apps->text(), QStringLiteral("全部应用"));
    QVERIFY(projects.findChildren<ThemePreviewButton *>().isEmpty());
    QDialog edit; Ui::ProjectEditDialog editUi; editUi.setupUi(&edit);
    const QList<QPair<QAbstractButton *,QString>> roles{
        {mainUi.btn_dataverify,"primary"}, {mainUi.btn_log,"toolbar"},
        {mainUi.btn_login,"toolbar"},
        {loginUi.loginBtn,"primary"}, {loginUi.cancelBtn,"secondary"},
        {usersUi.addUserBtn,"success"}, {usersUi.deleteUserBtn,"danger"},
        {usersUi.cancelBtn,"secondary"}, {projectUi.btn_openproject,"primary"},
        {projectUi.btn_deleteproject,"danger"}, {editUi.btnOk,"primary"}};
    for (const auto &entry : roles) {
        auto *button = entry.first;
        QCOMPARE(button->property("role").toString(),entry.second);
        button->ensurePolished();
        const auto original = buttonImage(*button,QStyle::State_Active | QStyle::State_Enabled);
        button->setObjectName("unrelated_test_name");
        button->style()->unpolish(button);
        button->style()->polish(button);
        QCOMPARE(buttonImage(*button,QStyle::State_Active | QStyle::State_Enabled),original);
    }
    for (auto *button : {loginUi.loginBtn,loginUi.cancelBtn,usersUi.addUserBtn,
                         usersUi.deleteUserBtn,usersUi.cancelBtn})
        QCOMPARE(button->property("buttonSize").toString(),QString("dialog"));
    // Import-specific selectors remain scoped; general styles cannot depend on button names.
    QVERIFY(!qApp->styleSheet().contains(QRegularExpression("Q(?:Push|Tool)Button\\s*#")));
}

void UiStyleTest::buttonRoleStates_data()
{
    QTest::addColumn<bool>("tool");
    QTest::addColumn<QString>("role");
    QTest::addColumn<QColor>("normal");
    QTest::addColumn<QColor>("hover");
    QTest::addColumn<QColor>("pressed");
    QTest::newRow("primary") << false << QString("primary")
        << QColor("#0d59b0") << QColor("#2375ba") << QColor("#123f75");
    QTest::newRow("secondary") << false << QString("secondary")
        << QColor("#123d7a") << QColor("#2375ba") << QColor("#123f75");
    QTest::newRow("success") << false << QString("success")
        << QColor("#104b48") << QColor("#124851") << QColor("#104b48");
    QTest::newRow("danger") << false << QString("danger")
        << QColor("#4b253c") << QColor("#4b3d37") << QColor("#4b253c");
    QTest::newRow("toolbar-push") << false << QString("toolbar")
        << QColor("#123d7a") << QColor("#2375ba") << QColor("#123f75");
    QTest::newRow("toolbar-tool") << true << QString("toolbar")
        << QColor("#123d7a") << QColor("#2375ba") << QColor("#123f75");
    QTest::newRow("unset") << false << QString() << QColor() << QColor() << QColor();
    QTest::newRow("unknown") << false << QString("unknown") << QColor() << QColor() << QColor();
}

void UiStyleTest::buttonRoleStates()
{
    QFETCH(bool,tool); QFETCH(QString,role);
    QFETCH(QColor,normal); QFETCH(QColor,hover); QFETCH(QColor,pressed);
    std::unique_ptr<QAbstractButton> button;
    if (tool) button = std::make_unique<QToolButton>();
    else button = std::make_unique<QPushButton>();
    if (!role.isEmpty()) button->setProperty("role",role);
    button->setText("Action");
    button->resize(200,48);
    const QStyle::State enabled = QStyle::State_Active | QStyle::State_Enabled;
    const auto states = {enabled, enabled | QStyle::State_MouseOver,
        enabled | QStyle::State_MouseOver | QStyle::State_Sunken};
    const QList<QColor> backgrounds{normal,hover,pressed};
    int index = 0;
    for (const auto state : states) {
        const auto image = buttonImage(*button,state);
        if (normal.isValid()) QCOMPARE(image.pixelColor(100,3),backgrounds[index]);
        else {
            QPushButton fallback("Action"); fallback.resize(button->size());
            QCOMPARE(image,buttonImage(fallback,state)); // Unset/unknown roles use default styling.
        }
        ++index;
    }
    const auto focused = buttonImage(*button,enabled | QStyle::State_MouseOver
        | QStyle::State_Sunken | QStyle::State_HasFocus);
    QCOMPARE(focused.pixelColor(100,0),QColor("#40beff"));
    const auto disabled = buttonImage(*button,QStyle::State_Active);
    QCOMPARE(disabled.pixelColor(100,3),QColor("#1a315f"));
    QCOMPARE(button->palette().color(QPalette::Disabled,QPalette::ButtonText),QColor("#718bb0"));
    // Disabled controls must remain disabled even with stale hover/focus/pressed flags.
    QCOMPARE(buttonImage(*button,QStyle::State_Active | QStyle::State_MouseOver
        | QStyle::State_Sunken | QStyle::State_HasFocus),disabled);
}

void UiStyleTest::themesAcrossForms()
{
    QTemporaryDir directory;
    QSettings settings(directory.filePath("theme.ini"), QSettings::IniFormat);
    ThemeManager manager(*qApp, settings);
    QVERIFY(manager.restore());
    QWidget main; Ui::MainWindow mainUi; mainUi.setupUi(&main); prepareMain(mainUi);
    WindowChrome mainChrome(&main, mainUi.frm_window_titlebar,
                            mainUi.lbl_window_title, mainUi.btn_window_minimize,
                            mainUi.btn_window_maximize, mainUi.btn_window_close);
    QDialog projects; Ui::ProjectManagerDialog ui; ui.setupUi(&projects);
    QCOMPARE(main.findChildren<ThemePreviewButton *>().size(), 1);
    QVERIFY(mainUi.btn_refresh_104_netcards);
    QCOMPARE(mainUi.btn_refresh_104_netcards->minimumSize(), QSize(44, 34));
    QCOMPARE(mainUi.btn_refresh_104_netcards->maximumSize(), QSize(44, 34));
    QCOMPARE(mainUi.btn_refresh_104_netcards->iconSize(), QSize(30, 20));
    QCOMPARE(mainUi.btn_refresh_104_netcards->accessibleName(),
             QStringLiteral("刷新104网卡列表"));
    QVERIFY(projects.findChildren<ThemePreviewButton *>().isEmpty());
    QVERIFY(ui.btn_refresh_projects);
    QCOMPARE(ui.btn_refresh_projects->size(), QSize(44, 34));
    QCOMPARE(ui.btn_refresh_projects->iconSize(), QSize(30, 20));
    QVERIFY(!QPixmap(QStringLiteral(":/theme/refresh.svg")).isNull());
    manager.bind(mainUi.btn_theme);
    ui.project_list->addItems({QStringLiteral("样例变电站 · 主厂站对点"),QStringLiteral("备用工程")});
    ui.project_list->setCurrentRow(0);
    ui.lbl_detailtitle->setText(QStringLiteral("样例变电站"));
    ui.lbl_stationval->setText(QStringLiteral("样例 220kV 变电站"));
    ui.lbl_descval->setText(QStringLiteral("自动对点工程：导入配置、校验点表并生成验收报告。"));
    ui.lbl_modeval->setText(QStringLiteral("主厂站对点"));
    ui.lbl_scdpathval->setText(QStringLiteral("D:/projects/sample/station.scd"));
    ui.splitter->setSizes({3000,6000});
    ImportPageWidget importPage;
    ImportFileStatus imported;
    imported.fileName = QStringLiteral("站点数据文件");
    imported.filePath = "station.scd";
    imported.importTime = "2024-05-20 14:30:22";
    imported.pointCounts = {{QStringLiteral("遥信"),1280},{QStringLiteral("遥测"),640},
        {QStringLiteral("遥控"),48},{QStringLiteral("遥调"),16}};
    for (int type : {1, 2, 4}) importPage.setFileStatus(type,imported,true,false);
    importPage.setFileStatus(3,ImportFileStatus(),true,false);
    const QList<QColor> backgrounds{QColor("#222d5a"),QColor("#f7f9fc"),QColor("#11171e")};
    const QList<QColor> titleBarBackgrounds{
        QColor("#0a235c"), QColor("#ffffff"), QColor("#11171e")};
    const QList<QColor> viewColors{QColor("#ffffff"),QColor("#1677ff"),QColor("#2383ff")};
    QImage previousIcon;
    QRect firstButtonGeometry;
    for (int index : {0, 1, 2, 0}) {
        // 用户在主页选择主题，同时更新工程管理页和导入页。
        mainUi.btn_theme->menu()->actions()[index]->trigger();
        const QString id = appThemeId(manager.currentTheme());
        settle(projects,QSize(1100,720));
        settle(main,QSize(1280,720));
        QCOMPARE(projects.grab().toImage().pixelColor(2,2),backgrounds[index]);
        QCOMPARE(ui.lbl_descval->font().pixelSize(),16);
        QCOMPARE(ui.lbl_detailtitle->font().pixelSize(),20);
        QVERIFY(main.rect().contains(QRect(mainUi.btn_theme->mapTo(&main,QPoint()),
                                           mainUi.btn_theme->size())));
        QCOMPARE(mainUi.btn_theme->size(),QSize(44,34));
        // 主题按钮固定在日志入口与帮助按钮之间。
        QVERIFY(mainUi.btn_log->geometry().right() < mainUi.btn_theme->geometry().left());
        QVERIFY(mainUi.btn_theme->geometry().right() < mainUi.btn_help->geometry().left());
        saveSnapshot(projects,"theme-"+id+"-projects");
        for (int page = 0; page < mainUi.stk_main->count(); ++page) {
            mainUi.stk_main->setCurrentIndex(page);
            mainUi.stepBar->setCurrentStep(page+1);
            settle(main,QSize(1280,720));
            QCOMPARE(main.size(),QSize(1280,720));
            QCOMPARE(mainUi.stk_main->x(),9);
            QCOMPARE(main.grab().toImage().pixelColor(2,2),titleBarBackgrounds[index]);
            QCOMPARE(main.grab().toImage().pixelColor(2,main.height()-2),
                     backgrounds[index]);
            saveSnapshot(main,QString("theme-%1-main-%2").arg(id).arg(page));
        }
        settle(importPage,QSize(1774,887));
        auto *view = importPage.viewButton(1);
        QVERIFY(view->isEnabled());
        QCOMPARE(view->palette().color(QPalette::ButtonText),viewColors[index]);
        const auto icon = view->icon().pixmap(view->iconSize()).toImage();
        QVERIFY(!icon.isNull());
        if (!previousIcon.isNull()) QVERIFY(icon != previousIcon);
        previousIcon = icon;
        if (firstButtonGeometry.isNull()) firstButtonGeometry = view->geometry();
        QCOMPARE(view->geometry(),firstButtonGeometry);
        QVERIFY(!importPage.viewButton(3)->isEnabled());
        QCOMPARE(importPage.grab().toImage().pixelColor(2,2),backgrounds[index]);
        saveSnapshot(importPage,"theme-"+id+"-import");
        // 后创建的窗口也继承当前主题，不需要再读取标准 QSS。
        QDialog login; Ui::LoginDialog loginUi; loginUi.setupUi(&login);
        settle(login,login.size());
        QCOMPARE(login.grab().toImage().pixelColor(2,2),backgrounds[index]);
        saveSnapshot(login,"theme-"+id+"-login");
    }
}

void UiStyleTest::projectMenuIconsFollowTheme()
{
    QTemporaryDir directory;
    QSettings settings(directory.filePath("theme.ini"), QSettings::IniFormat);
    ThemeManager manager(*qApp, settings);
    const QList<QPair<QString, QString>> actions{
        {QStringLiteral(":/theme/projectedit.svg"), QStringLiteral("编辑此项目")},
        {QStringLiteral(":/theme/listremove.svg"), QStringLiteral("从列表中移除")},
        {QStringLiteral(":/theme/projectdelete.svg"), QStringLiteral("删除此工程")}};

    const auto strokeColor = [](const QIcon &icon, QIcon::Mode mode) {
        const QImage image = icon.pixmap(QSize(20, 20), mode).toImage();
        QColor color;
        int maximumAlpha = -1;
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x)
                if (image.pixelColor(x, y).alpha() > maximumAlpha) {
                    color = image.pixelColor(x, y);
                    maximumAlpha = color.alpha();
                }
        return color.rgb();
    };

    QList<QRgb> themeColors;
    for (const auto theme : {AppTheme::Standard, AppTheme::Light, AppTheme::Dark}) {
        QVERIFY(manager.setTheme(theme));
        QMenu menu;
        menu.ensurePolished();
        const QPalette palette = menu.palette();
        themeColors.append(palette.color(QPalette::Active, QPalette::Text).rgb());

        for (int index = 0; index < actions.size(); ++index) {
            const QString &resource = actions[index].first;
            QVERIFY2(QFile::exists(resource), qPrintable(resource));
            const QIcon icon = createThemedIcon(resource, palette);
            QVERIFY(!icon.isNull());
            QCOMPARE(strokeColor(icon, QIcon::Normal),
                     palette.color(QPalette::Active, QPalette::Text).rgb());
            QCOMPARE(strokeColor(icon, QIcon::Active),
                     palette.color(QPalette::Active, QPalette::HighlightedText).rgb());
            QCOMPARE(strokeColor(icon, QIcon::Disabled),
                     palette.color(QPalette::Disabled, QPalette::Text).rgb());
            QAction *action = menu.addAction(icon, actions[index].second);
            action->setIconVisibleInMenu(true);
            QVERIFY(action->isIconVisibleInMenu());
            if (index + 1 < actions.size())
                menu.addSeparator();
        }
        settle(menu, menu.sizeHint());
        saveSnapshot(menu, QStringLiteral("theme-%1-project-menu")
                           .arg(appThemeId(theme)));
    }
    QCOMPARE(themeColors.size(), 3);
    QVERIFY(themeColors[0] != themeColors[1]);
    QVERIFY(themeColors[0] != themeColors[2]);
    QVERIFY(themeColors[1] != themeColors[2]);
}

void UiStyleTest::themedButtonStates()
{
    QTemporaryDir directory;
    QSettings settings(directory.filePath("theme.ini"),QSettings::IniFormat);
    ThemeManager manager(*qApp,settings);
    const QStringList roles{"primary","secondary","success","danger","toolbar"};
    const QStringList normal{"#0d59b0","#123d7a","#104b48","#4b253c","#123d7a"};
    const QStringList hover{"#2375ba","#2375ba","#124851","#4b3d37","#2375ba"};
    const QStringList pressed{"#123f75","#123f75","#104b48","#4b253c","#123f75"};
    const auto enabled = QStyle::State_Active | QStyle::State_Enabled;
    for (const auto theme : {AppTheme::Standard,AppTheme::Light,AppTheme::Dark}) {
        QVERIFY(manager.setTheme(theme));
        QJsonObject colors;
        if (theme != AppTheme::Standard) {
            QFile palette(":/theme/"+appThemeId(theme)+".json");
            QVERIFY(palette.open(QIODevice::ReadOnly));
            colors = QJsonDocument::fromJson(palette.readAll()).object().value("colors").toObject();
        }
        const auto color = [&colors](const QString &source) {
            return QColor(colors.value(source).toString(source));
        };
        for (int role = 0; role < roles.size(); ++role) {
            QPushButton button("Action");
            button.setProperty("role",roles[role]); button.resize(200,48);
            // 参考主题使用描边操作；覆盖默认底色不能吞掉 hover/pressed 反馈。
            QColor normalColor = color(normal[role]);
            if (theme == AppTheme::Light && role < 2) normalColor = QColor("#ffffff");
            if (theme == AppTheme::Dark && (role < 2 || role == 4)) normalColor = QColor("#11171e");
            QCOMPARE(buttonImage(button,enabled).pixelColor(100,3),normalColor);
            QCOMPARE(buttonImage(button,enabled | QStyle::State_MouseOver).pixelColor(100,3),color(hover[role]));
            QCOMPARE(buttonImage(button,enabled | QStyle::State_MouseOver | QStyle::State_Sunken)
                .pixelColor(100,3),color(pressed[role]));
            QCOMPARE(buttonImage(button,enabled | QStyle::State_HasFocus).pixelColor(100,0),color("#40beff"));
            const auto disabled = buttonImage(button,QStyle::State_Active);
            QCOMPARE(disabled.pixelColor(100,3),color("#1a315f"));
            QCOMPARE(buttonImage(button,QStyle::State_Active | QStyle::State_MouseOver
                | QStyle::State_Sunken | QStyle::State_HasFocus),disabled);
            QCOMPARE(button.palette().color(QPalette::Disabled,QPalette::ButtonText),color("#718bb0"));
        }
    }
    QVERIFY(manager.setTheme(AppTheme::Standard));
}

void UiStyleTest::darkReferenceImportStates()
{
    QTemporaryDir directory;
    QSettings settings(directory.filePath("theme.ini"),QSettings::IniFormat);
    ThemeManager manager(*qApp,settings);
    QVERIFY(manager.setTheme(AppTheme::Dark));
    ImportPageWidget page;
    ImportFileStatus imported;
    imported.filePath = "station.scd";
    imported.importTime = "2024-05-20 14:30:22";
    page.setFileStatus(1,imported,true,false);
    page.setFileStatus(3,ImportFileStatus(),true,false);
    settle(page,QSize(1774,887));
    const auto enabled = QStyle::State_Active | QStyle::State_Enabled;
    // 查看/首次导入蓝色描边，重新导入灰色描边；三者都是近黑底。
    for (auto *button : {page.viewButton(1),page.importButton(1),page.importButton(3)}) {
        const bool secondary = button == page.importButton(1);
        const auto normal = buttonImage(*button,enabled);
        const int x = button->width()/2;
        QCOMPARE(normal.pixelColor(x,3),QColor("#11171e"));
        QCOMPARE(normal.pixelColor(x,0),QColor(secondary ? "#505965" : "#2383ff"));
        QCOMPARE(button->palette().color(QPalette::ButtonText),
                 QColor(secondary ? "#bac0c9" : "#2383ff"));
        QCOMPARE(buttonImage(*button,enabled | QStyle::State_MouseOver).pixelColor(x,3),QColor("#1a2c45"));
        QCOMPARE(buttonImage(*button,enabled | QStyle::State_MouseOver | QStyle::State_Sunken)
                 .pixelColor(x,3),QColor("#172c47"));
        const auto disabled = buttonImage(*button,QStyle::State_Active);
        QCOMPARE(disabled.pixelColor(x,3),QColor("#151c23"));
        const auto disabledWithFlags = buttonImage(*button,QStyle::State_Active | QStyle::State_MouseOver
                 | QStyle::State_Sunken | QStyle::State_HasFocus);
        // 导入页原有 focus 几何规则会加宽描边；禁用色仍须压过所有交互色。
        QCOMPARE(disabledWithFlags.pixelColor(x,4),QColor("#151c23"));
        QCOMPARE(disabledWithFlags.pixelColor(x,0),QColor("#293039"));
        QCOMPARE(button->palette().color(QPalette::Disabled,QPalette::ButtonText),QColor("#646d78"));
    }
    const auto rows = page.findChildren<ImportFileRow *>();
    QCOMPARE(rows.size(),4);
    const auto textColor = [](ImportFileRow *row, const char *name) {
        return row->findChild<QLabel *>(name)->palette().color(QPalette::WindowText);
    };
    QCOMPARE(textColor(rows[0],"lbl_name"),QColor("#f4f5f7"));
    QCOMPARE(textColor(rows[0],"lbl_description"),QColor("#bac0c9"));
    QCOMPARE(textColor(rows[0],"lbl_import_time"),QColor("#bac0c9"));
    QCOMPARE(textColor(rows[0],"lbl_feedback"),QColor("#bac0c9"));
    QCOMPARE(textColor(rows[0],"lbl_status"),QColor("#58e58c"));
    QCOMPARE(textColor(rows[3],"lbl_status"),QColor("#ffae26"));
    imported.lastError = QStringLiteral("文件读取失败");
    page.setFileStatus(1,imported,true,false);
    QCOMPARE(textColor(rows[0],"lbl_feedback"),QColor("#ffae26"));
    QVERIFY(manager.setTheme(AppTheme::Standard));
}

QTEST_MAIN(UiStyleTest)
