#include "logmanager.h"

#include <QMutex>
#include <QMutexLocker>
#include <QStandardPaths>
#include <QSettings>
#include <QLoggingCategory>
#include <cstdio>
#include <cstdlib>

namespace {
LogManager *g_logger = nullptr;
// 只保护注册目标、不可变路径快照和内存队列；持锁时禁止写盘和发信号。
QMutex g_mutex;
constexpr int RecentLimit = 2000;
constexpr int NotificationBatch = 64;
constexpr int UiTextLimit = 4096;

int levelOf(QtMsgType type)
{
    return type == QtDebugMsg ? 0 : type == QtInfoMsg ? 1 : type == QtWarningMsg ? 2 : 3;
}
const char *levelNameOf(QtMsgType type)
{
    return type == QtDebugMsg ? "DEBUG" : type == QtInfoMsg ? "INFO"
         : type == QtWarningMsg ? "WARN" : "ERROR";
}
bool isProjectCategory(const QString &category)
{
    return category == "log.project" || category == "log.import"
        || category == "log.validate" || category == "log.comm"
        || category == "log.sim" || category == "log.ptm" || category == "log.file";
}

bool isPacketCategory(const QString &category)
{
    // PowerCommCore 使用独立命名空间；两套名称都必须走通信日志，不能进入
    // 普通日志通知队列，否则 MMS 总召会按逐帧速度刷新界面。
    return category == "log.comm.packet.104" || category == "log.comm.packet.mms"
        || category == "log.comm.packet.ntp"
        || category == "powercomm.comm.packet.104"
        || category == "powercomm.comm.packet.mms"
        || category == "powercomm.comm.packet.ntp";
}

bool isPerformanceCategory(const QString &category)
{
    // PowerCommCore 后续可直接使用自身命名空间输出阶段耗时，无需产品侧再改分流器。
    return category == QStringLiteral("log.performance")
        || category.startsWith(QStringLiteral("log.performance."))
        || category == QStringLiteral("powercomm.performance")
        || category.startsWith(QStringLiteral("powercomm.performance."));
}

bool isGlobalOnlyPerformanceCategory(const QString &category)
{
    // 进程周期汇总属于应用全局时间线。工程目录只保留卡顿告警和工程/协议性能事件，
    // 避免应用空闲时向全局、工程写入内容完全相同的心跳。
    return category == QStringLiteral("log.performance.runtime.summary");
}

QStringList defaultReleaseFilterRules()
{
    QStringList rules;
#ifndef QT_DEBUG
    if (qEnvironmentVariableIsEmpty("QT_LOGGING_RULES")) {
        // PowerCommCore 使用 powercomm.* 命名空间；只关闭 log.* 会让 MMS 原始
        // 报文 Debug 在 Release 中继续逐帧做 hex 转换和日志入队。
        rules << QStringLiteral("log.*.debug=false")
              << QStringLiteral("powercomm.*.debug=false")
              // 旧协议栈仍有未分类 qDebug；Release 默认关闭，避免报文期持续入队。
              << QStringLiteral("default.debug=false");
    }
#endif
    return rules;
}
}

void logMessageHandler(QtMsgType type, const QMessageLogContext &ctx, const QString &msg)
{
    bool handled = false;
    std::shared_ptr<AsyncLogWriter> fatalWriter;
    std::shared_ptr<AsyncLogWriter> fatalPerformanceWriter;
    {
        QMutexLocker lock(&g_mutex);
        if (g_logger) {
            // handleMessage 仅入队；注册锁同时保证卸载不会销毁在途 handler 的目标。
            g_logger->handleMessage(type, QString::fromLatin1(ctx.category), msg);
            handled = true;
            if (type == QtFatalMsg) {
                fatalWriter = g_logger->m_writer;
                fatalPerformanceWriter = g_logger->m_performanceWriter;
            }
        }
    }
    if (!handled)
        std::fprintf(stderr, "%s\n", qUtf8Printable(msg));
    if (type == QtFatalMsg) {
        if (fatalWriter)
            fatalWriter->stopAndDrain();
        if (fatalPerformanceWriter)
            fatalPerformanceWriter->stopAndDrain();
        std::abort();
    }
}

LogManager::LogManager(QObject *parent) : LogManager(AsyncLogWriter::Sink{}, parent) {}
LogManager::LogManager(AsyncLogWriter::Sink sink, QObject *parent)
    : LogManager(sink, sink, parent)
{
}
LogManager::LogManager(AsyncLogWriter::Sink sink,
                       AsyncLogWriter::Sink performanceSink, QObject *parent)
    : QObject(parent)
    , m_sink(std::move(sink))
    , m_performanceSink(std::move(performanceSink))
{
    m_notificationTimer.setInterval(100);
    connect(&m_notificationTimer, &QTimer::timeout, this, &LogManager::flushNotifications);
}
LogManager::~LogManager() { uninstall(); }

void LogManager::install()
{
    QMutexLocker lock(&g_mutex);
    if (m_installed)
        return;
    const QString base = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    m_globalSystemDir = base + QStringLiteral("/logs/system");
    m_globalPacketDir = base + QStringLiteral("/logs/communication");
    m_globalPerformanceDir = base + QStringLiteral("/logs/performance");
    if (m_packetDir.isEmpty())
        m_packetDir = m_globalPacketDir;
    const QStringList defaultRules = defaultReleaseFilterRules();
    if (!defaultRules.isEmpty())
        QLoggingCategory::setFilterRules(defaultRules.join('\n'));
    m_writer = std::make_shared<AsyncLogWriter>(m_sink);
    m_performanceWriter = std::make_shared<AsyncLogWriter>(m_performanceSink);
    m_reportedDrops = 0;
    m_reportedPerformanceDrops = 0;
    g_logger = this;
    qInstallMessageHandler(logMessageHandler);
    m_installed = true;
    m_notificationTimer.start();
}

void LogManager::uninstall()
{
    m_notificationTimer.stop();
    std::shared_ptr<AsyncLogWriter> writer;
    std::shared_ptr<AsyncLogWriter> performanceWriter;
    {
        QMutexLocker lock(&g_mutex);
        if (g_logger == this) {
            qInstallMessageHandler(nullptr);
            g_logger = nullptr;
        }
        m_installed = false;
        writer = std::move(m_writer);
        performanceWriter = std::move(m_performanceWriter);
        m_notifications.clear();
    }
    // 仅退出时等待已受理日志落盘；此时不持注册锁，新日志不能等待旧文件 IO。
    if (writer)
        writer->stopAndDrain();
    if (performanceWriter)
        performanceWriter->stopAndDrain();
}

void LogManager::setProjectDir(const QString &dir)
{
    QMutexLocker lock(&g_mutex);
    m_sysProjectDir = dir.isEmpty() ? QString() : dir + QStringLiteral("/logs/system");
    m_packetDir = dir.isEmpty() ? m_globalPacketDir : dir + QStringLiteral("/logs/communication");
    m_performanceProjectDir = dir.isEmpty()
        ? QString() : dir + QStringLiteral("/logs/performance");
    // 建目录和打开文件留在写盘线程；队列中旧日志继续使用入队时的工程路径。
}

void LogManager::loadRules(const QString &iniPath)
{
    QSettings ini(iniPath, QSettings::IniFormat);
    ini.beginGroup("rules");
    QStringList rules;
    for (const QString &key : ini.allKeys())
        rules << QString("%1=%2").arg(key, ini.value(key).toString());
    ini.endGroup();

    // 合并规则而非整体替换：Release 下默认 Debug 关闭作为兜底置于最前，
    // 用户 ini 规则排在后（Qt 规则后匹配者优先），可显式打开某分类 Debug，
    // 避免 ini 存在但未配置 debug 规则时意外放开全部 Debug 日志。
    QStringList merged = defaultReleaseFilterRules();
    merged << rules;
    if (!merged.isEmpty())
        QLoggingCategory::setFilterRules(merged.join('\n'));
}

void LogManager::handleMessage(QtMsgType type, const QString &category, const QString &msg)
{
    // 仅由持有 g_mutex 的全局 handler 调用，不访问文件、不执行槽函数。
    const bool packet = isPacketCategory(category);
    const bool performance = isPerformanceCategory(category);
    const QDateTime now = QDateTime::currentDateTime();
    const int level = levelOf(type);
    AsyncLogWriter::Entry entry;
    entry.date = now.date();
    if (performance) {
        entry.directories = QStringList{m_globalPerformanceDir};
        if (!m_performanceProjectDir.isEmpty()
            && !isGlobalOnlyPerformanceCategory(category))
            entry.directories.append(m_performanceProjectDir);
        entry.line = (now.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz")) + ' '
                      + QString::fromLatin1(levelNameOf(type)) + ' ' + category + ' ' + msg).toUtf8();
        if (m_performanceWriter)
            m_performanceWriter->enqueue(std::move(entry));
        return;
    } else if (packet) {
        entry.directories = QStringList{m_packetDir};
        entry.suffix = category.endsWith("104") ? QStringLiteral("104")
            : (category.endsWith("ntp") ? QStringLiteral("ntp") : QStringLiteral("mms"));
        entry.line = msg.toUtf8();
    } else {
        QString preview = msg.left(UiTextLimit);
        if (preview.size() < msg.size())
            preview += QStringLiteral(" …（界面截断，详见日志）");
        const LogEntry notification{now, level, category, preview};
        if (m_recent.size() == RecentLimit)
            m_recent.dequeue();
        m_recent.enqueue(notification);
        if (m_notifications.size() == RecentLimit)
            m_notifications.dequeue();
        m_notifications.enqueue(notification);
        entry.directories = QStringList{m_globalSystemDir};
        if (!m_sysProjectDir.isEmpty() && isProjectCategory(category))
            entry.directories.append(m_sysProjectDir);
        entry.line = (now.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz")) + ' '
                      + QString::fromLatin1(levelNameOf(type)) + ' ' + category + ' ' + msg).toUtf8();
    }
    if (m_writer)
        m_writer->enqueue(std::move(entry));
}

void LogManager::flushNotifications()
{
    QVector<LogEntry> notifications;
    {
        QMutexLocker lock(&g_mutex);
        for (int i = 0; i < NotificationBatch && !m_notifications.isEmpty(); ++i)
            notifications.append(m_notifications.dequeue());
        const quint64 drops = m_writer ? m_writer->droppedEntries() : 0;
        if (drops > m_reportedDrops) {
            notifications.append({QDateTime::currentDateTime(), 2, QStringLiteral("log.app"),
                QStringLiteral("日志写入过载：累计省略 %1 条记录，此段通信日志可能不完整").arg(drops)});
            m_reportedDrops = drops;
        }
        const quint64 performanceDrops = m_performanceWriter
            ? m_performanceWriter->droppedEntries() : 0;
        if (performanceDrops > m_reportedPerformanceDrops) {
            notifications.append({QDateTime::currentDateTime(), 2, QStringLiteral("log.app"),
                QStringLiteral("性能日志写入过载：累计省略 %1 条诊断记录")
                    .arg(performanceDrops)});
            m_reportedPerformanceDrops = performanceDrops;
        }
    }
    // 工作线程不逐条向 GUI 排队，默认类别的第三方 qDebug 同样受到通知批次限制。
    for (const auto &entry : notifications)
        emit messageLogged(entry.time, entry.level, entry.category, entry.text);
}

QVector<LogManager::LogEntry> LogManager::recentMessages(int maxCount) const
{
    QMutexLocker lock(&g_mutex);
    const auto recent = m_recent.toVector();
    return maxCount <= 0 || recent.size() <= maxCount
        ? recent : recent.mid(recent.size() - maxCount);
}
