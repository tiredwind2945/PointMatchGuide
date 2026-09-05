#include "logexportdialog.h"
#include "ui_logexportdialog.h"
#include "qrsenddialog.h"
#include <QtConcurrent>
#include <QFileDialog>
#include <QStandardPaths>
#include <QDateTime>

LogExportDialog::LogExportDialog(const QString &projectDir, QWidget *parent)
    : QDialog(parent), m_ui(std::make_unique<Ui::LogExportDialog>()),
      m_projectRoot(projectDir.isEmpty() ? QString() : projectDir + QStringLiteral("/logs"))
{
    m_ui->setupUi(this);
    m_ui->date_from->setDate(QDate::currentDate());
    m_ui->date_to->setDate(QDate::currentDate());
    connect(m_ui->btn_refresh, &QPushButton::clicked, this, &LogExportDialog::refresh);
    connect(m_ui->date_from, &QDateEdit::dateChanged, this, &LogExportDialog::refresh);
    connect(m_ui->date_to, &QDateEdit::dateChanged, this, &LogExportDialog::refresh);
    connect(m_ui->btn_local, &QPushButton::clicked, this, [this] { build(false); });
    connect(m_ui->btn_qr, &QPushButton::clicked, this, [this] { build(true); });
    connect(m_ui->btn_close, &QPushButton::clicked, this, &QDialog::reject);
    connect(&m_watcher, &QFutureWatcher<LogArchive::Result>::finished, this, [this] {
        if (m_closed)
            return;
        setBusy(false);
        const auto result = m_watcher.result();
        if (!result.error.isEmpty()) {
            m_ui->lbl_status->setText(result.error);
            return;
        }
        if (m_qr) {
            if (result.data.size() > LogArchive::MaxQrBytes) {
                m_ui->lbl_status->setText(QStringLiteral("压缩后超过 8 MiB，请减少文件后扫码，或保存到本地。"));
                return;
            }
            m_ui->lbl_status->setText(QStringLiteral("日志包已准备好；传输完成以接收端校验结果为准。"));
            QrSendDialog dialog(result.data, QStringLiteral("pointmatchguide-logs.zip"), this);
            dialog.exec();
        } else {
            m_ui->lbl_status->setText(QStringLiteral("日志包已保存：%1").arg(m_savePath));
        }
    });
    refresh();
}

LogExportDialog::~LogExportDialog()
{
    // Work owns only value snapshots; no callback can access a destroyed dialog.
    m_watcher.waitForFinished();
}

void LogExportDialog::done(int result)
{
    m_closed = true;
    QDialog::done(result);
}

void LogExportDialog::refresh()
{
    m_ui->lsw_files->clear();
    m_files = LogArchive::listFiles(
        QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + QStringLiteral("/logs"),
        m_projectRoot, m_ui->date_from->date(), m_ui->date_to->date());
    for (const auto &file : m_files) {
        auto *item = new QListWidgetItem(QStringLiteral("%1   (%2 KiB)")
            .arg(file.archivePath).arg((file.bytes + 1023) / 1024), m_ui->lsw_files);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(file.relativePath.startsWith(QStringLiteral("system/"))
            ? Qt::Checked : Qt::Unchecked);
    }
    m_ui->lbl_status->setText(m_ui->date_from->date() > m_ui->date_to->date()
        ? QStringLiteral("开始日期不能晚于结束日期。")
        : QStringLiteral("找到 %1 个日志文件，默认选择系统日志。global 为软件日志，project 为当前工程日志。")
            .arg(m_files.size()));
}

void LogExportDialog::setBusy(bool busy)
{
    m_ui->grp_selection->setEnabled(!busy);
    m_ui->btn_local->setEnabled(!busy);
    m_ui->btn_qr->setEnabled(!busy);
}

void LogExportDialog::build(bool qr)
{
    QVector<LogArchive::File> selected;
    for (int i = 0; i < m_files.size(); ++i)
        if (m_ui->lsw_files->item(i)->checkState() == Qt::Checked)
            selected.append(m_files[i]);
    if (selected.isEmpty()) {
        m_ui->lbl_status->setText(QStringLiteral("请选择需要导出的日志。"));
        return;
    }
    m_qr = qr;
    m_savePath.clear();
    if (!qr) {
        m_savePath = QFileDialog::getSaveFileName(this, QStringLiteral("保存日志包"),
            QStringLiteral("pointmatchguide-logs-%1.zip")
                .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"))),
            QStringLiteral("ZIP 日志包 (*.zip)"));
        if (m_savePath.isEmpty())
            return;
    }
    setBusy(true);
    m_ui->lbl_status->setText(QStringLiteral("正在打包日志…"));
    const auto path = m_savePath;
    m_watcher.setFuture(QtConcurrent::run([selected, path] {
        auto result = LogArchive::create(selected);
        if (result.error.isEmpty() && !path.isEmpty())
            LogArchive::save(result.data, path, &result.error);
        return result;
    }));
}
