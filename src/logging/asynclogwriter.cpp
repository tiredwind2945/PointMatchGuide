#include "asynclogwriter.h"

#include <QDir>
#include <QFile>
#include <QMap>
#include <QMutex>
#include <QMutexLocker>
#include <QQueue>
#include <QWaitCondition>
#include <cstdio>
#include <mutex>
#include <thread>

namespace {
constexpr qint64 MaxFileBytes = 20 * 1024 * 1024;

class FileSink final
{
public:
    void write(const QVector<AsyncLogWriter::Entry> &entries)
    {
        bool reportedError = false;
        for (const auto &entry : entries) {
            for (const auto &directory : entry.directories) {
                if (directory.isEmpty())
                    continue;
                const QString path = directory + '/' + entry.date.toString(QStringLiteral("yyyyMMdd"))
                    + (entry.suffix.isEmpty() ? QString() : '_' + entry.suffix) + QStringLiteral(".log");
                auto &file = m_files[path];
                if (!file) {
                    QDir().mkpath(directory);
                    file = std::make_shared<QFile>(path);
                }
                if (!file->isOpen())
                    file->open(QIODevice::WriteOnly | QIODevice::Append);
                // QFile::pos 不执行每帧文件属性查询，大小轮转仍保留 .1/.2。
                if (file->isOpen() && file->pos() > MaxFileBytes) {
                    file->close();
                    QFile::remove(path + QStringLiteral(".2"));
                    QFile::rename(path + QStringLiteral(".1"), path + QStringLiteral(".2"));
                    QFile::rename(path, path + QStringLiteral(".1"));
                    file->open(QIODevice::WriteOnly | QIODevice::Append);
                }
                if (!file->isOpen() || file->write(entry.line + '\n') < 0) {
                    // 写盘线程不能再次调用 Qt 日志，否则会把自身错误重新排入日志队列。
                    if (!reportedError)
                        std::fprintf(stderr, "Log write failed: %s\n", qUtf8Printable(path));
                    reportedError = true;
                }
            }
        }
        for (const auto &file : m_files) {
            if (file && file->isOpen())
                file->flush(); // 每批刷新，不再每帧 flush。
        }
        // 工程切换和跨天时不无限保留旧文件句柄。
        if (m_files.size() > 8)
            m_files.clear();
    }
private:
    QMap<QString, std::shared_ptr<QFile>> m_files;
};
}

class AsyncLogWriter::Private
{
public:
    explicit Private(Sink sink) : m_sink(std::move(sink)), m_thread([this] { run(); }) {}
    ~Private() { stop(); }

    void stop()
    {
        std::call_once(m_stopOnce, [this] {
            {
                QMutexLocker lock(&m_mutex);
                m_stopping = true;
                m_ready.wakeAll();
            }
            if (m_thread.joinable())
                m_thread.join();
        });
    }

    void run()
    {
        FileSink files;
        for (;;) {
            QVector<Entry> entries;
            quint64 omitted = 0;
            {
                QMutexLocker lock(&m_mutex);
                while (m_pending.isEmpty() && !m_stopping)
                    m_ready.wait(&m_mutex);
                if (m_pending.isEmpty() && m_stopping)
                    return;
                // 只在空队列转非空时唤醒，短批次窗口不会被每条报文反复唤醒。
                if (!m_stopping)
                    m_ready.wait(&m_mutex, 50);
                entries = m_pending.toVector();
                m_pending.clear();
                m_bytes = 0;
                omitted = m_pendingOmitted;
                m_pendingOmitted = 0;
            }
            if (omitted && !entries.isEmpty()) {
                Entry warning = entries.first();
                warning.line = QStringLiteral("[日志缓冲溢出] 省略 %1 条旧记录；此段日志不完整")
                                   .arg(omitted).toUtf8();
                entries.prepend(warning);
            }
            // 慢磁盘/测试 Sink 执行时不持入队锁，不能阻塞 GUI 或协议线程。
            if (m_sink)
                m_sink(entries);
            else
                files.write(entries);
        }
    }

    Sink m_sink;
    mutable QMutex m_mutex;
    QWaitCondition m_ready;
    QQueue<Entry> m_pending;
    qint64 m_bytes = 0;
    quint64 m_totalOmitted = 0;
    quint64 m_pendingOmitted = 0;
    bool m_stopping = false;
    std::once_flag m_stopOnce;
    std::thread m_thread; // 必须最后初始化，run 依赖上述全部状态。
};

AsyncLogWriter::AsyncLogWriter(Sink sink) : d(std::make_unique<Private>(std::move(sink))) {}
AsyncLogWriter::~AsyncLogWriter() = default;

void AsyncLogWriter::enqueue(Entry entry)
{
    if (entry.directories.isEmpty())
        return;
    if (entry.line.size() > MaxEntryBytes) {
        entry.line = entry.line.left(MaxEntryBytes)
            + QByteArrayLiteral(" [LOG_ENTRY_TRUNCATED: exceeded 1 MiB]");
    }
    QMutexLocker lock(&d->m_mutex);
    if (d->m_stopping)
        return;
    const bool wasEmpty = d->m_pending.isEmpty();
    while (!d->m_pending.isEmpty() && (d->m_pending.size() >= MaxPendingEntries
            || d->m_bytes + entry.line.size() > MaxPendingBytes)) {
        d->m_bytes -= d->m_pending.dequeue().line.size();
        ++d->m_totalOmitted;
        ++d->m_pendingOmitted;
    }
    d->m_bytes += entry.line.size();
    d->m_pending.enqueue(std::move(entry));
    if (wasEmpty)
        d->m_ready.wakeOne();
}

void AsyncLogWriter::stopAndDrain() { d->stop(); }
quint64 AsyncLogWriter::droppedEntries() const
{
    QMutexLocker lock(&d->m_mutex);
    return d->m_totalOmitted;
}
