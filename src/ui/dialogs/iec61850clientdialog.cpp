#include "iec61850clientdialog.h"
#include "ui_iec61850clientdialog.h"
#include "core/simu61850framepolicy.h"
#include "custom_widgets/communicationeventwidget.h"
#include "custom_widgets/framepreviewwidget.h"
#include "ui/simuuihelper.h"
#include "include/dataparsers.h"

#include <QMessageBox>
#include <QHeaderView>
#include <QFileDialog>
#include <QFileInfo>
#include <QSettings>
#include <QDir>
#include <cmath>
#include <limits>

namespace {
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
        return v.toDateTime().toString(QStringLiteral("HH:mm:ss.zzz"));
    return v.toString();
}
} // namespace

Iec61850ClientDialog::Iec61850ClientDialog(QWidget *parent)
    : QDialog(parent)
    , ui(std::make_unique<Ui::Iec61850ClientDialog>())
{
    ui->setupUi(this);
    ui->lw_frames->configure(simu61850FrameFunctionFilters(),
                             QStringLiteral("IEC61850报文"));
    qRegisterMetaType<QVector<Iec61850ReportItem>>("QVector<Iec61850ReportItem>");

    // 类型过滤下拉（首项"全部"）
    ui->cmb_type->addItem(QStringLiteral("全部"));
    for (const QString &t : {QStringLiteral("遥信"), QStringLiteral("遥测"),
                             QStringLiteral("遥控"), QStringLiteral("遥调"),
                             QStringLiteral("其他")})
        ui->cmb_type->addItem(t);

    ui->table_vars->setSelectionBehavior(QAbstractItemView::SelectRows);
    ui->table_vars->setEditTriggers(QAbstractItemView::NoEditTriggers);
    ui->table_vars->setAlternatingRowColors(true);
    // 描述列尽量宽，变量名列次之，其余列按内容自适应
    ui->table_vars->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    ui->table_vars->horizontalHeader()->resizeSection(ColName, 260);
    ui->table_vars->horizontalHeader()->resizeSection(ColIED, 90);
    ui->table_vars->horizontalHeader()->resizeSection(ColLN, 90);
    ui->table_vars->horizontalHeader()->resizeSection(ColFC, 50);
    ui->table_vars->horizontalHeader()->resizeSection(ColType, 60);
    ui->table_vars->horizontalHeader()->resizeSection(ColDesc, 280);
    ui->table_vars->horizontalHeader()->resizeSection(ColValue, 110);
    ui->table_vars->horizontalHeader()->resizeSection(ColTime, 100);
    // 表头右键可勾选显示/隐藏列（与点表界面一致）
    setupTableHeaderContextMenu(ui->table_vars);
    // 数据更新不是通信事件，仍使用普通列表的复制/清空菜单。
    setupListContextMenu(ui->lw_reports);

    connect(ui->btn_connect, &QPushButton::clicked, this, &Iec61850ClientDialog::onConnect);
    connect(ui->btn_disconnect, &QPushButton::clicked, this, &Iec61850ClientDialog::onDisconnect);
    connect(ui->btn_choose_scd, &QPushButton::clicked,
            this, &Iec61850ClientDialog::onChooseScd);
    connect(ui->btn_list_domains, &QPushButton::clicked,
            this, &Iec61850ClientDialog::onListDomains);
    connect(ui->btn_list_vars, &QPushButton::clicked,
            this, &Iec61850ClientDialog::onListVars);
    connect(ui->btn_read, &QPushButton::clicked, this, &Iec61850ClientDialog::onReadSelected);
    connect(ui->btn_read_all, &QPushButton::clicked, this, &Iec61850ClientDialog::onReadAll);
    connect(ui->btn_write, &QPushButton::clicked, this, &Iec61850ClientDialog::onWriteSelected);
    connect(ui->cmb_domain, &QComboBox::currentTextChanged,
            this, &Iec61850ClientDialog::onDomainChanged);
    connect(ui->cmb_type, &QComboBox::currentTextChanged,
            this, &Iec61850ClientDialog::onFilterChanged);
    connect(ui->le_search, &QLineEdit::textChanged,
            this, &Iec61850ClientDialog::onFilterChanged);
    connect(ui->table_vars, &QTableWidget::cellDoubleClicked,
            this, &Iec61850ClientDialog::onRowDoubleClicked);
    connect(ui->btn_close, &QPushButton::clicked, this, &QDialog::accept);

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
    connect(&m_client, &Iec61850Client::reportReceived,
            this, &Iec61850ClientDialog::onReportReceived);

    onClientStateChanged(Iec61850Client::Disconnected);
    refreshTable();
}

Iec61850ClientDialog::~Iec61850ClientDialog() = default;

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
    refreshTable();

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

    ui->lbl_scd_path->setText(path);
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
    m_client.connectTo(ip, ui->sp_port->value());
}

void Iec61850ClientDialog::onDisconnect()
{
    m_client.disconnect();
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
    appendEvent(QString("开始批量读取：%1 个变量").arg(m_readQueue.size()));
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
    const QString text = ui->le_wr_value->text().trimmed();
    QVariant value;
    switch (ui->cmb_wr_type->currentIndex()) {
    case 0:   // 布尔
        if (text == "1" || text.compare("true", Qt::CaseInsensitive) == 0) {
            value = true;
        } else if (text == "0" || text.compare("false", Qt::CaseInsensitive) == 0) {
            value = false;
        } else {
            QMessageBox::warning(this, "写入", "布尔值只允许输入 0、1、false 或 true。");
            return;
        }
        break;
    case 1: { // 浮点
        bool ok = false;
        const double number = text.toDouble(&ok);
        if (!ok || !std::isfinite(number)
            || std::abs(number) > std::numeric_limits<float>::max()) {
            QMessageBox::warning(this, "写入", "请输入有效的单精度浮点数。");
            return;
        }
        value = number;
        break;
    }
    default: { // 整数
        bool ok = false;
        const qlonglong number = text.toLongLong(&ok);
        if (!ok || number < std::numeric_limits<qint32>::min()
            || number > std::numeric_limits<qint32>::max()) {
            QMessageBox::warning(this, "写入", "请输入有效的 32 位有符号整数。");
            return;
        }
        value = static_cast<int>(number);
        break;
    }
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
    if (m_client.readVariable(domain, item->text()))
        setOperationPending(true);
    else
        appendEvent("读取请求未受理：客户端正忙或未关联");
}

void Iec61850ClientDialog::onClientStateChanged(Iec61850Client::State state)
{
    if (ui->lbl_status) {
        switch (state) {
        case Iec61850Client::Associated:
            ui->lbl_status->setText("● 已关联");
            ui->lbl_status->setStyleSheet("color: green; font-weight: bold;");
            break;
        case Iec61850Client::Connecting:
            ui->lbl_status->setText("● 连接中...");
            ui->lbl_status->setStyleSheet("color: orange; font-weight: bold;");
            break;
        default:
            ui->lbl_status->setText("● 已断开");
            ui->lbl_status->setStyleSheet("color: red; font-weight: bold;");
            break;
        }
    }
    const bool assoc = (state == Iec61850Client::Associated);
    const bool connecting = (state == Iec61850Client::Connecting);
    ui->btn_connect->setEnabled(!assoc && !connecting);
    ui->btn_disconnect->setEnabled(assoc || connecting);
    if (!assoc) {
        m_operationPending = false;
        clearReadQueue();
        m_variableDomain.clear();
        m_rows.clear();
        refreshTable();
    }
    ui->btn_list_domains->setEnabled(assoc && !m_operationPending);
    ui->btn_list_vars->setEnabled(assoc && !m_operationPending);
    ui->btn_read->setEnabled(assoc && !m_operationPending);
    ui->btn_read_all->setEnabled(assoc && !m_operationPending);
    ui->btn_write->setEnabled(assoc && !m_operationPending);
    ui->cmb_domain->setEnabled(assoc && !m_operationPending);
    ui->le_ip->setEnabled(!assoc && !connecting);
    ui->sp_port->setEnabled(!assoc && !connecting);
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
    if (!domain.isEmpty() && domain != ui->cmb_domain->currentText())
        return;
    const bool complete = !error;
    if (domain.isEmpty()) {
        // VMD 域列表
        setOperationPending(false);
        if (!complete) {
            appendEvent("获取域列表失败");
            return;
        }
        ui->cmb_domain->clear();
        ui->cmb_domain->addItems(names);
        appendEvent(QString("获取域列表完成：%1 个域").arg(names.size()));
        return;
    }
    setOperationPending(false);
    if (complete) {
        clearReadQueue();
        m_variableDomain = domain;
        m_rows.clear();
        for (const QString &n : names)
            m_rows.insert(n, makeVarRow(n));
        refreshTable();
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
        }
        appendEvent(QString("读取 %1 = %2").arg(item, valueText(value)));
        // 批量读取链：还有排队项则继续
        if (!m_readQueue.isEmpty() && readNextQueued())
            return;
    } else {
        appendEvent(QString("读取 %1 失败：%2").arg(item, error.message));
        clearReadQueue();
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

void Iec61850ClientDialog::onReportReceived(const QString &dataset,
                                            const QVector<Iec61850ReportItem> &items)
{
    // 数据更新页：报告头 + 成员明细（普通列表由旧帮助函数维护容量）
    ++m_reportCount;
    ui->lbl_report_info->setText(QString("报告：%1 条").arg(m_reportCount));

    appendReport(QString("── 报告 %1（%2 个成员值）")
                     .arg(dataset.isEmpty() ? QStringLiteral("-") : dataset)
                     .arg(items.size()));
    int applied = 0;
    const QString domain = ui->cmb_domain->currentText();
    int memberIndex = 0;
    for (const Iec61850ReportItem &item : items) {
        ++memberIndex;
        appendReport(QString("    %1 = %2")
                         .arg(item.ref.isEmpty() ? QString("成员 #%1（引用未知）").arg(memberIndex) : item.ref,
                              item.ok ? valueText(item.value) : QStringLiteral("?")));
        // 无引用仍展示值，但不能猜测归属并回填变量表。
        if (item.ref.isEmpty())
            continue;
        // 引用形如 域/变量名：命中当前变量表则回填值与更新时间
        const int slash = item.ref.indexOf(QLatin1Char('/'));
        if (slash <= 0 || slash + 1 >= item.ref.size())
            continue;
        const QString refDomain = item.ref.left(slash);
        const QString refItem = item.ref.mid(slash + 1);
        if (!item.ok || refDomain != domain || !m_rows.contains(refItem))
            continue;
        auto it = m_rows.find(refItem);
        it->value = item.value;
        it->updateTime = QDateTime::currentDateTime();
        it->hasValue = true;
        updateRowCells(m_rowByName.value(refItem, -1), it.value());
        ++applied;
    }
    if (applied > 0)
        appendEvent(QString("报告回填 %1 个变量值").arg(applied));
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
        auto nameItem = std::make_unique<QTableWidgetItem>(row_.name);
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
        m_rowByName.insert(it.key(), r);
        ++r;
    }

    // 恢复选中
    if (!selected.isEmpty()) {
        for (int r2 = 0; r2 < ui->table_vars->rowCount(); ++r2) {
            const QTableWidgetItem *item = ui->table_vars->item(r2, ColName);
            if (item && item->text() == selected) {
                ui->table_vars->selectRow(r2);
                break;
            }
        }
    }

    // 变量计数（过滤时显示 显示数/总数）
    const int total = m_rows.size();
    ui->lbl_varinfo->setText(ui->table_vars->rowCount() < total
                                 ? QString("变量：%1/%2").arg(ui->table_vars->rowCount()).arg(total)
                                 : QString("变量：%1").arg(total));
}

void Iec61850ClientDialog::updateRowCells(int row, const VarRow &row_)
{
    if (row < 0 || row >= ui->table_vars->rowCount())
        return;
    if (auto *item = ui->table_vars->item(row, ColValue))
        item->setText(row_.hasValue ? valueText(row_.value) : QString());
    if (auto *item = ui->table_vars->item(row, ColTime))
        item->setText(row_.hasValue ? row_.updateTime.toString("HH:mm:ss") : QString());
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
    return item ? item->text() : QString();
}

void Iec61850ClientDialog::onDomainChanged(const QString &domain)
{
    // 域切换后旧变量名不可用于新域，必须重新获取变量列表。
    if (domain == m_variableDomain)
        return;
    clearReadQueue();
    m_variableDomain.clear();
    m_rows.clear();
    refreshTable();
}

void Iec61850ClientDialog::setOperationPending(bool pending)
{
    m_operationPending = pending;
    const bool enabled = m_client.isAssociated() && !pending;
    ui->btn_list_domains->setEnabled(enabled);
    ui->btn_list_vars->setEnabled(enabled);
    ui->btn_read->setEnabled(enabled);
    ui->btn_read_all->setEnabled(enabled);
    ui->btn_write->setEnabled(enabled);
    ui->cmb_domain->setEnabled(enabled);
}
