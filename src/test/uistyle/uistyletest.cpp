#include "uistyletest.h"
#include "ui_mainwindow.h"
#include "ui_projectmanagerdialog.h"
#include "ui_projecteditdialog.h"
#include "ui_logindialog.h"
#include "ui_usermanagerdialog.h"
#include "ui_masteroffsetdialog.h"
#include "ui/importpagewidget.h"
#include "ui/importfilerow.h"
#include "custom_widgets/stepbar.h"
#include "custom_widgets/wrappinglabel.h"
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
    ui.lbl_logo->setText(QStringLiteral("WISCOM"));
    ui.lbl_substation->setText(QStringLiteral("样例变电站"));
    ui.stepBar->setStepTitles({QStringLiteral("数据导入"),QStringLiteral("静态校验"),
        QStringLiteral("通道配置"),QStringLiteral("自动对点"),QStringLiteral("验收报告")});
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

QTEST_MAIN(UiStyleTest)
