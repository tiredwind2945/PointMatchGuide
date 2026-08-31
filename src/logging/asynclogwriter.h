#pragma once

#include <QByteArray>
#include <QDate>
#include <QStringList>
#include <QVector>
#include <functional>
#include <memory>

/// 日志调用方只提交不可变路径/日期快照；文件 IO 全部在独立线程执行。
class AsyncLogWriter final
{
public:
    struct Entry {
        QDate date;
        QStringList directories;
        QString suffix;
        QByteArray line;
    };
    using Sink = std::function<void(const QVector<Entry> &)>;
    static constexpr int MaxPendingEntries = 4096;
    static constexpr qint64 MaxPendingBytes = 16 * 1024 * 1024;
    static constexpr int MaxEntryBytes = 1024 * 1024;

    /// Sink 用于隔离写盘实现，并允许测试模拟卡住的磁盘，不需启动协议或修改系统环境。
    explicit AsyncLogWriter(Sink sink = {});
    ~AsyncLogWriter();
    void enqueue(Entry entry);
    /// 正常关闭时排空已受理日志；只在应用退出/测试收尾调用，不能用于逐条日志。
    void stopAndDrain();
    quint64 droppedEntries() const;

private:
    class Private;
    std::unique_ptr<Private> d;
};
