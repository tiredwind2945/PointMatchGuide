#include "filetransferdialog.h"
#include "ui_filetransferdialog.h"
#include "tools/filetransfer/core/fileformatutil.h"

#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QMenu>
#include <QMessageBox>
#include <QStandardPaths>
#include <QTextDocument>
#include <QTime>
#include <QUrl>

using namespace FileTransfer;

FileTransferDialog::FileTransferDialog(QWidget *parent)
    : QDialog(parent)
    , ui(std::make_unique<Ui::FileTransferDialog>())
{
    ui->setupUi(this);
    setWindowTitle(QStringLiteral("文件传输工具 - IEC 104 / IEC 61850"));

    m_controller = new FileTransferController(this);

    // 默认本地保存路径
    ui->le_localpath->setText(
        QDir::toNativeSeparators(
            QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)
            + QStringLiteral("/文件传输")));

    setupConnections();

    // 防止长期抓取协议报文导致富文本控件无界占用内存。
    ui->txb_proto_log->document()->setMaximumBlockCount(2000);
    ui->txb_error_log->document()->setMaximumBlockCount(1000);
    ui->txb_raw_log->document()->setMaximumBlockCount(1000);
}

FileTransferDialog::~FileTransferDialog()
{
    // ui 成员析构前先阻止工作线程回调，避免关闭窗口时访问已释放控件。
    disconnect(m_controller, nullptr, this, nullptr);
    m_controller->shutdown();
}

// ====================================================================
// 信号槽连接
// ====================================================================

void FileTransferDialog::setupConnections()
{
    // UI → 逻辑
    connect(ui->cmb_protocol, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &FileTransferDialog::onProtocolChanged);
    connect(ui->btn_connect, &QPushButton::clicked,
            this, &FileTransferDialog::onConnectClicked);
    connect(ui->btn_disconnect, &QPushButton::clicked,
            this, &FileTransferDialog::onDisconnectClicked);
    connect(ui->btn_browse, &QPushButton::clicked,
            this, &FileTransferDialog::onBrowseLocalPath);
    connect(ui->btn_opendir, &QPushButton::clicked,
            this, &FileTransferDialog::onOpenLocalDir);
    connect(ui->btn_advanced, &QPushButton::clicked,
            this, &FileTransferDialog::onToggleAdvanced);
    connect(ui->btn_refresh, &QPushButton::clicked,
            this, &FileTransferDialog::onRefreshDir);
    connect(ui->btn_download, &QPushButton::clicked,
            this, &FileTransferDialog::onDownloadClicked);
    connect(ui->btn_stop, &QPushButton::clicked,
            this, &FileTransferDialog::onStopClicked);
    connect(ui->btn_clearlog, &QPushButton::clicked,
            this, &FileTransferDialog::onClearLog);

    // 远端路径回车导航
    connect(ui->le_remotepath, &QLineEdit::returnPressed,
            this, &FileTransferDialog::onGoToPath);

    // 远端文件树
    connect(ui->tree_remote, &QTreeWidget::itemDoubleClicked,
            this, &FileTransferDialog::onTreeItemDoubleClicked);
    connect(ui->tree_remote, &QTreeWidget::itemExpanded,
            this, &FileTransferDialog::onTreeItemExpanded);
    ui->tree_remote->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(ui->tree_remote, &QTreeWidget::customContextMenuRequested,
            this, &FileTransferDialog::onTreeContextMenu);

    // 控制器 → UI
    connect(m_controller, &FileTransferController::stateChanged,
            this, &FileTransferDialog::onControllerStateChanged);
    connect(m_controller, &FileTransferController::fileListReceived,
            this, &FileTransferDialog::onFileListReceived);
    connect(m_controller, &FileTransferController::transferProgress,
            this, &FileTransferDialog::onTransferProgress);
    connect(m_controller, &FileTransferController::transferFinished,
            this, &FileTransferDialog::onTransferFinished);
    connect(m_controller, &FileTransferController::protocolLog,
            this, &FileTransferDialog::onProtocolLog);
    connect(m_controller, &FileTransferController::rawFrame,
            this, &FileTransferDialog::onRawFrame);
    connect(m_controller, &FileTransferController::recordAdded,
            this, &FileTransferDialog::onRecordAdded);
    connect(m_controller, &FileTransferController::buttonStateChanged,
            this, &FileTransferDialog::onButtonStateChanged);
    connect(m_controller, &FileTransferController::errorOccurred,
            this, [this](const QString &error) {
        appendProtocolLog(QStringLiteral("ERROR"), error);
    });
    connect(m_controller, &FileTransferController::statusMessage,
            this, [this](const QString &msg) {
        ui->lbl_statusbar->setText(msg);
    });

    // 文件选中时更新信息面板
    connect(ui->tree_remote, &QTreeWidget::currentItemChanged,
            this, [this](QTreeWidgetItem *current, QTreeWidgetItem *) {
        if (!current) return;
        const bool isDir = current->data(0, Qt::UserRole + 1).toBool();
        const QString path = current->data(0, Qt::UserRole).toString();
        const QString name = current->text(0);
        const qint64 size = current->data(2, Qt::UserRole).toLongLong();
        m_selectedRemotePath = path;
        m_selectedFileName = name;
        m_selectedIsDir = isDir;
        m_selectedSize = size;
        const QDateTime modifyTime = current->data(3, Qt::UserRole).toDateTime();
        showFileSelectionInfo(name, path, isDir, size, modifyTime);
    });
}

// ====================================================================
// 协议切换
// ====================================================================

void FileTransferDialog::onProtocolChanged(int index)
{
    const auto protocol = (index == 0) ? Protocol::Iec61850 : Protocol::Iec104;
    ui->spb_port->setValue(protocol == Protocol::Iec61850 ? 102 : 2404);
    ui->lbl_fi_proto->setText(protocol == Protocol::Iec61850
        ? QStringLiteral("IEC 61850") : QStringLiteral("IEC 104"));
}

// ====================================================================
// 连接
// ====================================================================

void FileTransferDialog::onConnectClicked()
{
    const QString host = ui->le_ip->text().trimmed();
    if (host.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("提示"), QStringLiteral("请输入 IP 地址"));
        return;
    }

    // 确保本地保存目录存在
    const QString localPath = ui->le_localpath->text();
    QDir().mkpath(localPath);

    ConnectionParam param;
    param.host = host;
    param.port = static_cast<quint16>(ui->spb_port->value());
    param.protocol = (ui->cmb_protocol->currentIndex() == 0)
        ? Protocol::Iec61850 : Protocol::Iec104;
    param.ca = static_cast<quint16>(ui->spb_ca->value());
    param.timeoutMs = ui->spb_timeout->value();
    param.retryCount = ui->spb_retry->value();
    param.blockSize = ui->spb_blocksize->value();

    m_controller->connectToHost(param);
}

void FileTransferDialog::onDisconnectClicked()
{
    m_controller->disconnectFromHost();
}

// ====================================================================
// 本地路径
// ====================================================================

void FileTransferDialog::onBrowseLocalPath()
{
    const QString dir = QFileDialog::getExistingDirectory(
        this, QStringLiteral("选择保存目录"), ui->le_localpath->text());
    if (!dir.isEmpty())
        ui->le_localpath->setText(QDir::toNativeSeparators(dir));
}

void FileTransferDialog::onOpenLocalDir()
{
    QDesktopServices::openUrl(QUrl::fromLocalFile(ui->le_localpath->text()));
}

void FileTransferDialog::onToggleAdvanced()
{
    ui->frame_advanced->setVisible(ui->btn_advanced->isChecked());
}

// ====================================================================
// 文件浏览
// ====================================================================

void FileTransferDialog::onRefreshDir()
{
    m_controller->listFiles(m_currentRemotePath);
}

void FileTransferDialog::onGoToPath()
{
    const QString path = ui->le_remotepath->text().trimmed();
    if (!path.isEmpty())
        m_controller->listFiles(path);
}

void FileTransferDialog::onTreeItemExpanded(QTreeWidgetItem *item)
{
    Q_UNUSED(item);
    // V1: 目录扩展时自动获取子目录内容
    // V2 可实现懒加载占位子节点
}

void FileTransferDialog::onTreeItemDoubleClicked(QTreeWidgetItem *item, int column)
{
    Q_UNUSED(column);
    if (!item) return;

    const bool isDir = item->data(0, Qt::UserRole + 1).toBool();
    const QString path = item->data(0, Qt::UserRole).toString();

    if (isDir) {
        m_currentRemotePath = path;
        ui->le_remotepath->setText(path);
        m_controller->listFiles(path);
    } else {
        // 双击文件：触发下载
        onDownloadClicked();
    }
}

void FileTransferDialog::onTreeContextMenu(const QPoint &pos)
{
    QTreeWidgetItem *item = ui->tree_remote->itemAt(pos);
    if (!item) return;

    const bool isDir = item->data(0, Qt::UserRole + 1).toBool();
    const QString path = item->data(0, Qt::UserRole).toString();

    QMenu menu(this);
    if (isDir) {
        menu.addAction(QStringLiteral("进入目录"), this, [this, path]() {
            m_currentRemotePath = path;
            ui->le_remotepath->setText(path);
            m_controller->listFiles(path);
        });
        menu.addAction(QStringLiteral("刷新"), this, &FileTransferDialog::onRefreshDir);
    } else {
        menu.addAction(QStringLiteral("下载"), this, &FileTransferDialog::onDownloadClicked);
        menu.addAction(QStringLiteral("查看属性"), this, [this, item]() {
            ui->tree_remote->setCurrentItem(item);
        });
    }
    menu.exec(ui->tree_remote->viewport()->mapToGlobal(pos));
}

// ====================================================================
// 文件操作
// ====================================================================

void FileTransferDialog::onDownloadClicked()
{
    if (m_selectedIsDir || m_selectedRemotePath.isEmpty())
        return;

    const QString localPath = ui->le_localpath->text()
        + QDir::separator() + m_selectedFileName;

    if (QFileInfo::exists(localPath)) {
        const auto answer = QMessageBox::question(
            this, QStringLiteral("确认覆盖"),
            QStringLiteral("文件已存在，是否覆盖？\n%1").arg(localPath));
        if (answer != QMessageBox::Yes)
            return;
    }

    m_controller->downloadFile(m_selectedRemotePath, localPath);
}

void FileTransferDialog::onStopClicked()
{
    m_controller->cancelOperation();
}

// ====================================================================
// 控制器信号处理
// ====================================================================

void FileTransferDialog::onControllerStateChanged(State state)
{
    setConnectionStatus(stateText(state),
        (state == State::Connected || state == State::Idle) ? QStringLiteral("#4CAF50") :
        (state == State::Error) ? QStringLiteral("#F44336") : QStringLiteral("#FF9800"));

    ui->lbl_fi_status->setText(stateText(state));

    if (state == State::Downloading || state == State::Uploading) {
        ui->lbl_task->setText(QStringLiteral("当前任务：%1").arg(m_selectedFileName));
    } else if (state == State::Connected) {
        ui->lbl_task->setText(QStringLiteral("当前任务：无"));
        clearTransferProgress();
    }
}

void FileTransferDialog::onFileListReceived(const QString &path,
                                            const QList<RemoteFileInfo> &files)
{
    m_currentRemotePath = path;
    ui->le_remotepath->setText(path);
    updateFileTree(path, files);
}

void FileTransferDialog::onTransferProgress(qint64 current, qint64 total)
{
    showTransferProgress(m_selectedFileName, current, total);
}

void FileTransferDialog::onTransferFinished(bool success, const QString &message)
{
    if (!success && !message.isEmpty()) {
        ui->txb_error_log->append(QStringLiteral("[%1] %2")
            .arg(QTime::currentTime().toString(QStringLiteral("HH:mm:ss")))
            .arg(message));
    }
}

void FileTransferDialog::onProtocolLog(const QString &direction, const QString &message)
{
    appendProtocolLog(direction, message);
}

void FileTransferDialog::onRawFrame(bool isTx, const QByteArray &data)
{
    constexpr int MAX_VISIBLE_FRAME_BYTES = 1024;
    appendRawLog(isTx, data.left(MAX_VISIBLE_FRAME_BYTES));
    if (data.size() > MAX_VISIBLE_FRAME_BYTES)
        ui->txb_raw_log->append(QStringLiteral("……本帧其余 %1 字节已省略")
            .arg(data.size() - MAX_VISIBLE_FRAME_BYTES));
}

void FileTransferDialog::onRecordAdded(const TransferRecord &record)
{
    addTransferRecord(record);
    ui->lbl_counts->setText(QStringLiteral("总计：%1 | 成功：%2 | 失败：%3")
        .arg(m_controller->totalCount())
        .arg(m_controller->successCount())
        .arg(m_controller->failCount()));
}

void FileTransferDialog::onButtonStateChanged()
{
    updateButtonStates(m_controller->currentButtonFlags());
}

// ====================================================================
// 日志操作
// ====================================================================

void FileTransferDialog::onClearLog()
{
    ui->txb_proto_log->clear();
    ui->txb_error_log->clear();
    ui->txb_raw_log->clear();
    ui->tbw_records->setRowCount(0);
}

// ====================================================================
// UI 更新辅助
// ====================================================================

void FileTransferDialog::updateButtonStates(const ButtonFlags &flags)
{
    ui->btn_connect->setEnabled(flags.canConnect);
    ui->btn_disconnect->setEnabled(flags.canDisconnect);
    ui->btn_refresh->setEnabled(flags.canRefresh);
    ui->btn_download->setEnabled(flags.canDownload);
    ui->btn_upload->setEnabled(flags.canUpload);
    ui->btn_stop->setEnabled(flags.canStop);
}

void FileTransferDialog::updateFileTree(const QString &path,
                                         const QList<RemoteFileInfo> &files)
{
    ui->tree_remote->clear();
    m_selectedRemotePath.clear();
    m_selectedFileName.clear();
    m_selectedIsDir = false;
    m_selectedSize = 0;
    m_rootItem = new QTreeWidgetItem(ui->tree_remote);
    m_rootItem->setText(0, path);
    m_rootItem->setData(0, Qt::UserRole, path);
    m_rootItem->setData(0, Qt::UserRole + 1, true);
    m_rootItem->setExpanded(true);

    // 先排目录后文件
    QList<RemoteFileInfo> dirs, fileItems;
    for (const auto &f : files) {
        if (f.isDirectory)
            dirs.append(f);
        else
            fileItems.append(f);
    }

    for (const auto &f : dirs) {
        auto *item = new QTreeWidgetItem(m_rootItem);
        item->setText(0, f.name);
        item->setText(1, QStringLiteral("文件夹"));
        item->setText(2, QStringLiteral("—"));
        item->setText(3, f.modifyTime.isValid()
            ? f.modifyTime.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"))
            : QStringLiteral("—"));
        item->setData(0, Qt::UserRole, f.fullPath);
        item->setData(0, Qt::UserRole + 1, true);
        item->setData(3, Qt::UserRole, f.modifyTime);
    }

    for (const auto &f : fileItems) {
        auto *item = new QTreeWidgetItem(m_rootItem);
        item->setText(0, f.name);
        item->setText(1, QStringLiteral("文件"));
        item->setText(2, formatFileSize(f.size));
        item->setText(3, f.modifyTime.isValid()
            ? f.modifyTime.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"))
            : QStringLiteral("—"));
        item->setData(0, Qt::UserRole, f.fullPath);
        item->setData(0, Qt::UserRole + 1, false);
        item->setData(2, Qt::UserRole, f.size);
        item->setData(3, Qt::UserRole, f.modifyTime);
    }
}

void FileTransferDialog::showFileSelectionInfo(const QString &name, const QString &path,
                                                bool isDir, qint64 size, const QDateTime &time)
{
    ui->lbl_fi_name->setText(name.isEmpty() ? QStringLiteral("—") : name);
    ui->lbl_fi_path->setText(path.isEmpty() ? QStringLiteral("—") : path);
    ui->lbl_fi_type->setText(isDir ? QStringLiteral("文件夹") : QStringLiteral("文件"));
    ui->lbl_fi_size->setText(isDir ? QStringLiteral("—") : formatFileSize(size));
    ui->lbl_fi_time->setText(time.isValid()
        ? time.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")) : QStringLiteral("—"));
}

void FileTransferDialog::appendProtocolLog(const QString &direction, const QString &text)
{
    const QString time = QTime::currentTime().toString(QStringLiteral("HH:mm:ss.zzz"));
    const QString color = (direction == QStringLiteral("TX")) ? QStringLiteral("#2196F3")
        : (direction == QStringLiteral("RX")) ? QStringLiteral("#4CAF50")
        : (direction == QStringLiteral("ERROR")) ? QStringLiteral("#F44336")
        : QStringLiteral("#666666");
    ui->txb_proto_log->append(
        QStringLiteral("<span style='color:%1'>[%2] [%3] %4</span>")
            .arg(color, time, direction, text.toHtmlEscaped()));
}

void FileTransferDialog::appendRawLog(bool isTx, const QByteArray &data)
{
    const QString time = QTime::currentTime().toString(QStringLiteral("HH:mm:ss"));
    const QString dir = isTx ? QStringLiteral("TX") : QStringLiteral("RX");
    const QString hex = data.toHex(' ').toUpper();
    ui->txb_raw_log->append(QStringLiteral("[%1] %2: %3").arg(time, dir, hex));
}

void FileTransferDialog::addTransferRecord(const TransferRecord &record)
{
    constexpr int MAX_VISIBLE_RECORDS = 500;
    while (ui->tbw_records->rowCount() >= MAX_VISIBLE_RECORDS)
        ui->tbw_records->removeRow(0);
    const int row = ui->tbw_records->rowCount();
    ui->tbw_records->insertRow(row);
    ui->tbw_records->setItem(row, 0,
        new QTableWidgetItem(record.startTime.toString(QStringLiteral("HH:mm:ss"))));
    ui->tbw_records->setItem(row, 1,
        new QTableWidgetItem(record.protocol == Protocol::Iec104
            ? QStringLiteral("104") : QStringLiteral("61850")));
    ui->tbw_records->setItem(row, 2,
        new QTableWidgetItem(record.direction == Direction::Download
            ? QStringLiteral("下载") : QStringLiteral("上传")));
    ui->tbw_records->setItem(row, 3, new QTableWidgetItem(record.fileName));
    ui->tbw_records->setItem(row, 4, new QTableWidgetItem(formatFileSize(record.size)));
    ui->tbw_records->setItem(row, 5,
        new QTableWidgetItem(record.result == TransferResult::Success
            ? QStringLiteral("成功")
            : (record.result == TransferResult::Cancelled
                ? QStringLiteral("取消") : QStringLiteral("失败"))));
    ui->tbw_records->setItem(row, 6,
        new QTableWidgetItem(formatDuration(record.durationMs)));
}

void FileTransferDialog::setConnectionStatus(const QString &text, const QString &color)
{
    ui->lbl_connstatus->setText(text);
    ui->lbl_connstatus_dot->setStyleSheet(
        QStringLiteral("background-color: %1; border-radius: 6px;").arg(color));
}

void FileTransferDialog::showTransferProgress(const QString &fileName,
                                               qint64 current, qint64 total)
{
    ui->lbl_transfer_file->setText(QStringLiteral("正在下载：%1").arg(fileName));
    const int pct = (total > 0) ? static_cast<int>(current * 100 / total) : 0;
    ui->prb_transfer->setValue(qBound(0, pct, 100));
    ui->prb_transfer->setTextVisible(true);

    ui->lbl_transfer_detail->setText(QStringLiteral("已传：%1 / %2")
        .arg(formatFileSize(current).split(QLatin1Char('(')).first().trimmed(),
             formatFileSize(total).split(QLatin1Char('(')).first().trimmed()));

    // 速度计算
    const qint64 elapsed = m_speedTimer.elapsed();
    if (elapsed > 500) {
        m_currentSpeed = (current - m_lastSpeedBytes) * 1000.0 / elapsed;
        m_lastSpeedBytes = current;
        m_speedTimer.restart();
    }
    if (!m_speedTimer.isValid())
        m_speedTimer.start();

    ui->lbl_speed->setText(QStringLiteral("速度：%1").arg(formatSpeed(m_currentSpeed)));

    if (m_currentSpeed > 0 && total > current) {
        const qint64 remaining = static_cast<qint64>((total - current) / m_currentSpeed * 1000);
        ui->lbl_eta->setText(QStringLiteral("已耗时：%1 | 预计剩余：%2")
            .arg(formatDuration(m_speedTimer.elapsed()),
                 formatDuration(remaining)));
    } else {
        ui->lbl_eta->setText(QStringLiteral("已耗时：%1")
            .arg(formatDuration(m_speedTimer.elapsed())));
    }
}

void FileTransferDialog::clearTransferProgress()
{
    ui->lbl_transfer_file->clear();
    ui->prb_transfer->setValue(0);
    ui->prb_transfer->setTextVisible(false);
    ui->lbl_transfer_detail->clear();
    ui->lbl_speed->clear();
    ui->lbl_eta->clear();
    m_speedTimer.invalidate();
    m_lastSpeedBytes = 0;
    m_currentSpeed = 0.0;
}
