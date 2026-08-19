#include "iec61850serverdialog.h"
#include "ui_iec61850serverdialog.h"

#include "dbtypes.h"
#include "p6data.h"
#include "ui/simuuihelper.h"

#include <QFileDialog>
#include <QFileInfo>
#include <QSettings>
#include <QDir>
#include <QFile>
#include <QInputDialog>
#include <QMessageBox>
#include <QHeaderView>
#include <QDateTime>

Iec61850ServerDialog::Iec61850ServerDialog(QWidget *parent)
    : QDialog(parent)
    , ui(std::make_unique<Ui::Iec61850ServerDialog>())
{
    ui->setupUi(this);

    ui->table_points->setColumnCount(5);
    ui->table_points->setHorizontalHeaderLabels(
        {QStringLiteral("引用"), QStringLiteral("描述"), QStringLiteral("类型"),
         QStringLiteral("值"), QStringLiteral("品质")});
    ui->table_points->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    ui->table_points->setSelectionBehavior(QAbstractItemView::SelectRows);
    ui->table_points->setEditTriggers(QAbstractItemView::NoEditTriggers);
    ui->table_points->setAlternatingRowColors(true);
    setupEventListContextMenu(ui->lw_events);
    setupEventListContextMenu(ui->lw_frames);

    m_statusTimer.setInterval(1000);
    connect(&m_statusTimer, &QTimer::timeout, this, &Iec61850ServerDialog::updateStatus);
    m_statusTimer.start();

    connect(ui->btn_choose_scd, &QPushButton::clicked, this, &Iec61850ServerDialog::onChooseScd);
    connect(ui->btn_start, &QPushButton::clicked, this, &Iec61850ServerDialog::onStart);
    connect(ui->btn_stop, &QPushButton::clicked, this, &Iec61850ServerDialog::onStop);
    connect(ui->btn_close, &QPushButton::clicked, this, &QDialog::accept);
    connect(ui->table_points, &QTableWidget::cellDoubleClicked,
            this, &Iec61850ServerDialog::onRowDoubleClicked);

    connect(&m_server, &Ported61850Server::stateChanged,
            this, &Iec61850ServerDialog::onServerStateChanged);
    connect(&m_server, &Ported61850Server::eventOccurred,
            this, &Iec61850ServerDialog::onServerEvent);
    connect(&m_server, &Ported61850Server::frameSent, this,
            [this](const QByteArray &raw) { appendFrameToList(ui->lw_frames, raw, true); },
            Qt::QueuedConnection);
    connect(&m_server, &Ported61850Server::frameReceived, this,
            [this](const QByteArray &raw) { appendFrameToList(ui->lw_frames, raw, false); },
            Qt::QueuedConnection);
    connect(&m_server, &Ported61850Server::errorOccurred,
            this, &Iec61850ServerDialog::onServerError);
    connect(&m_server, &Ported61850Server::clientConnected,
            this, [this](const QString &, const QString &) { updateStatus(); });
    connect(&m_server, &Ported61850Server::clientDisconnected,
            this, [this](const QString &, const QString &) { updateStatus(); });

    onServerStateChanged(Ported61850Server::Stopped);
    refreshTable();
}

Iec61850ServerDialog::~Iec61850ServerDialog() = default;

void Iec61850ServerDialog::onChooseScd()
{
    const QString lastDir = QSettings().value("LastOpenDir", QDir::homePath()).toString();
    const QString path = QFileDialog::getOpenFileName(this, "选择SCD文件",
                                                      lastDir, "SCD文件(*.scd *.xml)");
    if (path.isEmpty())
        return;
    QSettings().setValue("LastOpenDir", QFileInfo(path).absolutePath());
    ui->lbl_scd_path->setText(path);
    appendEvent(QString("选择SCD：%1").arg(path));
}

void Iec61850ServerDialog::onStart()
{
    const QString scd = ui->lbl_scd_path->text().trimmed();
    if (scd.isEmpty() || scd == "—" || !QFile::exists(scd)) {
        QMessageBox::warning(this, "61850服务端", "请先选择有效的 SCD 文件。");
        return;
    }
    const QString ip = ui->le_ip->text().trimmed();
    QString err;
    m_server.setScdFile(scd);
    if (!m_server.startServer(ip.isEmpty() ? QStringLiteral("0.0.0.0") : ip,
                              ui->sp_port->value(), &err)) {
        QMessageBox::warning(this, "61850服务端",
                             err.isEmpty() ? QStringLiteral("启动参数校验失败") : err);
        return;
    }
    appendEvent(QString("正在启动 61850 服务端（%1:%2）...")
                    .arg(ip.isEmpty() ? "0.0.0.0" : ip).arg(ui->sp_port->value()));
}

void Iec61850ServerDialog::onStop()
{
    m_server.stopServer();
}

void Iec61850ServerDialog::onServerStateChanged(Ported61850Server::ServerState state)
{
    if (ui->lbl_status) {
        switch (state) {
        case Ported61850Server::Running:
            ui->lbl_status->setText("● 运行中");
            ui->lbl_status->setStyleSheet("color: green; font-weight: bold;");
            m_startTime = QDateTime::currentDateTime();
            // SCD 模型加载完成，构建点表
            buildPointTable();
            break;
        case Ported61850Server::Starting:
            ui->lbl_status->setText("● 启动中...");
            ui->lbl_status->setStyleSheet("color: orange; font-weight: bold;");
            break;
        default:
            ui->lbl_status->setText("● 已停止");
            ui->lbl_status->setStyleSheet("color: red; font-weight: bold;");
            m_startTime = QDateTime();
            break;
        }
    }
    const bool running = (state == Ported61850Server::Running);
    const bool starting = (state == Ported61850Server::Starting);
    ui->btn_start->setEnabled(!running && !starting);
    ui->btn_stop->setEnabled(running || starting);
    ui->btn_choose_scd->setEnabled(!running && !starting);
    ui->le_ip->setEnabled(!running && !starting);
    ui->sp_port->setEnabled(!running && !starting);
    updateStatus();
}

void Iec61850ServerDialog::onServerEvent(const QString &event)
{
    appendEvent(event);
}

void Iec61850ServerDialog::onServerError(const QString &error)
{
    appendEvent("错误：" + error);
    QMessageBox::warning(this, "61850服务端", error);
}

void Iec61850ServerDialog::onRowDoubleClicked(int row, int column)
{
    Q_UNUSED(column);
    if (row < 0 || row >= ui->table_points->rowCount())
        return;
    const QString ref = ui->table_points->item(row, 0)->text();
    if (!m_points.contains(ref))
        return;

    PointRow &pt = m_points[ref];
    pt.quality = ui->chk_bad->isChecked() ? 0x20 : 0;   // 内部约定 bit5=BAD

    if (pt.type == PointType::YX) {
        const bool oldOn = pt.yxOn;
        pt.yxOn = !oldOn;
        m_server.onDataChanged(QString(), ref, pt.yxOn, pt.quality);
        appendEvent(QString("遥信变位 %1 %2→%3（已触发报告）")
                        .arg(ref).arg(oldOn ? "合" : "分").arg(pt.yxOn ? "合" : "分"));
    } else if (pt.type == PointType::YC) {
        bool ok = false;
        const double v = QInputDialog::getDouble(this, "修改遥测值",
            QString("%1\n遥测值：").arg(ref), pt.ycValue,
            -1000000.0, 1000000.0, 3, &ok);
        if (!ok)
            return;
        pt.ycValue = v;
        m_server.onDataChanged(QString(), ref, pt.ycValue, pt.quality);
        appendEvent(QString("遥测修改值 %1 → %2（已触发报告）")
                        .arg(ref).arg(pt.ycValue, 0, 'f', 3));
    } else {
        appendEvent(QString("控制点 %1 由主站操作，模拟端只读。").arg(ref));
        return;
    }
    refreshTable();
}

void Iec61850ServerDialog::updateStatus()
{
    if (ui->lbl_client)
        ui->lbl_client->setText(QString("客户端：%1").arg(m_server.clientCount()));
    if (ui->lbl_report)
        ui->lbl_report->setText(QString("报告：%1").arg(m_server.reportCount()));
    if (ui->lbl_online) {
        const qint64 secs = m_startTime.isValid()
            ? m_startTime.secsTo(QDateTime::currentDateTime()) : 0;
        ui->lbl_online->setText(
            QString("在线：%1:%2:%3")
                .arg(static_cast<int>(secs / 3600), 2, 10, QLatin1Char('0'))
                .arg(static_cast<int>((secs % 3600) / 60), 2, 10, QLatin1Char('0'))
                .arg(static_cast<int>(secs % 60), 2, 10, QLatin1Char('0')));
    }
}

void Iec61850ServerDialog::appendEvent(const QString &event)
{
    if (!ui->lw_events)
        return;
    const QString ts = QDateTime::currentDateTime().toString("HH:mm:ss");
    ui->lw_events->addItem(QString("[%1] %2").arg(ts, event));
    if (ui->lw_events->count() > 1000) {
        ui->lw_events->blockSignals(true);
        while (ui->lw_events->count() > 900)
            delete ui->lw_events->takeItem(0);
        ui->lw_events->blockSignals(false);
    }
    ui->lw_events->scrollToBottom();
}

void Iec61850ServerDialog::buildPointTable()
{
    m_points.clear();
    const QMap<QString, QString> descs = m_server.doDescs();
    int added = 0;
    for (auto it = descs.constBegin(); it != descs.constEnd(); ++it) {
        const QString ref = it.key();
        // 引用格式 <LD>/<LN>$<FC>$<DO>：FC 段推导点类型
        const int type = pointTypeFromFc(ref.section('$', 1));
        if (type < PointType::YX || type > PointType::YT)
            continue;
        P6Data *d = m_server.findP6Data(ref);
        if (d == nullptr)
            continue;
        PointRow r;
        r.ref = ref;
        r.desc = it.value();
        r.type = type;
        // 初始值取 P6 模型实际值（SCD 加载后的初值），保证显示与服务端一致
        const QVariant v = d->GetValue();
        if (type == PointType::YX)
            r.yxOn = v.toBool();
        else if (type == PointType::YC)
            r.ycValue = v.toDouble();
        m_points.insert(ref, r);
        ++added;
    }
    refreshTable();
    appendEvent(QString("SCD 点表加载完成：%1 点（ST/MX/CO/SP）").arg(added));
}

void Iec61850ServerDialog::refreshTable()
{
    ui->table_points->setRowCount(0);
    int r = 0;
    for (auto it = m_points.constBegin(); it != m_points.constEnd(); ++it) {
        const PointRow &pt = it.value();
        ui->table_points->insertRow(r);
        ui->table_points->setItem(r, 0, new QTableWidgetItem(pt.ref));
        ui->table_points->setItem(r, 1, new QTableWidgetItem(pt.desc));
        ui->table_points->setItem(r, 2, new QTableWidgetItem(pointTypeName(pt.type)));
        ui->table_points->setItem(r, 3, new QTableWidgetItem(valueText(pt)));
        ui->table_points->setItem(r, 4, new QTableWidgetItem(
            pt.quality & 0x20 ? QStringLiteral("BAD") : QStringLiteral("GOOD")));
        ++r;
    }
}

QString Iec61850ServerDialog::valueText(const PointRow &pt) const
{
    return pt.type == PointType::YX
        ? (pt.yxOn ? QStringLiteral("合") : QStringLiteral("分"))
        : QString::number(pt.ycValue, 'f', 3);
}
