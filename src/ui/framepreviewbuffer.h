#pragma once

#include <QDateTime>
#include <QObject>
#include <QPointer>
#include <QQueue>
#include <QTimer>

class QListWidget;

/// 原始帧仅作有界的界面预览；协议收发和完整通信日志不经过此队列。
/// 所有方法在界面线程调用，接入突发只入队，不逐帧布局和滚动。
class FramePreviewBuffer final : public QObject
{
    Q_OBJECT
public:
    static constexpr int MaxPendingFrames = 500;
    static constexpr int MaxPreviewBytes = 512;
    static constexpr int FramesPerBatch = 64;
    static constexpr int RefreshIntervalMs = 100;

    explicit FramePreviewBuffer(QListWidget *view, QObject *parent = nullptr);
    void enqueue(const QByteArray &raw, bool sent, int originalBytes = 0,
                 const QDateTime &observedAt = {});
    void discardPending();
    int pendingFrameCount() const { return m_pending.size(); }

signals:
    /// 一批显示完成，omitted 是本批之前因预览队列满而省略的帧数。
    void batchDisplayed(int frameCount, quint64 omitted);

private:
    void flush();
    struct Frame {
        QByteArray preview;
        QDateTime receivedAt;
        int originalBytes = 0;
        bool sent = false;
    };
    QPointer<QListWidget> m_view;
    QQueue<Frame> m_pending;
    QTimer m_timer;
    quint64 m_omitted = 0;
};
