#include "ui/widgets/framepreviewbuffer.h"
#include "simulation/core/simucommunicationeventpolicy.h"

#include <QListWidget>
#include <QEvent>
#include <QSaveFile>
#include <QSignalBlocker>
#include <QTextStream>
#include <memory>

namespace {
constexpr int kFrameFunctionRole = Qt::UserRole;
}

FramePreviewBuffer::FramePreviewBuffer(QListWidget *view, QObject *parent)
    : QObject(parent), m_view(view)
{
    m_timer.setSingleShot(true);
    m_timer.setInterval(RefreshIntervalMs);
    connect(&m_timer, &QTimer::timeout, this, &FramePreviewBuffer::flush);
    if (m_view)
        m_view->installEventFilter(this);
}

void FramePreviewBuffer::enqueue(const QByteArray &raw, bool sent, int originalBytes,
                                 const QDateTime &observedAt, const QString &function)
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
                       qMax(originalBytes, raw.size()), sent, function.trimmed()});
    if (m_view->isVisible() && !m_timer.isActive())
        m_timer.start();
}

bool FramePreviewBuffer::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_view && event->type() == QEvent::Show
        && !m_pending.isEmpty() && !m_timer.isActive()) {
        m_timer.start();
    }
    return QObject::eventFilter(watched, event);
}

void FramePreviewBuffer::discardPending()
{
    m_timer.stop();
    m_pending.clear();
    m_omitted = 0;
}

void FramePreviewBuffer::setFunctionFilter(const QString &function)
{
    m_functionFilter = function.trimmed();
    if (!m_view)
        return;
    QListWidgetItem *lastVisible = nullptr;
    for (int row = 0; row < m_view->count(); ++row) {
        QListWidgetItem *item = m_view->item(row);
        const QString itemFunction = item->data(kFrameFunctionRole).toString();
        const bool visible = m_functionFilter.isEmpty() || itemFunction == m_functionFilter;
        item->setHidden(!visible);
        if (!visible)
            item->setSelected(false);
        else
            lastVisible = item;
    }
    if (lastVisible)
        m_view->scrollToItem(lastVisible);
}

int FramePreviewBuffer::visibleFrameCount() const
{
    if (!m_view)
        return 0;
    int count = 0;
    for (int row = 0; row < m_view->count(); ++row) {
        const QListWidgetItem *item = m_view->item(row);
        if (!item->isHidden() && item->data(kFrameFunctionRole).isValid())
            ++count;
    }
    return count;
}

bool FramePreviewBuffer::exportCurrentFrames(const QString &path, QString *errorMessage) const
{
    if (errorMessage)
        errorMessage->clear();
    if (!m_view || path.trimmed().isEmpty()) {
        if (errorMessage)
            *errorMessage = QStringLiteral("导出路径为空或报文列表已销毁");
        return false;
    }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        if (errorMessage)
            *errorMessage = file.errorString();
        return false;
    }
    QTextStream stream(&file);
    stream.setCodec("UTF-8");
    for (int row = 0; row < m_view->count(); ++row) {
        const QListWidgetItem *item = m_view->item(row);
        if (!item->isHidden() && item->data(kFrameFunctionRole).isValid())
            stream << item->text() << '\n';
    }
    stream.flush();
    if (stream.status() != QTextStream::Ok || !file.commit()) {
        if (errorMessage)
            *errorMessage = file.errorString().isEmpty()
                ? QStringLiteral("写入报文文件失败") : file.errorString();
        return false;
    }
    return true;
}

void FramePreviewBuffer::flush()
{
    if (!m_view) {
        discardPending();
        return;
    }
    // 页面不可见时只保留有界的最新帧，显示后再分批渲染。
    if (!m_view->isVisible())
        return;
    const int frameCount = qMin(FramesPerBatch, m_pending.size());
    const quint64 omitted = m_omitted;
    m_omitted = 0;
    {
        const QSignalBlocker blocker(m_view.data());
        const bool updatesEnabled = m_view->updatesEnabled();
        m_view->setUpdatesEnabled(false);
        if (omitted > 0) {
            auto warning = std::make_unique<QListWidgetItem>(
                QStringLiteral("[预览限流] 省略 %1 帧，完整报文见通信日志").arg(omitted));
            // 限流提示不属于协议功能分类；分类筛选时隐藏，仅“全部报文”显示。
            QListWidgetItem *warningItem = warning.release();
            m_view->addItem(warningItem);
            warningItem->setHidden(!m_functionFilter.isEmpty());
        }
        for (int i = 0; i < frameCount; ++i) {
            const Frame frame = m_pending.dequeue();
            const QString function = frame.function.isEmpty()
                ? QStringLiteral("MMS通信") : frame.function;
            QString text = QStringLiteral("%1：[%2] %3  %4")
                .arg(function,
                     frame.receivedAt.toString(QStringLiteral("HH:mm:ss.zzz")),
                     frame.sent ? QStringLiteral("TX") : QStringLiteral("RX"),
                     QString::fromLatin1(frame.preview.toHex(' ').toUpper()));
            if (frame.originalBytes > MaxPreviewBytes) {
                text += QStringLiteral(" …（共 %1 字节，完整报文见通信日志）")
                            .arg(frame.originalBytes);
            }
            auto item = std::make_unique<QListWidgetItem>(text);
            item->setData(kFrameFunctionRole, function);
            item->setForeground(frame.sent ? QColor(0, 90, 180) : QColor(0, 130, 70));
            QListWidgetItem *frameItem = item.release();
            m_view->addItem(frameItem);
            frameItem->setHidden(!m_functionFilter.isEmpty() && function != m_functionFilter);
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
