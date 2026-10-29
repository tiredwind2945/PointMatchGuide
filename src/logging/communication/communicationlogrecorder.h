#pragma once

#include "logging/communication/communicationlogrecords.h"

#include <QObject>
#include <QString>

#include <memory>

/// 通信日志连续录制：把控制器已受理的事件和报文逐条追加到磁盘上的滚动文件。
///
/// 与按需导出和现场快照的区别：
/// - 不受界面保留上限、暂停显示、自动跟随和筛选条件影响，长时间运行能持续留下证据；
/// - 编码在调用线程完成，写盘在独立线程执行；队列满时丢弃新行并计数，
///   绝不阻塞协议回调或 GUI 线程；
/// - 文件为 JSON Lines（每行一条记录，含 kind），按大小滚动分卷，写会话摘要。
class CommunicationLogRecorder final : public QObject
{
    Q_OBJECT

public:
    explicit CommunicationLogRecorder(QObject *parent = nullptr);
    ~CommunicationLogRecorder() override;

    /// 在 directory 下新建本次会话子目录并开始录制。
    /// maxPartBytes 为单个分卷的滚动阈值；失败时通过 errorMessage 返回可展示原因。
    bool start(const QString &directory, const QString &protocolName,
               qint64 maxPartBytes, QString *errorMessage);

    /// 停止录制：排空队列、关闭分卷并写会话摘要。可重复调用。
    void stop();

    bool active() const;
    /// 失败状态持续到成功开始下一次录制，停止操作不会清除失败证据。
    bool failedState() const;
    void appendEvent(const CommunicationEventRecord &record);
    void appendFrame(const ProtocolFrameRecord &record);

    QString directory() const { return m_directory; }
    quint64 lineCount() const;
    quint64 droppedCount() const;
    qint64 bytesWritten() const;
    int partCount() const;
    QString errorString() const;
    /// 最近一次录制状态的摘要值快照，读取不持有摘要文件句柄。
    QByteArray sessionMetadata() const { return m_sessionMetadata; }
    /// 最近一次停止后的摘要，供界面在停止时一次性说明结果。
    QString summary() const { return m_summary; }

signals:
    /// 写盘失败（磁盘满、权限不足等）；录制随即停止写入，但不会阻塞采集。
    void failed(const QString &message);

private:
    /// 写会话摘要：开始时记录协议与开始时间，结束时补充分卷、行数、丢弃与字节数。
    bool writeSessionFile(bool finished, QString *errorMessage = nullptr);
    QByteArray encodeSessionMetadata(bool finished) const;

    class Writer;
    std::unique_ptr<Writer> m_writer;
    QString m_directory;
    QString m_protocolName;
    QString m_startedAtUtc;
    QString m_summary;
    QString m_error;
    QByteArray m_sessionMetadata;
    quint64 m_sessionGeneration = 0;
    quint64 m_lines = 0;
    quint64 m_dropped = 0;
    qint64 m_bytes = 0;
    int m_parts = 0;
};
