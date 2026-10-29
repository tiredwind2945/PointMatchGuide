#include "logging/communication/communicationlogrecorder.h"

#include "logging/communication/communicationlogjson.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QMutex>
#include <QMutexLocker>
#include <QPointer>
#include <QQueue>
#include <QSaveFile>
#include <QThread>
#include <QWaitCondition>

#include <atomic>

namespace {

QString formatBytes(qint64 bytes)
{
    if (bytes >= 1024 * 1024)
        return QStringLiteral("%1 MB").arg(bytes / (1024.0 * 1024.0), 0, 'f', 1);
    if (bytes >= 1024)
        return QStringLiteral("%1 KB").arg(bytes / 1024.0, 0, 'f', 1);
    return QStringLiteral("%1 B").arg(bytes);
}

constexpr auto sessionFileName = "session.json";
constexpr auto recordingFormat = "powercomm.communication-log.recording";

} // namespace

/// 独立写盘线程：调用方只把已编码的行放入有界队列，磁盘 IO 与滚动分卷都在这里完成。
class CommunicationLogRecorder::Writer final : public QThread
{
public:
    Writer(CommunicationLogRecorder *owner, QString directory, qint64 maxPartBytes,
           quint64 sessionGeneration)
        : m_owner(owner)
        , m_directory(std::move(directory))
        , m_maxPartBytes(maxPartBytes)
        , m_sessionGeneration(sessionGeneration)
    {
    }

    ~Writer() override
    {
        if (isRunning()) {
            requestStop();
            wait();
        }
    }

    void enqueue(QByteArray line)
    {
        QMutexLocker locker(&m_mutex);
        if (m_failed) {
            ++m_dropped;
            return;
        }
        if (m_queue.size() >= MaximumQueuedLines) {
            ++m_dropped;
            return;
        }
        m_queue.enqueue(std::move(line));
        m_condition.wakeOne();
    }

    void requestStop()
    {
        QMutexLocker locker(&m_mutex);
        m_stopRequested = true;
        m_condition.wakeAll();
    }

    quint64 lineCount() const { return m_lines.load(); }
    quint64 droppedCount() const { return m_dropped.load(); }
    qint64 bytesWritten() const { return m_totalBytes.load(); }
    int partCount() const { return m_partIndex.load(); }

    bool failedState() const
    {
        QMutexLocker locker(&m_mutex);
        return m_failed;
    }

    QString errorString() const
    {
        QMutexLocker locker(&m_mutex);
        return m_error;
    }

protected:
    void run() override
    {
        for (;;) {
            QByteArray line;
            {
                QMutexLocker locker(&m_mutex);
                while (m_queue.isEmpty() && !m_stopRequested)
                    m_condition.wait(&m_mutex);
                if (m_queue.isEmpty() && m_stopRequested)
                    break;
                line = m_queue.dequeue();
            }
            if (m_failed)
                continue;
            // 先按当前分卷大小滚动，再写入新行，保证任何分卷不超过阈值一次写入量级。
            if (m_file.isOpen() && m_partBytes.load() >= m_maxPartBytes) {
                m_file.close();
                m_file.setFileName(QString());
                m_partBytes = 0;
            }
            if (!m_file.isOpen() && !openNextPart())
                continue;
            if (!writeLine(line))
                continue;
        }
        if (m_file.isOpen())
            m_file.close();
    }

private:
    bool openNextPart()
    {
        const int index = m_partIndex.load() + 1;
        const QString path = QDir(m_directory)
            .filePath(QStringLiteral("part-%1.jsonl").arg(index, 4, 10, QLatin1Char('0')));
        m_file.setFileName(path);
        if (!m_file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            reportFailure(tr("无法写入录制文件 %1：%2").arg(path, m_file.errorString()));
            return false;
        }
        m_partIndex = index;
        m_partBytes = 0;
        return true;
    }

    bool writeLine(const QByteArray &line)
    {
        if (m_file.write(line) != line.size()) {
            reportWriteFailure(tr("写入录制文件失败：%1").arg(m_file.errorString()));
            return false;
        }
        // 只有写入和刷新都成功的完整行才计入证据；刷新失败同样必须停止录制。
        if (!m_file.flush()) {
            reportWriteFailure(tr("写入录制文件失败：%1").arg(m_file.errorString()));
            return false;
        }
        m_partBytes = m_partBytes.load() + line.size();
        m_totalBytes = m_totalBytes.load() + line.size();
        ++m_lines;
        return true;
    }

    void reportWriteFailure(QString message)
    {
        // close 可能再次尝试刷新失败行；用独立句柄恢复最后成功刷新的边界，
        // 避免摘要只计完整证据而分卷仍残留半行或未经确认的完整行。
        const QString path = m_file.fileName();
        m_file.close();
        QFile recovery(path);
        if (!recovery.open(QIODevice::ReadWrite)
            || !recovery.resize(m_partBytes.load()) || !recovery.flush()) {
            message += tr(" 无法恢复录制尾部，分卷可能包含不完整记录：%1")
                .arg(recovery.errorString());
        }
        recovery.close();
        reportFailure(message);
    }

    void reportFailure(const QString &message)
    {
        {
            QMutexLocker locker(&m_mutex);
            m_failed = true;
            if (m_error.isEmpty())
                m_error = message;
            // 当前失败行和尚未写入的队列都没有完整落盘，必须计入丢弃。
            m_dropped += quint64(m_queue.size()) + 1;
            m_queue.clear();
            m_stopRequested = true;
        }
        const QPointer<CommunicationLogRecorder> guard(m_owner);
        const quint64 generation = m_sessionGeneration;
        QMetaObject::invokeMethod(m_owner, [guard, generation, message] {
            // stop/restart 可能先于此通知，旧会话的失败不能污染新会话。
            if (guard && guard->m_writer && guard->m_sessionGeneration == generation) {
                guard->writeSessionFile(false);
                emit guard->failed(message);
            }
        }, Qt::QueuedConnection);
    }

    CommunicationLogRecorder *m_owner = nullptr;
    QString m_directory;
    qint64 m_maxPartBytes = 16 * 1024 * 1024;
    quint64 m_sessionGeneration = 0;

    mutable QMutex m_mutex;
    QWaitCondition m_condition;
    QQueue<QByteArray> m_queue;
    bool m_stopRequested = false;
    bool m_failed = false;
    QString m_error;

    QFile m_file;
    std::atomic_int m_partIndex{0};
    std::atomic<qint64> m_partBytes{0};
    std::atomic<qint64> m_totalBytes{0};
    std::atomic<quint64> m_lines{0};
    std::atomic<quint64> m_dropped{0};

    // 队列上限：按每秒数千条的高频流量也能吸收数秒抖动；满时丢弃并计数，
    // 不反压协议回调和 GUI 线程。
    static constexpr int MaximumQueuedLines = 100000;
};

CommunicationLogRecorder::CommunicationLogRecorder(QObject *parent)
    : QObject(parent)
{
}

CommunicationLogRecorder::~CommunicationLogRecorder()
{
    stop();
}

bool CommunicationLogRecorder::start(const QString &directory,
                                     const QString &protocolName,
                                     qint64 maxPartBytes, QString *errorMessage)
{
    const auto fail = [this, errorMessage](const QString &message) {
        m_error = message;
        if (errorMessage)
            *errorMessage = message;
        return false;
    };
    if (active())
        return fail(tr("已有一段连续录制在进行，请先停止。"));
    if (m_writer)
        stop();

    const QString base = directory.trimmed();
    if (base.isEmpty())
        return fail(tr("录制目录为空，无法开始录制。"));
    if (!QDir().mkpath(base))
        return fail(tr("无法创建录制目录：%1").arg(base));

    const QString stamp = QDateTime::currentDateTime()
        .toString(QStringLiteral("yyyyMMdd-HHmmss"));
    QString sessionPath = QDir(base).filePath(QStringLiteral("rec-%1").arg(stamp));
    for (int suffix = 2; QDir(sessionPath).exists() && suffix < 100; ++suffix)
        sessionPath = QDir(base).filePath(QStringLiteral("rec-%1-%2").arg(stamp).arg(suffix));
    if (!QDir().mkpath(sessionPath))
        return fail(tr("无法创建录制目录：%1").arg(sessionPath));

    m_directory = sessionPath;
    m_protocolName = protocolName;
    m_startedAtUtc = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    m_summary.clear();
    m_error.clear();
    m_lines = m_dropped = 0;
    m_bytes = 0;
    m_parts = 0;
    QString sessionError;
    if (!writeSessionFile(false, &sessionError)) {
        fail(sessionError);
        m_sessionMetadata = encodeSessionMetadata(false);
        return false;
    }

    m_writer = std::make_unique<Writer>(this, sessionPath,
        qBound<qint64>(64 * 1024, maxPartBytes, 1024LL * 1024 * 1024),
        ++m_sessionGeneration);
    m_writer->start();
    return true;
}

void CommunicationLogRecorder::stop()
{
    if (!m_writer)
        return;
    m_writer->requestStop();
    m_writer->wait();

    m_parts = m_writer->partCount();
    m_lines = m_writer->lineCount();
    m_dropped = m_writer->droppedCount();
    m_bytes = m_writer->bytesWritten();
    m_error = m_writer->errorString();
    m_writer.reset();

    m_summary = tr("录制结束：%1 个分卷、%2 条记录（%3）。")
        .arg(m_parts).arg(m_lines).arg(formatBytes(m_bytes));
    if (m_dropped > 0)
        m_summary += tr(" 丢弃 %1 条。").arg(m_dropped);
    if (!m_error.isEmpty())
        m_summary += tr(" 写入错误：%1").arg(m_error);

    QString sessionError;
    if (!writeSessionFile(true, &sessionError)) {
        if (m_error.isEmpty())
            m_error = sessionError;
        else
            m_error += QLatin1Char('\n') + sessionError;
        m_summary += tr(" 写入错误：%1").arg(sessionError);
        // 原子写入失败也属于本次录制的最终状态；供诊断包使用的内存摘要
        // 必须反映该错误，不能保留写盘前的成功摘要。
        m_sessionMetadata = encodeSessionMetadata(true);
    }
}

bool CommunicationLogRecorder::active() const
{
    return m_writer && !m_writer->failedState();
}

bool CommunicationLogRecorder::failedState() const
{
    return m_writer ? m_writer->failedState() : !m_error.isEmpty();
}

void CommunicationLogRecorder::appendEvent(const CommunicationEventRecord &record)
{
    if (!m_writer)
        return;
    m_writer->enqueue(CommunicationLogJson::line(record));
}

void CommunicationLogRecorder::appendFrame(const ProtocolFrameRecord &record)
{
    if (!m_writer)
        return;
    m_writer->enqueue(CommunicationLogJson::line(record));
}

quint64 CommunicationLogRecorder::lineCount() const
{
    return m_writer ? m_writer->lineCount() : m_lines;
}

quint64 CommunicationLogRecorder::droppedCount() const
{
    return m_writer ? m_writer->droppedCount() : m_dropped;
}

qint64 CommunicationLogRecorder::bytesWritten() const
{
    return m_writer ? m_writer->bytesWritten() : m_bytes;
}

int CommunicationLogRecorder::partCount() const
{
    return m_writer ? m_writer->partCount() : m_parts;
}

QString CommunicationLogRecorder::errorString() const
{
    return m_writer ? m_writer->errorString() : m_error;
}

QByteArray CommunicationLogRecorder::encodeSessionMetadata(bool finished) const
{
    QJsonObject session{
        {QStringLiteral("format"), QString::fromLatin1(recordingFormat)},
        {QStringLiteral("version"), 1},
        {QStringLiteral("protocol"), m_protocolName},
        {QStringLiteral("directory"), m_directory},
        {QStringLiteral("startedAtUtc"), m_startedAtUtc},
        {QStringLiteral("finished"), finished},
        {QStringLiteral("error"), errorString()},
        {QStringLiteral("parts"), partCount()},
        {QStringLiteral("lines"), static_cast<qint64>(lineCount())},
        {QStringLiteral("dropped"), static_cast<qint64>(droppedCount())},
        {QStringLiteral("bytes"), bytesWritten()}};
    if (finished) {
        session.insert(QStringLiteral("finishedAtUtc"),
                       QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs));
        session.insert(QStringLiteral("summary"), m_summary);
    }
    return QJsonDocument(session).toJson(QJsonDocument::Indented);
}

bool CommunicationLogRecorder::writeSessionFile(bool finished, QString *errorMessage)
{
    if (m_directory.isEmpty())
        return false;
    m_sessionMetadata = encodeSessionMetadata(finished);
    QSaveFile file(QDir(m_directory).filePath(QString::fromLatin1(sessionFileName)));
    if (!file.open(QIODevice::WriteOnly)
        || file.write(m_sessionMetadata) != m_sessionMetadata.size()
        || !file.commit()) {
        if (errorMessage)
            *errorMessage = tr("无法写入录制文件 %1：%2").arg(file.fileName(), file.errorString());
        return false;
    }
    return true;
}
