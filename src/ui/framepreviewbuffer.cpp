#include "framepreviewbuffer.h"
#include "core/simucommunicationeventpolicy.h"

#include <QListWidget>
#include <QSignalBlocker>
#include <memory>

FramePreviewBuffer::FramePreviewBuffer(QListWidget *view, QObject *parent)
    : QObject(parent), m_view(view)
{
    m_timer.setSingleShot(true);
    m_timer.setInterval(RefreshIntervalMs);
    connect(&m_timer, &QTimer::timeout, this, &FramePreviewBuffer::flush);
}

void FramePreviewBuffer::enqueue(const QByteArray &raw, bool sent, int originalBytes,
                                 const QDateTime &observedAt)
{
    if (!m_view || raw.isEmpty())
        return;
    if (m_pending.size() == MaxPendingFrames) {
        m_pending.dequeue();
        ++m_omitted;
    }
    // 入队时截取预览，避免尚未渲染的大报文长期占用内存；十六进制转换留到批次刷新。
    m_pending.enqueue({raw.left(MaxPreviewBytes),
                       observedAt.isValid() ? observedAt : QDateTime::currentDateTime(),
                       qMax(originalBytes, raw.size()), sent});
    if (!m_timer.isActive())
        m_timer.start();
}

void FramePreviewBuffer::discardPending()
{
    m_timer.stop();
    m_pending.clear();
    m_omitted = 0;
}

void FramePreviewBuffer::flush()
{
    if (!m_view) {
        discardPending();
        return;
    }
    const int frameCount = qMin(FramesPerBatch, m_pending.size());
    const quint64 omitted = m_omitted;
    m_omitted = 0;
    {
        const QSignalBlocker blocker(m_view.data());
        const bool updatesEnabled = m_view->updatesEnabled();
        m_view->setUpdatesEnabled(false);
        if (omitted > 0) {
            m_view->addItem(QStringLiteral("[预览限流] 省略 %1 帧，完整报文见通信日志")
                                .arg(omitted));
        }
        for (int i = 0; i < frameCount; ++i) {
            const Frame frame = m_pending.dequeue();
            QString text = QStringLiteral("[%1] %2  %3")
                .arg(frame.receivedAt.toString(QStringLiteral("HH:mm:ss.zzz")),
                     frame.sent ? QStringLiteral("TX") : QStringLiteral("RX"),
                     QString::fromLatin1(frame.preview.toHex(' ').toUpper()));
            if (frame.originalBytes > MaxPreviewBytes) {
                text += QStringLiteral(" …（共 %1 字节，完整报文见通信日志）")
                            .arg(frame.originalBytes);
            }
            auto item = std::make_unique<QListWidgetItem>(text);
            item->setForeground(frame.sent ? QColor(0, 90, 180) : QColor(0, 130, 70));
            m_view->addItem(item.release());
        }
        while (SimuCommunicationEventPolicy::rawFrameRowsToDiscard(m_view->count()) > 0) {
            std::unique_ptr<QListWidgetItem> removed(m_view->takeItem(0));
        }
        // 每批只做一次布局/滚动；保留调用方原来的更新开关。
        m_view->scrollToBottom();
        m_view->setUpdatesEnabled(updatesEnabled);
    }
    if (!m_pending.isEmpty())
        m_timer.start();
    emit batchDisplayed(frameCount, omitted);
}
