#include "iec61850clientdialog.h"
#include "ui_iec61850clientdialog.h"
#include "simulation/core/simu61850framepolicy.h"
#include "ui/widgets/communicationeventwidget.h"
#include "ui/widgets/framepreviewwidget.h"
#include "ui/helpers/simuuihelper.h"
#include "integration/powercomm/dataparsers.h"

#include <QMessageBox>
#include <QHeaderView>
#include <QTreeWidgetItem>
#include <QListWidgetItem>
#include <QFileDialog>
#include <QFileInfo>
#include <QMouseEvent>
#include <QResizeEvent>
#include <QHostAddress>
#include <QNetworkInterface>
#include <QSaveFile>
#include <QSettings>
#include <QSignalBlocker>
#include <QTextStream>
#include <QDir>
#include <QStyle>
#include <QColor>
#include <QBrush>
#include <QLabel>
#include <QPalette>
#include <cmath>
#include <limits>
#include <functional>

namespace {
constexpr int kControlSelectionLifetimeSeconds = 30;
constexpr int kActivityDrawerDefaultHeight = 220;
constexpr int kActivityDrawerMinimumHeight = 120;
constexpr int kActivityDrawerGripHeight = 12;
constexpr int kWorkspaceVisibleFloor = 100;
constexpr auto kClientSettingsGroup = "Iec61850Client";

// 变量表列索引（与 .ui 列定义一致）
enum VarsCol {
    ColName = 0,    ///< 变量名
    ColIED,         ///< IED 名称
    ColLN,          ///< 逻辑节点
    ColFC,          ///< 功能约束
    ColType,        ///< 点类型（遥信/遥测/遥控/遥调）
    ColDesc,        ///< 描述
    ColValue,       ///< 值
    ColTime,        ///< 更新时间
    ColCount
};

/// 按功能约束推导点类型文本（与项目遥信/遥测/遥控/遥调口径一致）
QString typeTextOfFc(const QString &fc)
{
    if (fc == QLatin1String("ST"))
        return QStringLiteral("遥信");
    if (fc == QLatin1String("MX"))
        return QStringLiteral("遥测");
    if (fc == QLatin1String("CO"))
        return QStringLiteral("遥控");
    if (fc == QLatin1String("SP") || fc == QLatin1String("SV")
        || fc == QLatin1String("SE"))
        return QStringLiteral("遥调");
    return QStringLiteral("其他");
}

/// 值的显示文本（时标取本地时间，其余用 QVariant 默认转换）
QString valueText(const QVariant &v)
{
    // Core 保留 MMS 数组/结构的全部成员，不能用 toString() 显示成空值。
    if (v.type() == QVariant::List) {
        QStringList members;
        for (const QVariant &member : v.toList())
            members.append(valueText(member));
        return QStringLiteral("[") + members.join(QStringLiteral(", ")) + QStringLiteral("]");
    }
    if (v.type() == QVariant::DateTime)
        return v.toDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz"));
    if (v.type() == QVariant::Bool)
        return v.toBool() ? QStringLiteral("TRUE") : QStringLiteral("FALSE");
    return v.toString();
}

/// 将合并值编辑器的四个标准控制值映射为稳定索引。
int operationControlChoice(const QString &text)
{
    const QString value = text.trimmed();
    if (value.compare(QStringLiteral("true"), Qt::CaseInsensitive) == 0
        || value == QStringLiteral("TRUE（合位）"))
        return 0;
    if (value.compare(QStringLiteral("false"), Qt::CaseInsensitive) == 0
        || value == QStringLiteral("FALSE（分位）"))
        return 1;
    if (value == QStringLiteral("合位（DPC 2）"))
        return 2;
    if (value == QStringLiteral("分位（DPC 1）"))
        return 3;
    return -1;
}

/// 自动识别合并编辑器中的布尔、DPC、INT32 或 FLOAT32 值。
bool parseOperationWriteValue(const QString &text, QVariant *value)
{
    if (!value)
        return false;
    switch (operationControlChoice(text)) {
    case 0:
        *value = true;
        return true;
    case 1:
        *value = false;
        return true;
    case 2:
        *value = 2;
        return true;
    case 3:
        *value = 1;
        return true;
    default:
        break;
    }

    bool integerOk = false;
    const qlonglong integer = text.trimmed().toLongLong(&integerOk);
    if (integerOk && integer >= std::numeric_limits<qint32>::min()
        && integer <= std::numeric_limits<qint32>::max()) {
        *value = static_cast<int>(integer);
        return true;
    }

    bool floatOk = false;
    const double number = text.trimmed().toDouble(&floatOk);
    if (floatOk && std::isfinite(number)
        && std::abs(number) <= std::numeric_limits<float>::max()) {
        *value = number;
        return true;
    }
    return false;
}

/// 表格使用面向工程人员的点号路径，UserRole 仍保存 MMS 原始变量名。
QString displayPath(const QString &name)
{
    QString path = name;
    return path.replace(QLatin1Char('$'), QLatin1Char('.'));
}

/// 由应用 QSS 的语义状态取得颜色，避免本模块维护独立主题色常量。
QColor semanticTextColor(const char *state)
{
    QLabel probe;
    probe.setProperty("state", state);
    probe.ensurePolished();
    return probe.palette().color(QPalette::WindowText);
}

QString reportReasonText(quint8 reason)
{
    static const QStringList names{
        QStringLiteral("数据变化"), QStringLiteral("品质变化"),
        QStringLiteral("数据更新"), QStringLiteral("完整性"),
        QStringLiteral("GI"), QStringLiteral("应用触发")};
    QStringList active;
    for (int bit = 0; bit < names.size(); ++bit) {
        if (reason & quint8(1U << bit))
            active.append(names.at(bit));
    }
    return active.isEmpty() ? QStringLiteral("未提供") : active.join(QLatin1Char('/'));
}

QTreeWidgetItem *ensureTreeChild(QTreeWidget *tree, QTreeWidgetItem *parent,
                                 const QString &text)
{
    const int childCount = parent ? parent->childCount() : tree->topLevelItemCount();
    for (int i = 0; i < childCount; ++i) {
        QTreeWidgetItem *child = parent ? parent->child(i) : tree->topLevelItem(i);
        if (child->text(0) == text)
            return child;
    }
    auto child = std::make_unique<QTreeWidgetItem>(QStringList{text});
    QTreeWidgetItem *result = child.get();
    if (parent)
        parent->addChild(child.release());
    else
        tree->addTopLevelItem(child.release());
    return result;
}

bool applyTreeFilter(QTreeWidgetItem *item, const QString &keyword)
{
    bool childVisible = false;
    for (int i = 0; i < item->childCount(); ++i)
        childVisible = applyTreeFilter(item->child(i), keyword) || childVisible;
    const bool selfVisible = keyword.isEmpty()
        || item->text(0).contains(keyword, Qt::CaseInsensitive);
    const bool visible = selfVisible || childVisible;
    item->setHidden(!visible);
    if (!keyword.isEmpty() && childVisible)
        item->setExpanded(true);
    return visible;
}

void refreshStyle(QWidget *widget)
{
    widget->style()->unpolish(widget);
    widget->style()->polish(widget);
    widget->update();
}
} // namespace

Iec61850ClientDialog::Iec61850ClientDialog(QWidget *parent)
    : QDialog(parent)
    , ui(std::make_unique<Ui::Iec61850ClientDialog>())
{
    ui->setupUi(this);
    // 独立工具使用原生系统标题栏，关闭由系统按钮处理；不再在 .ui 中维护重复按钮。
    setWindowFlag(Qt::WindowContextHelpButtonHint, false);
    setWindowFlag(Qt::WindowSystemMenuHint, true);
    setWindowFlag(Qt::WindowMinimizeButtonHint, true);
    setWindowFlag(Qt::WindowMaximizeButtonHint, true);
    setWindowFlag(Qt::WindowCloseButtonHint, true);
    // 不设置窗口局部 QSS，直接继承 ThemeManager 应用到 QApplication 的当前主题；
    // 主题运行时切换时，Qt 会自动重绘本窗口及其子控件。
    ui->lw_frames->configure(simu61850FrameFunctionFilters(),
                             QStringLiteral("IEC61850报文"));
    qRegisterMetaType<QVector<Iec61850ReportItem>>("QVector<Iec61850ReportItem>");
    qRegisterMetaType<Iec61850ReportMetadata>("Iec61850ReportMetadata");

    // 类型过滤下拉（首项"全部"）
    ui->cmb_type->addItem(QStringLiteral("全部"));
    for (const QString &t : {QStringLiteral("遥信"), QStringLiteral("遥测"),
                             QStringLiteral("遥控"), QStringLiteral("遥调"),
                             QStringLiteral("其他")})
        ui->cmb_type->addItem(t);

    ui->table_vars->setSelectionBehavior(QAbstractItemView::SelectRows);
    ui->table_vars->setEditTriggers(QAbstractItemView::NoEditTriggers);
    ui->table_vars->setAlternatingRowColors(true);
    ui->table_vars->verticalHeader()->setVisible(false);
    ui->table_vars->verticalHeader()->setDefaultSectionSize(34);
    // 描述列尽量宽，变量名列次之，其余列按内容自适应
    ui->table_vars->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    ui->table_vars->horizontalHeader()->resizeSection(ColName, 260);
    ui->table_vars->horizontalHeader()->resizeSection(ColIED, 90);
    ui->table_vars->horizontalHeader()->resizeSection(ColLN, 90);
    ui->table_vars->horizontalHeader()->resizeSection(ColFC, 50);
    ui->table_vars->horizontalHeader()->resizeSection(ColType, 60);
    ui->table_vars->horizontalHeader()->resizeSection(ColDesc, 280);
    ui->table_vars->horizontalHeader()->resizeSection(ColValue, 110);
    ui->table_vars->horizontalHeader()->resizeSection(ColTime, 210);
    // 参考工作台默认聚焦实时值；IED/LN/描述仍可从表头菜单按需恢复。
    ui->table_vars->setColumnHidden(ColIED, true);
    ui->table_vars->setColumnHidden(ColLN, true);
    ui->table_vars->setColumnHidden(ColDesc, true);
    // 表头右键可勾选显示/隐藏列（与点表界面一致）
    setupTableHeaderContextMenu(ui->table_vars);
    // 数据更新不是通信事件，仍使用普通列表的复制/清空菜单。
    setupListContextMenu(ui->lw_reports);
    ui->sp_workspace->setSizes({340, 840, 420});
    ui->sp_activity->setSizes({760, 760});
    // 报告/通信区使用底部覆盖式抽屉：默认高度正常占位，
    // 继续向上拖动时覆盖工作区，不再触发模型树/实时表格重排。
    ui->sp_activity->setMinimumHeight(0);
    ui->line_activity_grip->setAttribute(Qt::WA_TransparentForMouseEvents);
    ui->frm_activity_grip->installEventFilter(this);
    ui->frm_activity_grip->setMouseTracking(true);
    QTimer::singleShot(0, this, [this]() { layoutActivityDrawer(); });
    ui->grp_session->setMaximumHeight(165);
    ui->grp_report->setMinimumHeight(165);
    ui->lsw_sessions->setSpacing(2);

    // 本地地址绑定为每个 socket 的独立选项，不修改宿主程序的全局网络设置。
    ui->cmb_local_ip->addItem(QStringLiteral("自动"), QString());
    QStringList localAddresses;
    for (const QHostAddress &address : QNetworkInterface::allAddresses()) {
        if (address.protocol() == QAbstractSocket::IPv4Protocol)
            localAddresses.append(address.toString());
    }
    localAddresses.removeDuplicates();
    localAddresses.sort();
    for (const QString &address : localAddresses)
        ui->cmb_local_ip->addItem(address, address);

    // 独立工具恢复上次使用的端点；避免每次打开都退回 localhost，误连本机 102 端口。
    QSettings clientSettings;
    clientSettings.beginGroup(QLatin1String(kClientSettingsGroup));
    const QString savedTarget = clientSettings.value(QStringLiteral("targetIp"))
                                    .toString().trimmed();
    if (!savedTarget.isEmpty())
        ui->le_ip->setText(savedTarget);
    const int savedPort = clientSettings.value(QStringLiteral("targetPort"), 102).toInt();
    if (savedPort >= ui->sp_port->minimum() && savedPort <= ui->sp_port->maximum())
        ui->sp_port->setValue(savedPort);
    const QString savedLocal = clientSettings.value(QStringLiteral("localIp"))
                                   .toString().trimmed();
    const int savedLocalIndex = ui->cmb_local_ip->findData(savedLocal);
    ui->cmb_local_ip->setCurrentIndex(savedLocalIndex >= 0 ? savedLocalIndex : 0);
    clientSettings.endGroup();

    connect(ui->btn_connect, &QPushButton::clicked, this, &Iec61850ClientDialog::onConnect);
    connect(ui->btn_disconnect, &QPushButton::clicked, this, &Iec61850ClientDialog::onDisconnect);
    connect(ui->btn_choose_scd, &QPushButton::clicked,
            this, &Iec61850ClientDialog::onChooseScd);
    connect(ui->btn_read_model, &QPushButton::clicked,
            this, &Iec61850ClientDialog::onReadModel);
    connect(ui->btn_list_domains, &QPushButton::clicked,
            this, &Iec61850ClientDialog::onListDomains);
    connect(ui->btn_list_vars, &QPushButton::clicked,
            this, &Iec61850ClientDialog::onListVars);
    connect(ui->btn_read, &QPushButton::clicked, this, &Iec61850ClientDialog::onReadSelected);
    connect(ui->btn_read_all, &QPushButton::clicked, this, &Iec61850ClientDialog::onReadAll);
    connect(ui->btn_write, &QPushButton::clicked, this, &Iec61850ClientDialog::onWriteSelected);
    connect(ui->btn_focus_write, &QPushButton::clicked, this,
            [this]() { ui->cmb_operation_value->setFocus(); });
    // 合并值编辑器既可选标准遥控值，也可直接输入整数/浮点写值。
    ui->cmb_operation_value->lineEdit()->setClearButtonEnabled(true);
    ui->cmb_operation_value->lineEdit()->setPlaceholderText(
        QStringLiteral("选择控制值，或输入整数/浮点"));
    connect(ui->cmb_operation_value, &QComboBox::currentTextChanged,
            this, [this]() { updateOperationControls(); });
    connect(ui->btn_subscribe_reports, &QPushButton::clicked,
            this, &Iec61850ClientDialog::onSubscribeReports);
    connect(ui->btn_gi, &QPushButton::clicked,
            this, &Iec61850ClientDialog::onGeneralInterrogation);
    connect(ui->btn_export_logs, &QPushButton::clicked,
            this, &Iec61850ClientDialog::onExportLogs);
    connect(ui->btn_control_select, &QPushButton::clicked,
            this, &Iec61850ClientDialog::onControlSelect);
    connect(ui->btn_control_operate, &QPushButton::clicked,
            this, &Iec61850ClientDialog::onControlOperate);
    connect(ui->btn_control_cancel, &QPushButton::clicked,
            this, &Iec61850ClientDialog::onControlCancel);
    connect(ui->cmb_rcb, qOverload<int>(&QComboBox::currentIndexChanged),
            this, [this]() { onRcbChanged(); });
    connect(ui->cmb_domain, &QComboBox::currentTextChanged,
            this, &Iec61850ClientDialog::onDomainChanged);
    connect(ui->cmb_type, &QComboBox::currentTextChanged,
            this, &Iec61850ClientDialog::onFilterChanged);
    connect(ui->le_search, &QLineEdit::textChanged,
            this, &Iec61850ClientDialog::onFilterChanged);
    connect(ui->table_vars, &QTableWidget::cellDoubleClicked,
            this, &Iec61850ClientDialog::onRowDoubleClicked);
    connect(ui->table_vars, &QTableWidget::currentCellChanged, this,
            [this](int, int, int, int) { updateDetailPane(); });
    connect(ui->tree_model, &QTreeWidget::itemActivated, this,
            [this](QTreeWidgetItem *item) {
                selectVariableInTable(item ? item->data(0, Qt::UserRole + 1).toString()
                                           : QString(),
                                      item ? item->data(0, Qt::UserRole).toString()
                                           : QString());
            });
    connect(ui->tree_model, &QTreeWidget::itemClicked, this,
            [this](QTreeWidgetItem *item) {
                selectVariableInTable(item ? item->data(0, Qt::UserRole + 1).toString()
                                           : QString(),
                                      item ? item->data(0, Qt::UserRole).toString()
                                           : QString());
            });
    connect(ui->le_model_search, &QLineEdit::textChanged, this,
            [this](const QString &text) {
                for (int i = 0; i < ui->tree_model->topLevelItemCount(); ++i)
                    applyTreeFilter(ui->tree_model->topLevelItem(i), text.trimmed());
            });
    connect(&m_client, &Iec61850Client::stateChanged,
            this, &Iec61850ClientDialog::onClientStateChanged);
    connect(&m_client, &Iec61850Client::eventOccurred,
            this, &Iec61850ClientDialog::onClientEvent);
    connect(&m_client, &Iec61850Client::frameSent, this,
            [this](const QByteArray &raw) {
                ui->lw_frames->enqueueFrame(raw, true, 0, {},
                                            simu61850FrameFunction(raw));
            });
    connect(&m_client, &Iec61850Client::frameReceived, this,
            [this](const QByteArray &raw) {
                ui->lw_frames->enqueueFrame(raw, false, 0, {},
                                            simu61850FrameFunction(raw));
            });
    connect(&m_client, &Iec61850Client::nameListReceived,
            this, &Iec61850ClientDialog::onNameListReceived);
    connect(&m_client, &Iec61850Client::valueRead,
            this, &Iec61850ClientDialog::onValueRead);
    connect(&m_client, &Iec61850Client::writeFinished,
            this, &Iec61850ClientDialog::onWriteFinished);
    connect(&m_client, &Iec61850Client::reportControlFinished,
            this, &Iec61850ClientDialog::onReportControlFinished);
    connect(&m_client, &Iec61850Client::controlFinished,
            this, &Iec61850ClientDialog::onControlFinished);
    connect(&m_client, &Iec61850Client::reportReceived,
            this, &Iec61850ClientDialog::onReportReceived);

    m_clockTimer.setInterval(1000);
    connect(&m_clockTimer, &QTimer::timeout, this, &Iec61850ClientDialog::onClockTick);
    m_clockTimer.start();
    onClockTick();

    onClientStateChanged(Iec61850Client::Disconnected);
    refreshTable();
    refreshModelTree();
}

Iec61850ClientDialog::~Iec61850ClientDialog() = default;

void Iec61850ClientDialog::resizeEvent(QResizeEvent *event)
{
    QDialog::resizeEvent(event);
    layoutActivityDrawer();
}

bool Iec61850ClientDialog::eventFilter(QObject *watched, QEvent *event)
{
    if (watched != ui->frm_activity_grip)
        return QDialog::eventFilter(watched, event);

    auto *mouseEvent = dynamic_cast<QMouseEvent *>(event);
    if (!mouseEvent)
        return QDialog::eventFilter(watched, event);

    switch (event->type()) {
    case QEvent::MouseButtonPress:
        if (mouseEvent->button() != Qt::LeftButton)
            break;
        m_activityDragging = true;
        m_activityDragStartGlobalY = mouseEvent->globalPos().y();
        // 以当前实际高度开始拖动，避免窗口缩小时的限位差值造成跳变。
        m_activityDragStartHeight = ui->sp_activity->height()
                                  + kActivityDrawerGripHeight;
        ui->frm_activity_grip->grabMouse();
        event->accept();
        return true;
    case QEvent::MouseMove:
        if (!m_activityDragging)
            break;
        setActivityDrawerHeight(m_activityDragStartHeight
                                + m_activityDragStartGlobalY
                                - mouseEvent->globalPos().y());
        event->accept();
        return true;
    case QEvent::MouseButtonRelease:
        if (!m_activityDragging || mouseEvent->button() != Qt::LeftButton)
            break;
        m_activityDragging = false;
        if (QWidget::mouseGrabber() == ui->frm_activity_grip)
            ui->frm_activity_grip->releaseMouse();
        event->accept();
        return true;
    case QEvent::MouseButtonDblClick:
        if (mouseEvent->button() != Qt::LeftButton)
            break;
        m_activityDragging = false;
        setActivityDrawerHeight(kActivityDrawerDefaultHeight);
        event->accept();
        return true;
    default:
        break;
    }
    return QDialog::eventFilter(watched, event);
}

void Iec61850ClientDialog::setActivityDrawerHeight(int height)
{
    m_activityDrawerHeight = height;
    layoutActivityDrawer();
}

void Iec61850ClientDialog::layoutActivityDrawer()
{
    const QRect bounds = ui->w_main_activity->rect();
    if (bounds.width() <= 0 || bounds.height() <= 0)
        return;

    const int minimumDrawerHeight = qMin(kActivityDrawerMinimumHeight,
                                         bounds.height());
    const int maximumDrawerHeight = qMax(
        minimumDrawerHeight, bounds.height() - kWorkspaceVisibleFloor);
    // 仅限制本次布局的实际高度，不覆盖用户期望值；
    // 初始布局或窗口临时缩小后，空间恢复时仍能回到原高度。
    const int drawerHeight = qBound(minimumDrawerHeight, m_activityDrawerHeight,
                                    maximumDrawerHeight);

    // 默认高度以内正常占位；超过默认值后工作区保持原高度，新增部分向上覆盖。
    const int reservedHeight = qMin(drawerHeight,
                                    kActivityDrawerDefaultHeight);
    const int workspaceHeight = qMax(0, bounds.height() - reservedHeight);
    const int drawerTop = bounds.height() - drawerHeight;
    const int activityHeight = qMax(
        0, drawerHeight - kActivityDrawerGripHeight);

    ui->sp_workspace->setGeometry(0, 0, bounds.width(), workspaceHeight);
    ui->frm_activity_grip->setGeometry(
        0, drawerTop, bounds.width(), kActivityDrawerGripHeight);
    ui->sp_activity->setGeometry(
        0, drawerTop + kActivityDrawerGripHeight, bounds.width(), activityHeight);
    ui->sp_activity->raise();
    ui->frm_activity_grip->raise();
}

void Iec61850ClientDialog::applyScdModel(const QMap<QString, QString> &domainToIed,
                                         const QMap<QString, QString> &refToDesc,
                                         const QMap<QString, QString> &doiToDesc)
{
    m_domainToIed = domainToIed;
    m_refToDesc = refToDesc;
    m_doiToDesc = doiToDesc;

    // 已加载的变量表补充描述后刷新
    for (auto it = m_rows.begin(); it != m_rows.end(); ++it)
        it->desc = descFor(m_variableDomain, it.key());
    for (auto domainIt = m_domainRows.begin(); domainIt != m_domainRows.end(); ++domainIt) {
        for (auto rowIt = domainIt->begin(); rowIt != domainIt->end(); ++rowIt)
            rowIt->desc = descFor(domainIt.key(), rowIt.key());
    }
    refreshTable();
    refreshModelTree();
    updateSessionPane();

    ui->lbl_scd_info->setText(QString("IED：%1  点描述：%2")
                                  .arg(m_domainToIed.size())
                                  .arg(qMax(m_refToDesc.size(), m_doiToDesc.size())));
}

void Iec61850ClientDialog::onChooseScd()
{
    const QString lastDir = QSettings().value("LastOpenDir", QDir::homePath()).toString();
    const QString path = QFileDialog::getOpenFileName(this, "选择SCD文件",
                                                      lastDir, "SCD文件(*.scd *.xml)");
    if (path.isEmpty())
        return;
    QSettings().setValue("LastOpenDir", QFileInfo(path).absolutePath());

    // 轻量解析：完整解析取 IED/点位（引用级描述），另取 DOI 描述兜底
    ScdParser parser;
    QMap<QString, QString> domainToIed, refToDesc, doiToDesc;
    if (!parser.parse(path)) {
        QMessageBox::warning(this, "选择SCD", "SCD 文件解析失败，请检查文件格式。");
        return;
    }
    const auto &ieds = parser.getIED();
    for (const IEDInfo &ied : ieds) {
        for (const Point &pt : ied.points) {
            // ExtRef 的源 IED 可能不是当前容器 IED，使用点自身的完整引用。
            const QString dom = pt.reference.section('/', 0, 0);
            if (!dom.isEmpty() && !pt.iedName.isEmpty())
                domainToIed.insert(dom, pt.iedName);
            if (pt.desc.trimmed().isEmpty())
                continue;
            // DA 级引用键（与 MMS 变量名拼接规则一致）：域/LN$FC$DO$DA
            QString doName = pt.doName;
            doName.replace(QLatin1Char('.'), QLatin1Char('$'));
            QString daName = pt.daName;
            if (daName.isEmpty())
                daName = pt.fc == QLatin1String("MX") ? QStringLiteral("mag$f")
                                                      : QStringLiteral("stVal");
            daName.replace(QLatin1Char('.'), QLatin1Char('$'));
            const QString lnPart = pt.prefix + pt.lnClass + pt.lnInst;
            if (!pt.fc.isEmpty() && !daName.isEmpty()) {
                refToDesc.insert(dom + "/" + lnPart + "$" + pt.fc + "$"
                                     + doName + "$" + daName,
                                 pt.desc.trimmed());
            }
            // DOI 兜底必须保留完整域，不能跨 IED 合并同名 DO。
            const QString doTop = pt.doName.section(QLatin1Char('.'), 0, 0);
            if (!dom.isEmpty() && !doTop.isEmpty())
                doiToDesc.insert(dom + "/" + lnPart + "." + doTop,
                                 pt.desc.trimmed());
        }
    }
    // DOI 级描述与精确引用共用完整 MMS 域名。
    const QMap<QString, QString> doiDescs = ScdParser::extractDoiDescsByDomain(path);
    for (auto it = doiDescs.constBegin(); it != doiDescs.constEnd(); ++it) {
        if (!it.value().trimmed().isEmpty())
            doiToDesc.insert(it.key(), it.value().trimmed());
    }

    ui->lbl_scd_path->setText(QStringLiteral("模型：%1").arg(QFileInfo(path).fileName()));
    ui->lbl_scd_path->setToolTip(path);
    appendEvent(QString("SCD 已加载：%1（IED %2 个）").arg(path).arg(ieds.size()));
    applyScdModel(domainToIed, refToDesc, doiToDesc);
}

void Iec61850ClientDialog::onConnect()
{
    const QString ip = ui->le_ip->text().trimmed();
    if (ip.isEmpty()) {
        QMessageBox::warning(this, "连接", "请输入服务端 IP。");
        return;
    }
    const QString localAddress = ui->cmb_local_ip->currentData().toString();
    if (!m_client.setLocalAddress(localAddress)) {
        QMessageBox::warning(this, "连接", "本地 IP 无效或客户端仍处于连接状态。");
        return;
    }
    // 保存已校验的连接参数，并将通信事件页切到前台，连接失败原因无需翻找报文页。
    QSettings clientSettings;
    clientSettings.beginGroup(QLatin1String(kClientSettingsGroup));
    clientSettings.setValue(QStringLiteral("targetIp"), ip);
    clientSettings.setValue(QStringLiteral("targetPort"), ui->sp_port->value());
    clientSettings.setValue(QStringLiteral("localIp"), localAddress);
    clientSettings.endGroup();
    ui->tab_logs->setCurrentWidget(ui->tab_events);
    m_client.connectTo(ip, ui->sp_port->value());
}

void Iec61850ClientDialog::onDisconnect()
{
    m_client.disconnect();
}

void Iec61850ClientDialog::onReadModel()
{
    if (!m_client.isAssociated()) {
        QMessageBox::information(this, "读模型", "请先建立连接。");
        return;
    }
    m_modelReadActive = true;
    m_modelReadQueue.clear();
    m_domainVariables.clear();
    m_domainRows.clear();
    if (m_client.requestNameList(QString())) {
        setOperationPending(true);
        appendEvent(QStringLiteral("开始在线读取 IEC 61850 模型"));
    } else {
        m_modelReadActive = false;
        appendEvent(QStringLiteral("读模型请求未受理：客户端正忙或未关联"));
    }
}

void Iec61850ClientDialog::onListDomains()
{
    if (!m_client.isAssociated()) {
        QMessageBox::information(this, "获取域列表", "请先建立连接。");
        return;
    }
    if (m_client.requestNameList(QString()))
        setOperationPending(true);
    else
        appendEvent("获取域列表请求未受理：客户端正忙或未关联");
}

void Iec61850ClientDialog::onListVars()
{
    const QString domain = ui->cmb_domain->currentText();
    if (!m_client.isAssociated() || domain.isEmpty()) {
        QMessageBox::information(this, "获取变量", "请先连接并选择域。");
        return;
    }
    if (m_client.requestNameList(domain))
        setOperationPending(true);
    else
        appendEvent("获取变量请求未受理：客户端正忙或未关联");
}

void Iec61850ClientDialog::onReadSelected()
{
    const QString item = selectedVariable();
    if (item.isEmpty()) {
        QMessageBox::information(this, "读取", "请先选择变量。");
        return;
    }
    const QString domain = ui->cmb_domain->currentText();
    if (domain != m_variableDomain) {
        QMessageBox::information(this, "读取", "当前变量列表不属于所选域，请重新获取变量。");
        return;
    }
    if (m_client.readVariable(domain, item))
        setOperationPending(true);
    else
        appendEvent("读取请求未受理：客户端正忙或未关联");
}

void Iec61850ClientDialog::onReadAll()
{
    const QString domain = ui->cmb_domain->currentText();
    if (!m_client.isAssociated() || domain != m_variableDomain || m_rows.isEmpty()) {
        QMessageBox::information(this, "读取全部",
                                 "请先连接并获取目标域的变量列表。");
        return;
    }
    if (m_operationPending) {
        QMessageBox::information(this, "读取全部", "当前有在途请求，请稍后再试。");
        return;
    }
    // 队列逐个读取（协议栈同一时刻仅允许一个在途请求）
    m_readQueue.clear();
    for (auto it = m_rows.constBegin(); it != m_rows.constEnd(); ++it)
        m_readQueue.append(it.key());
    m_readBatchActive = true;
    m_readBatchTotal = m_readQueue.size();
    m_readBatchSucceeded = 0;
    m_readBatchFailed = 0;
    appendEvent(QString("开始批量读取：%1 个变量；单项不可读时继续后续变量")
                    .arg(m_readBatchTotal));
    if (!readNextQueued())
        clearReadQueue();
}

bool Iec61850ClientDialog::readNextQueued()
{
    // 协议栈同一时刻仅允许一个在途请求：每次只发出队首一个读取
    if (m_readQueue.isEmpty())
        return false;
    const QString item = m_readQueue.takeFirst();
    if (m_client.readVariable(m_variableDomain, item)) {
        setOperationPending(true);
        return true;
    }
    appendEvent(QString("读取 %1 未受理，批量读取中止").arg(item));
    clearReadQueue();
    setOperationPending(false);
    return false;
}

void Iec61850ClientDialog::clearReadQueue()
{
    m_readQueue.clear();
    m_readBatchActive = false;
    m_readBatchTotal = 0;
    m_readBatchSucceeded = 0;
    m_readBatchFailed = 0;
}

void Iec61850ClientDialog::finishReadBatch()
{
    appendEvent(QStringLiteral("批量读取完成：成功 %1，失败 %2，共 %3 个变量")
                    .arg(m_readBatchSucceeded)
                    .arg(m_readBatchFailed)
                    .arg(m_readBatchTotal));
    clearReadQueue();
    setOperationPending(false);
}

void Iec61850ClientDialog::onWriteSelected()
{
    const QString item = selectedVariable();
    if (item.isEmpty()) {
        QMessageBox::information(this, "写入", "请先选择变量。");
        return;
    }
    const QString domain = ui->cmb_domain->currentText();
    if (domain != m_variableDomain) {
        QMessageBox::information(this, "写入", "当前变量列表不属于所选域，请重新获取变量。");
        return;
    }
    const QString text = ui->cmb_operation_value->currentText().trimmed();
    QVariant value;
    if (!parseOperationWriteValue(text, &value)) {
        QMessageBox::warning(
            this, "写入",
            "请选择 TRUE/FALSE/DPC，或输入有效的 32 位整数、单精度浮点数。");
        return;
    }
    if (m_client.writeVariable(domain, item, value))
        setOperationPending(true);
    else
        appendEvent("写入请求未受理：客户端正忙或未关联");
}

void Iec61850ClientDialog::onFilterChanged()
{
    refreshTable();
}

void Iec61850ClientDialog::onRowDoubleClicked(int row, int column)
{
    Q_UNUSED(column);
    // 双击行 = 快捷读取该变量（与"读取选中"等价）
    if (row < 0 || row >= ui->table_vars->rowCount())
        return;
    const QTableWidgetItem *item = ui->table_vars->item(row, ColName);
    if (!item)
        return;
    const QString domain = ui->cmb_domain->currentText();
    if (!m_client.isAssociated() || domain != m_variableDomain) {
        QMessageBox::information(this, "读取", "请先连接并获取目标域的变量列表。");
        return;
    }
    if (m_operationPending)
        return;
    const QString variable = item->data(Qt::UserRole).toString();
    if (m_client.readVariable(domain, variable))
        setOperationPending(true);
    else
        appendEvent("读取请求未受理：客户端正忙或未关联");
}

void Iec61850ClientDialog::onClientStateChanged(Iec61850Client::State state)
{
    if (ui->lbl_status) {
        switch (state) {
        case Iec61850Client::Associated:
            ui->lbl_status->setText("● 状态：正常");
            ui->lbl_status->setProperty("state", "success");
            break;
        case Iec61850Client::Connecting:
            ui->lbl_status->setText("● 状态：连接中");
            ui->lbl_status->setProperty("state", "pending");
            break;
        default:
            ui->lbl_status->setText("● 状态：已断开");
            ui->lbl_status->setProperty("state", "error");
            break;
        }
        refreshStyle(ui->lbl_status);
    }
    const bool assoc = (state == Iec61850Client::Associated);
    const bool connecting = (state == Iec61850Client::Connecting);
    if (assoc)
        m_associatedAt = QDateTime::currentDateTime();
    ui->btn_connect->setEnabled(!assoc && !connecting);
    ui->btn_disconnect->setEnabled(assoc || connecting);
    if (!assoc) {
        m_operationPending = false;
        m_modelReadActive = false;
        m_modelReadQueue.clear();
        clearReadQueue();
        m_variableDomain.clear();
        m_rows.clear();
        m_domainVariables.clear();
        m_domainRows.clear();
        m_enabledRcbs.clear();
        m_selectedControlCommands.clear();
        m_associatedAt = {};
        refreshTable();
        refreshModelTree();
        refreshReportControls();
    }
    ui->btn_read_model->setEnabled(assoc && !m_operationPending);
    ui->btn_list_domains->setEnabled(assoc && !m_operationPending);
    ui->btn_list_vars->setEnabled(assoc && !m_operationPending);
    ui->btn_read->setEnabled(assoc && !m_operationPending);
    ui->btn_read_all->setEnabled(assoc && !m_operationPending);
    ui->cmb_domain->setEnabled(assoc && !m_operationPending);
    ui->le_ip->setEnabled(!assoc && !connecting);
    ui->sp_port->setEnabled(!assoc && !connecting);
    ui->cmb_local_ip->setEnabled(!assoc && !connecting);
    ui->btn_subscribe_reports->setEnabled(assoc && !m_operationPending
                                          && !selectedRcb().isEmpty());
    ui->btn_gi->setEnabled(assoc && !m_operationPending
                           && m_enabledRcbs.contains(ui->cmb_domain->currentText()
                                                    + QLatin1Char('/') + selectedRcb()));
    updateSessionPane();
    updateOperationControls();
    onClockTick();
}

void Iec61850ClientDialog::onClientEvent(const QString &event)
{
    appendEvent(event);
}

void Iec61850ClientDialog::onNameListReceived(const QString &domain,
                                              const QStringList &names,
                                              const PowerComm::Error &error)
{
    // 丢弃切换域/断开前的旧结果，不能覆盖当前表或释放另一个请求的锁。
    if (!m_modelReadActive && !domain.isEmpty()
        && domain != ui->cmb_domain->currentText())
        return;
    const bool complete = !error;

    if (m_modelReadActive) {
        if (!complete) {
            appendEvent(domain.isEmpty()
                ? QStringLiteral("在线读模型失败：%1").arg(error.message)
                : QStringLiteral("读取域 %1 模型失败：%2").arg(domain, error.message));
            m_modelReadActive = false;
            m_modelReadQueue.clear();
            setOperationPending(false);
            return;
        }
        if (domain.isEmpty()) {
            {
                const QSignalBlocker blocker(ui->cmb_domain);
                ui->cmb_domain->clear();
                ui->cmb_domain->addItems(names);
            }
            m_modelReadQueue = names;
            appendEvent(QStringLiteral("发现 %1 个域，开始读取域内变量").arg(names.size()));
        } else {
            m_domainVariables.insert(domain, names);
            appendEvent(QStringLiteral("域 %1：%2 个变量").arg(domain).arg(names.size()));
        }
        if (requestNextModelDomain())
            return;

        m_modelReadActive = false;
        setOperationPending(false);
        const QString currentDomain = ui->cmb_domain->currentText();
        if (!currentDomain.isEmpty())
            loadDomainVariables(currentDomain);
        refreshModelTree();
        appendEvent(QStringLiteral("在线模型读取完成：%1 个域，%2 个变量")
                        .arg(m_domainVariables.size())
                        .arg([this]() {
                            int count = 0;
                            for (auto it = m_domainVariables.constBegin();
                                 it != m_domainVariables.constEnd(); ++it)
                                count += it.value().size();
                            return count;
                        }()));
        return;
    }

    if (domain.isEmpty()) {
        // VMD 域列表
        setOperationPending(false);
        if (!complete) {
            appendEvent("获取域列表失败");
            return;
        }
        ui->cmb_domain->clear();
        ui->cmb_domain->addItems(names);
        updateSessionPane();
        appendEvent(QString("获取域列表完成：%1 个域").arg(names.size()));
        return;
    }
    setOperationPending(false);
    if (complete) {
        clearReadQueue();
        m_domainVariables.insert(domain, names);
        m_domainRows.remove(domain);
        loadDomainVariables(domain);
        refreshModelTree();
        appendEvent(QString("域 %1 变量 %2 个").arg(domain).arg(names.size()));
    } else {
        appendEvent(QString("获取域 %1 的变量失败：%2").arg(domain, error.message));
    }
}

void Iec61850ClientDialog::onValueRead(const QString &domain, const QString &item,
                                       const QVariant &value,
                                       const PowerComm::Error &error)
{
    if (domain != m_variableDomain || domain != ui->cmb_domain->currentText())
        return;
    const bool ok = !error;
    if (ok) {
        // 更新行数据与可见单元格（避免整表重建）
        auto it = m_rows.find(item);
        if (it != m_rows.end()) {
            it->value = value;
            it->updateTime = QDateTime::currentDateTime();
            it->hasValue = true;
            updateRowCells(m_rowByName.value(item, -1), it.value());
            updateDetailPane();
            if (!selectedRcb().isEmpty()
                && item.startsWith(selectedRcb() + QLatin1Char('$')))
                refreshReportControls();
        }
        appendEvent(QString("读取 %1 = %2").arg(item, valueText(value)));
        if (m_readBatchActive)
            ++m_readBatchSucceeded;
    } else {
        appendEvent(QString("读取 %1 失败：%2").arg(item, error.message));
        if (m_readBatchActive)
            ++m_readBatchFailed;
    }
    if (m_readBatchActive) {
        // AccessDenied/对象不可读只影响当前项；继续读取后续 ST/MX/RCB 成员。
        if (!m_readQueue.isEmpty() && readNextQueued())
            return;
        finishReadBatch();
        return;
    }
    setOperationPending(false);
}

void Iec61850ClientDialog::onWriteFinished(const QString &domain, const QString &item,
                                           const PowerComm::Error &error)
{
    if (domain != m_variableDomain || domain != ui->cmb_domain->currentText())
        return;
    setOperationPending(false);
    const bool ok = !error;
    appendEvent(ok ? QString("写入 %1 成功").arg(item)
                   : QString("写入 %1 失败：%2").arg(item, error.message));
}

void Iec61850ClientDialog::onSubscribeReports(bool enabled)
{
    const QString rcb = selectedRcb();
    if (!m_client.isAssociated() || rcb.isEmpty()) {
        const QSignalBlocker blocker(ui->btn_subscribe_reports);
        ui->btn_subscribe_reports->setChecked(!enabled);
        QMessageBox::information(this, "订阅报告", "请先读模型并选择一个报告控制块。");
        return;
    }
    Iec61850Client::ReportControlOptions options;
    // 只在在线模型明确暴露预约成员时启用预约，兼容不支持该成员的旧装置。
    options.reserve = rcb.contains(QStringLiteral("$BR$"))
        ? controlObjectHas(rcb, QStringLiteral("$ResvTms"))
        : controlObjectHas(rcb, QStringLiteral("$Resv"));
    if (m_client.setReportEnabled(ui->cmb_domain->currentText(), rcb, enabled,
                                  options)) {
        ui->lbl_report_enabled->setText(QStringLiteral("处理中…"));
        setOperationPending(true);
        if (options.reserve)
            appendEvent(enabled ? QStringLiteral("报告启用前正在预约控制块")
                                : QStringLiteral("报告停用后将释放控制块预约"));
    } else {
        const QSignalBlocker blocker(ui->btn_subscribe_reports);
        ui->btn_subscribe_reports->setChecked(!enabled);
        appendEvent(QStringLiteral("报告控制请求未受理：客户端正忙或 RCB 引用无效"));
    }
}

void Iec61850ClientDialog::onGeneralInterrogation()
{
    const QString rcb = selectedRcb();
    if (rcb.isEmpty()) {
        QMessageBox::information(this, "GI", "请先读模型并选择一个报告控制块。");
        return;
    }
    if (m_client.triggerGeneralInterrogation(ui->cmb_domain->currentText(), rcb))
        setOperationPending(true);
    else
        appendEvent(QStringLiteral("GI 请求未受理：客户端正忙或 RCB 引用无效"));
}

void Iec61850ClientDialog::onExportLogs()
{
    const QString defaultName = QDir(QSettings().value("LastSaveDir", QDir::homePath())
                                         .toString())
        .filePath(QStringLiteral("IEC61850客户端日志_%1.log")
                      .arg(QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss")));
    const QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("导出 IEC 61850 日志"), defaultName,
        QStringLiteral("日志文件 (*.log);;文本文件 (*.txt)"));
    if (path.isEmpty())
        return;

    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QMessageBox::warning(this, "导出日志", QString("无法写入文件：%1").arg(file.errorString()));
        return;
    }
    QTextStream stream(&file);
    stream.setCodec("UTF-8");
    stream << "IEC 61850 客户端日志\n"
           << "导出时间：" << QDateTime::currentDateTime().toString(Qt::ISODateWithMs) << '\n'
           << "目标端点：" << ui->le_ip->text().trimmed() << ':' << ui->sp_port->value() << "\n\n"
           << "[通信事件]\n";
    for (int i = 0; i < ui->lw_events->count(); ++i)
        stream << ui->lw_events->item(i)->text() << '\n';
    stream << "\n[报告事件]\n";
    for (int i = 0; i < ui->lw_reports->count(); ++i)
        stream << ui->lw_reports->item(i)->text() << '\n';
    stream << "\n[原始报文]\n";
    for (int i = 0; i < ui->lw_frames->count(); ++i)
        stream << ui->lw_frames->item(i)->text() << '\n';
    if (!file.commit()) {
        QMessageBox::warning(this, "导出日志", QString("保存失败：%1").arg(file.errorString()));
        return;
    }
    QSettings().setValue("LastSaveDir", QFileInfo(path).absolutePath());
    appendEvent(QStringLiteral("日志已导出：%1").arg(path));
}

void Iec61850ClientDialog::onControlSelect()
{
    performControl(Iec61850Client::ControlAction::Select);
}

void Iec61850ClientDialog::onControlOperate()
{
    performControl(Iec61850Client::ControlAction::Operate);
}

void Iec61850ClientDialog::onControlCancel()
{
    performControl(Iec61850Client::ControlAction::Cancel);
}

void Iec61850ClientDialog::onReportControlFinished(
    const QString &domain, const QString &rcbReference,
    Iec61850Client::ReportControlAction action, const PowerComm::Error &error)
{
    setOperationPending(false);
    const QString key = domain + QLatin1Char('/') + rcbReference;
    if (!error) {
        if (action == Iec61850Client::ReportControlAction::Enable)
            m_enabledRcbs.insert(key);
        else if (action == Iec61850Client::ReportControlAction::Disable)
            m_enabledRcbs.remove(key);
    }
    const QString actionText = action == Iec61850Client::ReportControlAction::Enable
        ? QStringLiteral("启用报告")
        : (action == Iec61850Client::ReportControlAction::Disable
               ? QStringLiteral("停用报告") : QStringLiteral("GI"));
    appendEvent(error ? QStringLiteral("%1 %2 失败：%3").arg(actionText, rcbReference,
                                                             error.message)
                      : QStringLiteral("%1 %2 成功").arg(actionText, rcbReference));
    onRcbChanged();
}

void Iec61850ClientDialog::onControlFinished(
    const QString &domain, const QString &controlObject,
    Iec61850Client::ControlAction action, const PowerComm::Error &error)
{
    setOperationPending(false);
    const QString key = domain + QLatin1Char('/') + controlObject;
    if (!error && action == Iec61850Client::ControlAction::Select) {
        SelectedControl selected;
        selected.command = m_pendingControlCommand;
        selected.expiresAt = QDateTime::currentDateTime().addSecs(
            kControlSelectionLifetimeSeconds);
        m_selectedControlCommands.insert(key, selected);
    }
    // Operate/Cancel 失败时保留原 Select 及其原命令，允许在超时前重试或取消。
    if (!error && (action == Iec61850Client::ControlAction::Cancel
                   || action == Iec61850Client::ControlAction::Operate))
        m_selectedControlCommands.remove(key);
    const QString actionText = action == Iec61850Client::ControlAction::Select
        ? QStringLiteral("Select")
        : (action == Iec61850Client::ControlAction::Operate
               ? QStringLiteral("Operate") : QStringLiteral("Cancel"));
    appendEvent(error ? QStringLiteral("控制 %1 %2 失败：%3").arg(actionText,
                                                                 controlObject,
                                                                 error.message)
                      : QStringLiteral("控制 %1 %2 成功").arg(actionText,
                                                              controlObject));
    m_pendingControlObject.clear();
    updateOperationControls();
}

void Iec61850ClientDialog::onReportReceived(const QString &dataset,
                                            const QVector<Iec61850ReportItem> &items,
                                            const Iec61850ReportMetadata &metadata)
{
    // 数据更新页：报告头 + 成员明细（普通列表由旧帮助函数维护容量）
    ++m_reportCount;
    ui->lbl_report_info->setText(QString("%1 条").arg(m_reportCount));
    ui->lbl_report_dataset->setText(dataset.isEmpty() ? QStringLiteral("—") : dataset);
    ui->lbl_report_members->setText(QString::number(items.size()));
    if (metadata.hasSequenceNumber)
        ui->lbl_report_sqnum->setText(QString::number(metadata.sequenceNumber));

    QStringList header;
    header.append(QStringLiteral("报告 %1").arg(
        metadata.reportId.isEmpty() ? QStringLiteral("-") : metadata.reportId));
    header.append(QStringLiteral("DataSet=%1").arg(
        dataset.isEmpty() ? QStringLiteral("-") : dataset));
    if (metadata.hasSequenceNumber)
        header.append(QStringLiteral("SqNum=%1").arg(metadata.sequenceNumber));
    if (metadata.hasEntryTime)
        header.append(QStringLiteral("时标=%1").arg(
            metadata.entryTime.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz"))));
    if (metadata.hasBufferOverflow)
        header.append(QStringLiteral("溢出=%1").arg(metadata.bufferOverflow
                                                       ? QStringLiteral("是")
                                                       : QStringLiteral("否")));
    if (metadata.hasEntryId)
        header.append(QStringLiteral("EntryID=%1").arg(
            QString::fromLatin1(metadata.entryId.toHex().toUpper())));
    if (metadata.hasConfigurationRevision)
        header.append(QStringLiteral("ConfRev=%1").arg(metadata.configurationRevision));
    if (metadata.segmented) {
        header.append(QStringLiteral("分段=%1%2")
                          .arg(metadata.subSequenceNumber)
                          .arg(metadata.moreSegmentsFollow ? QStringLiteral("（后续）")
                                                          : QStringLiteral("（末段）")));
    }
    appendReport(QStringLiteral("── %1（%2 个成员值）")
                     .arg(header.join(QStringLiteral("，")))
                     .arg(items.size()));
    int applied = 0;
    const QString domain = ui->cmb_domain->currentText();
    const QDateTime reportTime = metadata.hasEntryTime && metadata.entryTime.isValid()
        ? metadata.entryTime : QDateTime::currentDateTime();
    int memberIndex = 0;
    for (const Iec61850ReportItem &item : items) {
        ++memberIndex;
        appendReport(QString("    %1 = %2；原因=%3")
                         .arg(item.ref.isEmpty()
                                  ? QString("成员 #%1（引用未知）").arg(memberIndex)
                                  : displayPath(item.ref),
                              item.ok ? valueText(item.value) : QStringLiteral("?"),
                              reportReasonText(item.reasonForInclusion)));
        // 无引用仍展示值，但不能猜测归属并回填变量表。
        if (item.ref.isEmpty())
            continue;
        // 引用形如 域/变量名：命中当前变量表则回填值与更新时间
        const int slash = item.ref.indexOf(QLatin1Char('/'));
        if (slash <= 0 || slash + 1 >= item.ref.size())
            continue;
        const QString refDomain = item.ref.left(slash);
        const QString refItem = item.ref.mid(slash + 1);
        if (!item.ok)
            continue;
        auto cachedDomain = m_domainRows.find(refDomain);
        if (cachedDomain != m_domainRows.end() && cachedDomain->contains(refItem)) {
            VarRow &cached = (*cachedDomain)[refItem];
            cached.value = item.value;
            cached.updateTime = reportTime;
            cached.hasValue = true;
        }
        if (refDomain == domain && m_rows.contains(refItem)) {
            auto it = m_rows.find(refItem);
            it->value = item.value;
            it->updateTime = reportTime;
            it->hasValue = true;
            updateRowCells(m_rowByName.value(refItem, -1), it.value());
            ++applied;
        }
    }
    if (applied > 0)
        appendEvent(QString("报告回填 %1 个变量值").arg(applied));
    updateDetailPane();
}

void Iec61850ClientDialog::appendEvent(const QString &event)
{
    ui->lw_events->appendEvent(event);
}

void Iec61850ClientDialog::appendReport(const QString &line)
{
    appendBoundedListItem(ui->lw_reports, line);
}

void Iec61850ClientDialog::refreshTable()
{
    // 记录选中变量，重建后恢复选中
    const QString selected = selectedVariable();

    ui->table_vars->setRowCount(0);
    m_rowByName.clear();
    int r = 0;
    for (auto it = m_rows.constBegin(); it != m_rows.constEnd(); ++it) {
        if (!rowVisible(it.value()))
            continue;
        ui->table_vars->insertRow(r);
        const VarRow &row_ = it.value();
        auto nameItem = std::make_unique<QTableWidgetItem>(displayPath(row_.name));
        nameItem->setData(Qt::UserRole, row_.name);
        auto iedItem = std::make_unique<QTableWidgetItem>(iedFor(m_variableDomain));
        auto lnItem = std::make_unique<QTableWidgetItem>(row_.ln);
        auto fcItem = std::make_unique<QTableWidgetItem>(row_.fc);
        auto typeItem = std::make_unique<QTableWidgetItem>(row_.typeText);
        auto descItem = std::make_unique<QTableWidgetItem>(row_.desc);
        auto valueItem = std::make_unique<QTableWidgetItem>(
            row_.hasValue ? valueText(row_.value) : QString());
        auto timeItem = std::make_unique<QTableWidgetItem>(
            row_.hasValue ? row_.updateTime.toString("HH:mm:ss") : QString());
        ui->table_vars->setItem(r, ColName, nameItem.release());
        ui->table_vars->setItem(r, ColIED, iedItem.release());
        ui->table_vars->setItem(r, ColLN, lnItem.release());
        ui->table_vars->setItem(r, ColFC, fcItem.release());
        ui->table_vars->setItem(r, ColType, typeItem.release());
        ui->table_vars->setItem(r, ColDesc, descItem.release());
        ui->table_vars->setItem(r, ColValue, valueItem.release());
        ui->table_vars->setItem(r, ColTime, timeItem.release());
        updateRowCells(r, row_);
        m_rowByName.insert(it.key(), r);
        ++r;
    }

    // 恢复选中
    if (!selected.isEmpty()) {
        for (int r2 = 0; r2 < ui->table_vars->rowCount(); ++r2) {
            const QTableWidgetItem *item = ui->table_vars->item(r2, ColName);
            if (item && item->data(Qt::UserRole).toString() == selected) {
                ui->table_vars->selectRow(r2);
                break;
            }
        }
    }
    if (ui->table_vars->currentRow() < 0 && ui->table_vars->rowCount() > 0)
        ui->table_vars->selectRow(0);

    // 变量计数（过滤时显示 显示数/总数）
    const int total = m_rows.size();
    ui->lbl_varinfo->setText(ui->table_vars->rowCount() < total
                                 ? QString("变量：%1/%2").arg(ui->table_vars->rowCount()).arg(total)
                                 : QString("变量：%1").arg(total));
    ui->lbl_footer_varinfo->setText(ui->lbl_varinfo->text());
    updateDetailPane();
    refreshReportControls();
    updateOperationControls();
}

void Iec61850ClientDialog::refreshModelTree()
{
    ui->tree_model->clear();
    if (m_domainVariables.isEmpty() && m_variableDomain.isEmpty())
        return;

    QMap<QString, QStringList> domains = m_domainVariables;
    if (domains.isEmpty() && !m_variableDomain.isEmpty())
        domains.insert(m_variableDomain, m_rows.keys());
    for (auto domainIt = domains.constBegin(); domainIt != domains.constEnd(); ++domainIt) {
        const QString domain = domainIt.key();
        const QString ied = iedFor(domain);
        QTreeWidgetItem *root = ensureTreeChild(ui->tree_model, nullptr, ied);
        root->setExpanded(true);
        QTreeWidgetItem *domainNode = root;
        if (ied != domain || domains.size() > 1) {
            QString ldName = domain;
            if (ldName.startsWith(ied))
                ldName = ldName.mid(ied.size());
            domainNode = ensureTreeChild(ui->tree_model, root,
                                         ldName.isEmpty() ? domain : ldName);
            domainNode->setExpanded(domain == m_variableDomain);
        }

        for (const QString &name : domainIt.value()) {
            const QStringList wireParts = name.split(QLatin1Char('$'), Qt::SkipEmptyParts);
            QStringList parts;
            if (!wireParts.isEmpty()) {
                parts.append(wireParts.first());
                // FC 仍在实时表和原始引用中展示；模型树按参考界面的 LD/LN/DO/DA 分层。
                for (int i = 2; i < wireParts.size(); ++i)
                    parts.append(wireParts.at(i));
            }
            QTreeWidgetItem *parent = domainNode;
            if (parts.isEmpty()) {
                parent = ensureTreeChild(ui->tree_model, parent, name);
            } else {
                for (const QString &part : parts)
                    parent = ensureTreeChild(ui->tree_model, parent, part);
            }
            parent->setData(0, Qt::UserRole, name);
            parent->setData(0, Qt::UserRole + 1, domain);
            parent->setToolTip(0, domain + QLatin1Char('/') + displayPath(name));
        }
    }
    ui->tree_model->sortItems(0, Qt::AscendingOrder);
    for (int i = 0; i < ui->tree_model->topLevelItemCount(); ++i)
        applyTreeFilter(ui->tree_model->topLevelItem(i),
                        ui->le_model_search->text().trimmed());
}

void Iec61850ClientDialog::updateDetailPane()
{
    const QString name = selectedVariable();
    const auto it = m_rows.constFind(name);
    if (it == m_rows.constEnd()) {
        ui->lbl_detail_path->setText(QStringLiteral("—"));
        ui->lbl_detail_lnfc->setText(QStringLiteral("—"));
        ui->lbl_detail_type->setText(QStringLiteral("—"));
        ui->lbl_detail_desc->setText(QStringLiteral("—"));
        ui->lbl_detail_value->setText(QStringLiteral("—"));
        ui->lbl_detail_time->setText(QStringLiteral("—"));
        updateOperationControls();
        return;
    }
    const VarRow &row = it.value();
    ui->lbl_detail_path->setText(displayPath(row.name));
    ui->lbl_detail_lnfc->setText(QStringLiteral("%1 / %2").arg(row.ln, row.fc));
    ui->lbl_detail_type->setText(row.typeText);
    ui->lbl_detail_desc->setText(row.desc.isEmpty() ? QStringLiteral("—") : row.desc);
    ui->lbl_detail_value->setText(row.hasValue ? valueText(row.value) : QStringLiteral("—"));
    ui->lbl_detail_time->setText(
        row.hasValue ? row.updateTime.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz"))
                     : QStringLiteral("—"));
    updateOperationControls();
}

void Iec61850ClientDialog::updateSessionPane()
{
    ui->lsw_sessions->clear();
    QString title;
    switch (m_client.state()) {
    case Iec61850Client::Associated:
        title = QStringLiteral("●  %1").arg(
            m_variableDomain.isEmpty() ? ui->le_ip->text().trimmed()
                                       : iedFor(m_variableDomain));
        break;
    case Iec61850Client::Connecting:
        title = QStringLiteral("●  正在连接");
        break;
    default:
        title = QStringLiteral("○  未连接设备");
        break;
    }
    const QString endpoint = QStringLiteral("%1:%2")
                                 .arg(ui->le_ip->text().trimmed())
                                 .arg(ui->sp_port->value());
    auto item = std::make_unique<QListWidgetItem>(
        title + QLatin1Char('\n') + endpoint);
    item->setSizeHint(QSize(0, 52));
    ui->lsw_sessions->addItem(item.release());
}

void Iec61850ClientDialog::selectVariableInTable(const QString &domain,
                                                 const QString &name)
{
    if (domain.isEmpty() || name.isEmpty())
        return;
    if (domain != m_variableDomain) {
        const int index = ui->cmb_domain->findText(domain);
        if (index >= 0)
            ui->cmb_domain->setCurrentIndex(index);
        else
            loadDomainVariables(domain);
    }
    const int row = m_rowByName.value(name, -1);
    if (row < 0)
        return;
    ui->table_vars->selectRow(row);
    ui->table_vars->scrollToItem(ui->table_vars->item(row, ColName));
    updateDetailPane();
}

void Iec61850ClientDialog::updateRowCells(int row, const VarRow &row_)
{
    if (row < 0 || row >= ui->table_vars->rowCount())
        return;
    if (auto *item = ui->table_vars->item(row, ColValue))
        item->setText(row_.hasValue ? valueText(row_.value) : QString());
    if (auto *item = ui->table_vars->item(row, ColTime))
        item->setText(row_.hasValue
                          ? row_.updateTime.toString("yyyy-MM-dd HH:mm:ss.zzz")
                          : QString());
    if (auto *item = ui->table_vars->item(row, ColValue)) {
        const QString text = item->text();
        if (text.compare(QLatin1String("true"), Qt::CaseInsensitive) == 0)
            item->setForeground(semanticTextColor("success"));
        else if (text.compare(QLatin1String("false"), Qt::CaseInsensitive) == 0)
            item->setForeground(semanticTextColor("error"));
        else
            item->setForeground(QBrush());
    }
}

Iec61850ClientDialog::VarRow Iec61850ClientDialog::makeVarRow(const QString &name) const
{
    VarRow row_;
    row_.name = name;
    row_.ln = name.section(QLatin1Char('$'), 0, 0);
    row_.fc = name.section(QLatin1Char('$'), 1, 1);
    row_.typeText = typeTextOfFc(row_.fc);
    row_.desc = descFor(m_variableDomain, name);
    return row_;
}

QString Iec61850ClientDialog::descFor(const QString &domain, const QString &name) const
{
    // 1) 精确引用匹配（SCD FCDA 级）
    const QString exact = m_refToDesc.value(domain + "/" + name);
    if (!exact.isEmpty())
        return exact;
    // 2) DOI 兜底："完整域/LN.DO"，IED 未映射也不能借用其他设备的描述。
    const QString ln = name.section(QLatin1Char('$'), 0, 0);
    const QString doTop = name.section(QLatin1Char('$'), 2, 2);
    if (domain.isEmpty() || ln.isEmpty() || doTop.isEmpty())
        return QString();
    return m_doiToDesc.value(domain + "/" + ln + "." + doTop);
}

QString Iec61850ClientDialog::iedFor(const QString &domain) const
{
    // 未加载 SCD 或域未命中映射时退化为域名本身（域名含 IED 信息）
    const QString ied = m_domainToIed.value(domain);
    return ied.isEmpty() ? domain : ied;
}

bool Iec61850ClientDialog::rowVisible(const VarRow &row_) const
{
    const QString type = ui->cmb_type->currentText();
    if (type != QStringLiteral("全部") && type != row_.typeText)
        return false;
    const QString keyword = ui->le_search->text().trimmed();
    if (!keyword.isEmpty()
        && !row_.name.contains(keyword, Qt::CaseInsensitive)
        && !row_.desc.contains(keyword, Qt::CaseInsensitive))
        return false;
    return true;
}

QString Iec61850ClientDialog::selectedVariable() const
{
    const int row = ui->table_vars->currentRow();
    if (row < 0 || row >= ui->table_vars->rowCount())
        return QString();
    const QTableWidgetItem *item = ui->table_vars->item(row, ColName);
    return item ? item->data(Qt::UserRole).toString() : QString();
}

void Iec61850ClientDialog::onDomainChanged(const QString &domain)
{
    if (domain == m_variableDomain)
        return;
    clearReadQueue();
    if (m_domainVariables.contains(domain))
        loadDomainVariables(domain);
    else {
        m_variableDomain.clear();
        m_rows.clear();
        refreshTable();
        refreshModelTree();
        updateSessionPane();
    }
}

void Iec61850ClientDialog::setOperationPending(bool pending)
{
    m_operationPending = pending;
    const bool enabled = m_client.isAssociated() && !pending;
    ui->btn_list_domains->setEnabled(enabled);
    ui->btn_list_vars->setEnabled(enabled);
    ui->btn_read_model->setEnabled(enabled);
    ui->btn_read->setEnabled(enabled);
    ui->btn_read_all->setEnabled(enabled);
    ui->cmb_domain->setEnabled(enabled);
    ui->btn_subscribe_reports->setEnabled(enabled && !selectedRcb().isEmpty());
    ui->btn_gi->setEnabled(enabled
                           && m_enabledRcbs.contains(ui->cmb_domain->currentText()
                                                    + QLatin1Char('/') + selectedRcb()));
    updateOperationControls();
}

void Iec61850ClientDialog::loadDomainVariables(const QString &domain)
{
    if (domain.isEmpty())
        return;
    if (!m_variableDomain.isEmpty() && !m_rows.isEmpty())
        m_domainRows.insert(m_variableDomain, m_rows);
    m_variableDomain = domain;
    m_rows = m_domainRows.value(domain);
    if (m_rows.isEmpty()) {
        for (const QString &name : m_domainVariables.value(domain))
            m_rows.insert(name, makeVarRow(name));
    }
    refreshTable();
    refreshModelTree();
    updateSessionPane();
}

bool Iec61850ClientDialog::requestNextModelDomain()
{
    if (m_modelReadQueue.isEmpty())
        return false;
    const QString domain = m_modelReadQueue.takeFirst();
    if (m_client.requestNameList(domain))
        return true;
    appendEvent(QStringLiteral("域 %1 的模型请求未受理").arg(domain));
    m_modelReadQueue.clear();
    return false;
}

void Iec61850ClientDialog::refreshReportControls()
{
    const QString previous = selectedRcb();
    QSet<QString> rcbSet;
    QStringList names = m_domainVariables.value(ui->cmb_domain->currentText());
    if (names.isEmpty())
        names = m_rows.keys();
    for (const QString &name : names) {
        const QStringList parts = name.split(QLatin1Char('$'), Qt::SkipEmptyParts);
        if (parts.size() >= 3
            && (parts.at(1) == QLatin1String("BR")
                || parts.at(1) == QLatin1String("RP")))
            rcbSet.insert(parts.mid(0, 3).join(QLatin1Char('$')));
    }
    QStringList rcbs = rcbSet.values();
    rcbs.sort();
    {
        const QSignalBlocker blocker(ui->cmb_rcb);
        ui->cmb_rcb->clear();
        ui->cmb_rcb->addItems(rcbs);
        const int previousIndex = ui->cmb_rcb->findText(previous);
        if (previousIndex >= 0)
            ui->cmb_rcb->setCurrentIndex(previousIndex);
    }
    onRcbChanged();
}

QString Iec61850ClientDialog::selectedRcb() const
{
    return ui->cmb_rcb->currentText().trimmed();
}

void Iec61850ClientDialog::onRcbChanged()
{
    const QString domain = ui->cmb_domain->currentText();
    const QString rcb = selectedRcb();
    bool enabled = m_enabledRcbs.contains(domain + QLatin1Char('/') + rcb);
    const auto row = m_rows.constFind(rcb + QStringLiteral("$RptEna"));
    if (row != m_rows.constEnd() && row->hasValue) {
        enabled = row->value.toBool();
        if (enabled)
            m_enabledRcbs.insert(domain + QLatin1Char('/') + rcb);
        else
            m_enabledRcbs.remove(domain + QLatin1Char('/') + rcb);
    }
    const auto datasetRow = m_rows.constFind(rcb + QStringLiteral("$DatSet"));
    ui->lbl_report_dataset->setText(
        datasetRow != m_rows.constEnd() && datasetRow->hasValue
            ? valueText(datasetRow->value) : QStringLiteral("—"));
    const auto showRcbValue = [this, &rcb](const QString &suffix, QLabel *label,
                                           const QString &unit = QString()) {
        const auto valueRow = m_rows.constFind(rcb + suffix);
        label->setText(valueRow != m_rows.constEnd() && valueRow->hasValue
                           ? valueText(valueRow->value) + unit
                           : QStringLiteral("—"));
    };
    showRcbValue(QStringLiteral("$BufTm"), ui->lbl_report_buftm,
                 QStringLiteral(" ms"));
    showRcbValue(QStringLiteral("$IntgPd"), ui->lbl_report_intgpd,
                 QStringLiteral(" ms"));
    showRcbValue(QStringLiteral("$SqNum"), ui->lbl_report_sqnum);
    ui->lbl_report_enabled->setText(enabled ? QStringLiteral("TRUE")
                                            : QStringLiteral("FALSE"));
    ui->lbl_report_enabled->setProperty("state", enabled ? "success" : "inactive");
    refreshStyle(ui->lbl_report_enabled);
    {
        const QSignalBlocker blocker(ui->btn_subscribe_reports);
        ui->btn_subscribe_reports->setChecked(enabled);
        ui->btn_subscribe_reports->setText(enabled ? QStringLiteral("取消订阅")
                                                   : QStringLiteral("订阅报告"));
    }
    const bool ready = m_client.isAssociated() && !m_operationPending && !rcb.isEmpty();
    ui->btn_subscribe_reports->setEnabled(ready);
    ui->btn_gi->setEnabled(ready && enabled);
}

QString Iec61850ClientDialog::selectedControlObject() const
{
    const QString selected = selectedVariable();
    const QStringList parts = selected.split(QLatin1Char('$'), Qt::SkipEmptyParts);
    if (parts.size() < 3)
        return {};
    QStringList candidates;
    if (parts.at(1) == QLatin1String("CO") || parts.at(1) == QLatin1String("SP"))
        candidates.append(parts.mid(0, 3).join(QLatin1Char('$')));
    else {
        candidates.append(parts.at(0) + QStringLiteral("$CO$") + parts.at(2));
        candidates.append(parts.at(0) + QStringLiteral("$SP$") + parts.at(2));
    }
    for (const QString &candidate : candidates) {
        if (controlObjectHas(candidate, QStringLiteral("$Oper")))
            return candidate;
    }
    return {};
}

bool Iec61850ClientDialog::controlObjectHas(const QString &controlObject,
                                            const QString &suffix) const
{
    QStringList names = m_domainVariables.value(ui->cmb_domain->currentText());
    if (names.isEmpty())
        names = m_rows.keys();
    const QString exact = controlObject + suffix;
    for (const QString &name : names) {
        if (name == exact || name.startsWith(exact + QLatin1Char('$')))
            return true;
    }
    return false;
}

Iec61850Client::ControlCommand Iec61850ClientDialog::controlCommandFromUi()
{
    Iec61850Client::ControlCommand command;
    switch (operationControlChoice(ui->cmb_operation_value->currentText())) {
    case 0:
        command.value = true;
        command.valueKind = Iec61850Client::ControlValueKind::Boolean;
        break;
    case 1:
        command.value = false;
        command.valueKind = Iec61850Client::ControlValueKind::Boolean;
        break;
    case 2:
        command.value = 2;
        command.valueKind = Iec61850Client::ControlValueKind::DoublePoint;
        break;
    default:
        command.value = 1;
        command.valueKind = Iec61850Client::ControlValueKind::DoublePoint;
        break;
    }
    command.originCategory = 3;
    command.originIdentifier = QByteArrayLiteral("pointmatchguide");
    command.controlNumber = ++m_controlNumber;
    command.timestamp = QDateTime::currentDateTimeUtc();
    return command;
}

void Iec61850ClientDialog::performControl(Iec61850Client::ControlAction action)
{
    const QString domain = ui->cmb_domain->currentText();
    const QString controlObject = selectedControlObject();
    if (!m_client.isAssociated() || controlObject.isEmpty()) {
        QMessageBox::information(this, "控制", "请选择具有 CO/SP Oper 对象的可控数据对象。");
        return;
    }
    const QString key = domain + QLatin1Char('/') + controlObject;
    auto selected = m_selectedControlCommands.find(key);
    if (selected != m_selectedControlCommands.end()
        && selected->expiresAt <= QDateTime::currentDateTime()) {
        m_selectedControlCommands.erase(selected);
        selected = m_selectedControlCommands.end();
        appendEvent(QStringLiteral("控制对象 %1 的 Select 已超时，请重新选择")
                        .arg(controlObject));
    }
    const bool hasSbow = controlObjectHas(controlObject, QStringLiteral("$SBOw"));
    const bool hasSbo = controlObjectHas(controlObject, QStringLiteral("$SBO"));
    const bool selectRequired = hasSbow || hasSbo;
    const bool usesSelectedCommand = action != Iec61850Client::ControlAction::Select
                                  && selected != m_selectedControlCommands.end();
    if (!usesSelectedCommand
        && operationControlChoice(ui->cmb_operation_value->currentText()) < 0) {
        QMessageBox::information(
            this, "控制", "遥控请选择 TRUE、FALSE、合位 DPC 2 或分位 DPC 1。");
        return;
    }
    if (action == Iec61850Client::ControlAction::Select && !selectRequired) {
        appendEvent(QStringLiteral("当前控制对象是直接控制模型，不需要 Select"));
        return;
    }
    if (action != Iec61850Client::ControlAction::Select && selectRequired
        && selected == m_selectedControlCommands.end()) {
        appendEvent(QStringLiteral("控制对象尚未 Select 或 Select 已超时"));
        updateOperationControls();
        return;
    }
    Iec61850Client::ControlCommand command;
    if (action != Iec61850Client::ControlAction::Select
        && selected != m_selectedControlCommands.end())
        command = selected->command;
    else
        command = controlCommandFromUi();
    const Iec61850Client::SelectMode selectMode = hasSbow
        ? Iec61850Client::SelectMode::SelectWithValue
        : Iec61850Client::SelectMode::Normal;
    if (m_client.control(domain, controlObject, action, command, selectMode)) {
        m_pendingControlCommand = command;
        m_pendingControlObject = key;
        setOperationPending(true);
    } else {
        appendEvent(QStringLiteral("控制请求未受理：客户端正忙、对象不支持或参数无效"));
    }
}

void Iec61850ClientDialog::updateOperationControls()
{
    const QString variable = selectedVariable();
    const bool hasWriteTarget = !variable.isEmpty()
        && !m_variableDomain.isEmpty()
        && ui->cmb_domain->currentText() == m_variableDomain
        && m_rows.contains(variable);
    const QString controlObject = selectedControlObject();
    const QString key = ui->cmb_domain->currentText() + QLatin1Char('/') + controlObject;
    auto selected = m_selectedControlCommands.find(key);
    if (selected != m_selectedControlCommands.end()
        && selected->expiresAt <= QDateTime::currentDateTime()) {
        m_selectedControlCommands.erase(selected);
        selected = m_selectedControlCommands.end();
        appendEvent(QStringLiteral("控制对象 %1 的 Select 已超时，请重新选择")
                        .arg(controlObject));
    }
    const bool associated = m_client.isAssociated();
    const bool ready = associated && !m_operationPending && !controlObject.isEmpty();
    const bool hasSelection = selected != m_selectedControlCommands.end();
    const bool hasSbow = controlObjectHas(controlObject, QStringLiteral("$SBOw"));
    const bool hasSbo = controlObjectHas(controlObject, QStringLiteral("$SBO"));
    const bool selectRequired = hasSbow || hasSbo;
    const bool validControlValue = operationControlChoice(
        ui->cmb_operation_value->currentText()) >= 0;
    QVariant writeValue;
    const bool validWriteValue = parseOperationWriteValue(
        ui->cmb_operation_value->currentText(), &writeValue);

    ui->lbl_operation_target->setText(
        hasWriteTarget
            ? QStringLiteral("写入：%1").arg(displayPath(variable))
            : QStringLiteral("写入：请选择变量"));
    ui->lbl_operation_target->setToolTip(
        hasWriteTarget ? m_variableDomain + QLatin1Char('/') + variable : QString());
    ui->lbl_operation_target->setProperty(
        "state", hasWriteTarget ? "value" : "inactive");

    QString controlState;
    const char *controlStateStyle = "inactive";
    const QString controlMode = hasSbow ? QStringLiteral("增强安全（SBOw）")
                              : hasSbo ? QStringLiteral("普通安全（SBO）")
                                       : QStringLiteral("直接控制");
    if (!associated) {
        controlState = controlObject.isEmpty()
            ? QStringLiteral("控制：未连接")
            : QStringLiteral("控制：%1 · %2 · 未连接")
                  .arg(displayPath(controlObject), controlMode);
    } else if (controlObject.isEmpty()) {
        controlState = QStringLiteral("控制：当前变量无可用 Oper");
    } else if (m_operationPending) {
        controlState = QStringLiteral("控制：%1 · %2 · 操作进行中…")
                           .arg(displayPath(controlObject), controlMode);
        controlStateStyle = "pending";
    } else if (hasSelection) {
        const qint64 seconds = qMax<qint64>(
            0, QDateTime::currentDateTime().secsTo(selected->expiresAt));
        controlState = QStringLiteral("控制：%1 · %2 · 已 Select，剩余 %3 秒")
                           .arg(displayPath(controlObject), controlMode)
                           .arg(seconds);
        controlStateStyle = "success";
    } else if (!validControlValue) {
        controlState = QStringLiteral("控制：%1 · %2 · 请选择标准控制值")
                           .arg(displayPath(controlObject), controlMode);
        controlStateStyle = "error";
    } else if (selectRequired) {
        controlState = QStringLiteral("控制：%1 · %2 · 待 Select")
                           .arg(displayPath(controlObject), controlMode);
        controlStateStyle = "pending";
    } else {
        controlState = QStringLiteral("控制：%1 · %2 · 可直接执行")
                           .arg(displayPath(controlObject), controlMode);
        controlStateStyle = "success";
    }
    ui->lbl_operation_control->setText(controlState);
    ui->lbl_operation_control->setToolTip(
        controlObject.isEmpty()
            ? QString()
            : ui->cmb_domain->currentText() + QLatin1Char('/') + controlObject);
    ui->lbl_operation_control->setProperty("state", controlStateStyle);
    refreshStyle(ui->lbl_operation_target);
    refreshStyle(ui->lbl_operation_control);

    const bool inputReady = associated && !m_operationPending && hasWriteTarget;
    ui->cmb_operation_value->setEnabled(inputReady && !hasSelection);
    ui->btn_write->setEnabled(inputReady && !hasSelection && validWriteValue);
    ui->btn_control_select->setEnabled(
        ready && validControlValue && selectRequired && !hasSelection);
    ui->btn_control_operate->setEnabled(
        ready && controlObjectHas(controlObject, QStringLiteral("$Oper"))
        && (validControlValue || hasSelection) && (!selectRequired || hasSelection));
    ui->btn_control_cancel->setEnabled(
        ready && hasSelection
        && controlObjectHas(controlObject, QStringLiteral("$Cancel")));
}

void Iec61850ClientDialog::onClockTick()
{
    ui->lbl_local_time->setText(
        QStringLiteral("本地时间：%1")
            .arg(QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss")));
    qint64 elapsed = 0;
    if (m_associatedAt.isValid())
        elapsed = qMax<qint64>(0, m_associatedAt.secsTo(QDateTime::currentDateTime()));
    const qint64 hours = elapsed / 3600;
    const qint64 minutes = (elapsed / 60) % 60;
    const qint64 seconds = elapsed % 60;
    ui->lbl_session_duration->setText(
        QStringLiteral("会话：%1:%2:%3")
            .arg(hours, 2, 10, QLatin1Char('0'))
            .arg(minutes, 2, 10, QLatin1Char('0'))
            .arg(seconds, 2, 10, QLatin1Char('0')));
    updateOperationControls();
}
