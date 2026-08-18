#include "applauncherdialog.h"
#include "ui_applauncherdialog.h"
#include "filediffdialog.h"
#include "iec104serverdialog.h"
#include "iec104clientdialog.h"
#include "iec61850serverdialog.h"
#include "iec61850clientdialog.h"

#include <QGridLayout>
#include <QLabel>
#include <QToolButton>
#include <QMessageBox>
#include <QIcon>
#include <QPixmap>

AppLauncherDialog::AppLauncherDialog(QWidget *parent)
    : QDialog(parent)
    , ui(std::make_unique<Ui::AppLauncherDialog>())
{
    ui->setupUi(this);
    buildAppGrid();
}

AppLauncherDialog::~AppLauncherDialog() = default;

void AppLauncherDialog::buildAppGrid()
{
    // 应用注册表：新增应用时在此追加条目（category 指定所属分类）
    const QList<AppEntry> apps = {
        // 通信模拟
        {QStringLiteral("iec104server"), QStringLiteral("通信模拟"), QStringLiteral("104服务端"),
         QStringLiteral(":/resources/apps/app_104server.svg"),
         QStringLiteral("IEC 60870-5-104 服务端（模拟远动装置/子站）"), true},
        {QStringLiteral("iec104client"), QStringLiteral("通信模拟"), QStringLiteral("104客户端"),
         QStringLiteral(":/resources/apps/app_104client.svg"),
         QStringLiteral("IEC 60870-5-104 客户端（独立版主站模拟）"), true},
        {QStringLiteral("iec61850server"), QStringLiteral("通信模拟"), QStringLiteral("61850服务端"),
         QStringLiteral(":/resources/apps/app_61850server.svg"),
         QStringLiteral("IEC 61850 MMS 服务端（独立版装置模拟）"), true},
        {QStringLiteral("iec61850client"), QStringLiteral("通信模拟"), QStringLiteral("61850客户端"),
         QStringLiteral(":/resources/apps/app_61850client.svg"),
         QStringLiteral("IEC 61850 MMS 客户端（域/变量浏览、读写）"), true},
        // 实用工具
        {QStringLiteral("filediff"), QStringLiteral("实用工具"), QStringLiteral("文件对比"),
         QStringLiteral(":/resources/apps/app_filediff.svg"),
         QStringLiteral("SCD / RCD 文件版本差异对比"), true},
    };

    // 分类标题样式
    const QString categoryStyle = QStringLiteral(
        "font-size: 15px; font-weight: bold; color: #2f6fb2;"
        "border-left: 3px solid #2f6fb2; padding-left: 6px;");

    // 按分类分组，保持注册顺序（QMap 按键排序，故用列表记录顺序）
    QMap<QString, QList<AppEntry>> groups;
    QStringList categoryOrder;
    for (const AppEntry &app : apps) {
        if (!groups.contains(app.category))
            categoryOrder.append(app.category);
        groups[app.category].append(app);
    }

    // 分类内图标网格：图标在上、名称在下，四列布局，超出自动换行（外层滚动区承载）
    const int columns = 4;
    for (const QString &category : categoryOrder) {
        // 分类标题
        auto *categoryLabel = new QLabel(category, this);
        categoryLabel->setStyleSheet(categoryStyle);
        ui->appsLayout->addWidget(categoryLabel);
        ui->appsLayout->addSpacing(8);

        const QList<AppEntry> &categoryApps = groups.value(category);
        auto *grid = new QGridLayout;
        grid->setHorizontalSpacing(28);
        grid->setVerticalSpacing(24);
        for (int i = 0; i < categoryApps.size(); ++i) {
            const AppEntry &app = categoryApps.at(i);
            auto *btn = new QToolButton(this);
            btn->setFixedSize(130, 132);
            btn->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
            btn->setAutoRaise(true);
            btn->setIconSize(QSize(64, 64));
            // SVG 必须先经 QPixmap 加载再包成 QIcon（与主窗口一致，规避 SVG 图标引擎崩溃问题）
            btn->setIcon(QIcon(QPixmap(app.iconPath)));
            btn->setToolTip(app.desc);
            if (app.enabled) {
                btn->setText(app.name);
            } else {
                // 开发中占位：名称下追加“开发中”行，点击给出提示
                btn->setText(QStringLiteral("%1\n（开发中）").arg(app.name));
            }
            connect(btn, &QToolButton::clicked, this, [this, app]() { launchApp(app); });
            grid->addWidget(btn, i / columns, i % columns);
        }
        // 分类内右列伸缩，使图标网格靠左排列
        grid->setColumnStretch(columns, 1);
        ui->appsLayout->addLayout(grid);
        ui->appsLayout->addSpacing(20);
    }

    ui->appsLayout->addStretch();
}

void AppLauncherDialog::launchApp(const AppEntry &entry)
{
    if (entry.key == QStringLiteral("filediff")) {
        FileDiffDialog dlg(this);
        dlg.exec();
        return;
    }
    if (entry.key == QStringLiteral("iec104server")) {
        // 对话框持有协议服务端和工作线程，使用堆对象确保 exec() 返回后确定析构。
        auto dlg = std::make_unique<Iec104ServerDialog>(this);
        dlg->exec();
        return;
    }
    if (entry.key == QStringLiteral("iec104client")) {
        // Iec104ClientDialog 内含协议客户端和工作线程，不在按钮回调栈上构造大对象。
        // 智能指针保证 exec() 返回后按确定顺序析构，并避免类布局变化时破坏回调栈。
        auto dlg = std::make_unique<Iec104ClientDialog>(this);
        dlg->exec();
        return;
    }
    if (entry.key == QStringLiteral("iec61850server")) {
        Iec61850ServerDialog dlg(this);
        dlg.exec();
        return;
    }
    if (entry.key == QStringLiteral("iec61850client")) {
        Iec61850ClientDialog dlg(this);
        dlg.exec();
        return;
    }
    // 规划中应用统一占位提示
    QMessageBox::information(this, "提示",
        QString("%1 正在开发中，后续版本开放，敬请期待。").arg(entry.name));
}
