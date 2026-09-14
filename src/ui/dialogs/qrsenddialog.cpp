#include "qrsenddialog.h"
#include "ui_qrsenddialog.h"
#include <powercomm/qrtransfer/QrTransferSender.h>
#include <QtConcurrent>
#include <QPixmap>

using namespace powercomm::qrtransfer;

namespace {
SenderOptions phoneSenderOptions(qint64 dataBytes)
{
    SenderOptions options;
    // The QR image adds a printable Base64 envelope for phone cameras. Small
    // logs need substantially smaller DATA symbols; keep the larger values
    // for large logs so the protocol's 8 MiB limit remains usable.
    options.chunkBytes = dataBytes <= 1024 * 1024 ? 64
        : dataBytes <= 4 * 1024 * 1024 ? 128 : 256;
    // A camera receiver can start at any point in the loop, but alternating an
    // identical SESSION before every DATA makes phone scanners repeatedly lock
    // onto SESSION and miss the short-lived unique DATA symbols. Two DATA
    // symbols between announcements keeps startup bounded without starving data.
    options.sessionInterval = 2;
    return options;
}
}

QrSendDialog::QrSendDialog(const QByteArray &data, const QString &name, QWidget *parent)
    : QDialog(parent), m_ui(std::make_unique<Ui::QrSendDialog>()),
      m_sender(std::make_shared<QrTransferSender>(phoneSenderOptions(data.size())))
{
    m_ui->setupUi(this);
    m_ui->lbl_file->setText(QStringLiteral("%1 · %2 KiB").arg(name).arg((data.size() + 1023) / 1024));
    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, &QrSendDialog::requestFrame);
    connect(&m_watcher, &QFutureWatcher<QrFrameImage::Result>::finished, this, [this] {
        if (m_closed)
            return;
        const auto result = m_watcher.result();
        if (!result.error.isEmpty()) {
            m_paused = true;
            m_ui->lbl_status->setText(result.error);
            m_ui->btn_pause->setEnabled(false);
            return;
        }
        m_ui->lbl_qr->setPixmap(QPixmap::fromImage(result.image));
        m_currentFrameLabel = result.frameLabel;
        ++m_frames;
        m_ui->lbl_status->setText(QStringLiteral("%1 · 当前 %2 · 已播放 %3 帧；以接收端校验结果为准")
            .arg(m_paused ? QStringLiteral("已暂停") : QStringLiteral("循环播放中"),
                 m_currentFrameLabel).arg(m_frames));
        if (!m_paused)
            m_timer.start(m_ui->spb_interval->value());
    });
    connect(m_ui->btn_pause, &QPushButton::clicked, this, [this] {
        m_paused = !m_paused;
        m_ui->btn_pause->setText(m_paused ? QStringLiteral("继续播放") : QStringLiteral("暂停"));
        if (m_paused) {
            m_timer.stop();
            m_ui->lbl_status->setText(QStringLiteral("已暂停 · 当前 %1；接收端可继续识别当前帧。")
                .arg(m_currentFrameLabel));
        } else if (!m_watcher.isRunning()) {
            requestFrame();
        }
    });
    connect(m_ui->btn_close, &QPushButton::clicked, this, &QDialog::reject);
    // One in-flight task only. Holding each image until the next result avoids queued frame buildup.
    const auto sender = m_sender;
    m_watcher.setFuture(QtConcurrent::run([sender, data, name] {
        if (!sender->openData(data, name, QStringLiteral("LOG")))
            return QrFrameImage::Result{{}, QStringLiteral("无法开始传输，日志包必须不超过 8 MiB。"), {}};
        return QrFrameImage::encode(sender->nextFrame().frame);
    }));
}

QrSendDialog::~QrSendDialog()
{
    m_timer.stop();
    m_watcher.waitForFinished();
}

void QrSendDialog::done(int result)
{
    m_closed = true;
    m_timer.stop();
    QDialog::done(result);
}

void QrSendDialog::requestFrame()
{
    if (m_closed || m_paused || m_watcher.isRunning())
        return;
    const auto sender = m_sender;
    m_watcher.setFuture(QtConcurrent::run([sender] {
        const auto frame = sender->nextFrame();
        if (frame.status != FrameStatus::FrameReady && frame.status != FrameStatus::RoundFinished)
            return QrFrameImage::Result{{}, QStringLiteral("传输已停止，请关闭后重新开始。"), {}};
        return QrFrameImage::encode(frame.frame);
    }));
}
