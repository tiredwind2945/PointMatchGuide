#pragma once

#include <QDateTime>
#include <QObject>
#include <QPointer>
#include <QQueue>
#include <QString>
#include <QTimer>

class QListWidget;
class QEvent;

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
                 const QDateTime &observedAt = {}, const QString &function = {});
    void discardPending();
    int pendingFrameCount() const { return m_pending.size(); }
    /// 空字符串显示全部；其他值仅显示功能分类完全相同的报文，并作用于后续新报文。
    void setFunctionFilter(const QString &function);
    QString functionFilter() const { return m_functionFilter; }
    int visibleFrameCount() const;
    /// 将列表当前可见报文按显示顺序导出为 UTF-8 文本。
    bool exportCurrentFrames(const QString &path, QString *errorMessage = nullptr) const;

signals:
    /// 一批显示完成，omitted 是本批之前因预览队列满而省略的帧数。
    void batchDisplayed(int frameCount, quint64 omitted);

private:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void flush();
    struct Frame {
        QByteArray preview;
        QDateTime receivedAt;
        int originalBytes = 0;
        bool sent = false;
        QString function;
    };
    QPointer<QListWidget> m_view;
    QQueue<Frame> m_pending;
    QTimer m_timer;
    quint64 m_omitted = 0;
    QString m_functionFilter;
};
