#include "logmanager.h"

#include <QDir>
#include <QMutex>
#include <QStandardPaths>
#include <QSettings>
#include <QCoreApplication>
#include <QLoggingCategory>
#include <cstdio>
#include <cstdlib>

namespace {
LogManager *g_logger = nullptr;   // 全局 handler 的注册目标（实例归 MainWindow 所有，非单例）
QMutex g_mutex;                   // 保护 g_logger、目录快照与会话缓冲等状态（短临界区）
QMutex g_writeMutex;              // 串行化文件落盘（与状态锁分离，避免持锁 emit / 长时间持锁写盘）
constexpr qint64 kMaxLogBytes = 20 * 1024 * 1024;   // 单文件 20MB 轮转
constexpr int kRecentLogLimit = 2000;               // 会话内日志缓冲上限

int levelOf(QtMsgType type)
{
    switch (type) {
    case QtDebugMsg:    return 0;   // Debug
    case QtInfoMsg:     return 1;   // Info
    case QtWarningMsg:  return 2;   // Warning
    default:            return 3;   // Error / Fatal
    }
}

const char *levelNameOf(QtMsgType type)
{
    switch (type) {
    case QtDebugMsg:   return "DEBUG";
    case QtInfoMsg:    return "INFO";
    case QtWarningMsg: return "WARN";
    default:           return "ERROR";
    }
}

/// 工程相关分类：除系统级（app/db/user）外的业务事件
bool isProjectCategory(const QString &category)
{
    return category == "log.project" || category == "log.import"
        || category == "log.validate" || category == "log.comm"
        || category == "log.sim" || category == "log.ptm"
        || category == "log.file";
}
} // namespace

void logMessageHandler(QtMsgType type, const QMessageLogContext &ctx, const QString &msg)
{
    LogManager *logger = nullptr;
    {
        // 只在锁内读取注册目标后立即释放：handleMessage 内部
        // 的文件写盘 / 信号发出均不在状态锁内进行，避免持锁阻塞全部线程
        QMutexLocker locker(&g_mutex);
        logger = g_logger;
    }
    if (!logger) {
        // 未安装时退回标准错误输出，避免静默丢失
        fprintf(stderr, "%s\n", msg.toLocal8Bit().constData());
        return;
    }
    logger->handleMessage(type, ctx.category, msg);
}

LogManager::LogManager(QObject *parent)
    : QObject(parent)
{
}

LogManager::~LogManager()
{
    uninstall();
}

void LogManager::install()
{
    {
        QMutexLocker locker(&g_mutex);
        if (m_installed)
            return;
    }

    // 全局日志目录（系统日志 + 通信报文兜底）
    const QString base = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    const QString globalSystemDir = base + "/logs/system";
    const QString globalPacketDir = base + "/logs/communication";
    QDir().mkpath(globalSystemDir);
    QDir().mkpath(globalPacketDir);

    // 发布版默认关闭 Debug（未显式配置 QT_LOGGING_RULES 时）；
    // 报文分类走 Info 级，不受此规则影响
#ifndef QT_DEBUG
    if (qEnvironmentVariableIsEmpty("QT_LOGGING_RULES"))
        QLoggingCategory::setFilterRules("log.*.debug=false");
#endif

    // 目录在写锁下发布；handler 目标在状态锁下发布（先目录后目标，
    // 保证任何进入 handler 的消息都能看到已初始化的目录）
    {
        QMutexLocker locker(&g_writeMutex);
        m_globalSystemDir = globalSystemDir;
        m_globalPacketDir = globalPacketDir;
    }
    {
        QMutexLocker locker(&g_mutex);
        g_logger = this;
        qInstallMessageHandler(logMessageHandler);
        m_installed = true;
    }
}

void LogManager::uninstall()
{
    if (m_installed) {
        // 先摘除全局 handler（新消息不再进入），再置空注册目标，
        // 避免在途消息持有一个即将析构的实例
        qInstallMessageHandler(nullptr);
        {
            QMutexLocker locker(&g_mutex);
            g_logger = nullptr;
            m_installed = false;
        }
    }
    // 等待在途写盘完成并关闭所有文件句柄（写锁保护）
    QMutexLocker locker(&g_writeMutex);
    m_sysGlobalFile.close();
    m_sysProjectFile.close();
    m_packet104File.close();
    m_packetMmsFile.close();
}

void LogManager::setProjectDir(const QString &dir)
{
    // 目录/文件句柄状态同时被写路径（handleMessage 写锁内）读取，
    // 必须在同一把写锁下更新，避免与后台日志线程数据竞争
    QMutexLocker locker(&g_writeMutex);
    m_sysProjectDir = dir.isEmpty() ? QString() : dir + "/logs/system";
    m_packetDir = dir.isEmpty() ? m_globalPacketDir : dir + "/logs/communication";
    if (!dir.isEmpty()) {
        QDir().mkpath(m_sysProjectDir);
        QDir().mkpath(m_packetDir);
    }
    // 路径可能变化：关闭旧句柄，强制按新路径重开
    m_sysProjectFile.close();
    m_packet104File.close();
    m_packetMmsFile.close();
    m_sysProjectDate = QDate();
    m_packet104Date = QDate();
    m_packetMmsDate = QDate();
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
    QStringList merged;
#ifndef QT_DEBUG
    if (qEnvironmentVariableIsEmpty("QT_LOGGING_RULES"))
        merged << QStringLiteral("log.*.debug=false");
#endif
    merged << rules;
    if (!merged.isEmpty())
        QLoggingCategory::setFilterRules(merged.join('\n'));
}

void LogManager::handleMessage(QtMsgType type, const QString &category, const QString &msg)
{
    // 通信报文：独立文件，不进系统日志，不刷普通日志窗口
    const bool isPacket = (category == "log.comm.packet.104" || category == "log.comm.packet.mms");
    const QString proto = category.endsWith("104") ? "104" : "mms";

    const int level = levelOf(type);
    const QDateTime now = QDateTime::currentDateTime();

    // 阶段1：短临界区，仅更新会话内缓冲（供日志窗口回填历史）。
    // 信号在锁外发出，slot 内即使再触发日志或调用 recentMessages 也不会递归死锁。
    {
        QMutexLocker locker(&g_mutex);
        if (!isPacket) {
            if (m_recent.size() >= kRecentLogLimit)
                m_recent.remove(0);
            m_recent.append({now, level, category, msg});
        }
    }

    // 阶段2：文件落盘由独立写锁串行化，不占用状态锁（不长时间阻塞其他线程）。
    // 报文文件保留协议层原始内容（时间/方向/hex 由报文内容自带），
    // 不套用系统日志的时间+等级+分类前缀，保持既有报文格式不变。
    {
        QMutexLocker locker(&g_writeMutex);
        if (isPacket) {
            writePacketLog(proto, msg);
        } else {
            const QString line = now.toString("yyyy-MM-dd HH:mm:ss.zzz") + " "
                               + QString::fromLatin1(levelNameOf(type)) + " "
                               + category + " " + msg;
            writeSystemLog(level, category, line);
        }
    }

    // 阶段3：信号在锁外发出；工作线程触发时经队列投递到 UI 线程
    if (!isPacket)
        emit messageLogged(now, level, category, msg);

    if (type == QtFatalMsg)
        std::abort();
}

QVector<LogManager::LogEntry> LogManager::recentMessages(int maxCount) const
{
    QMutexLocker locker(&g_mutex);
    if (maxCount <= 0 || m_recent.size() <= maxCount)
        return m_recent;
    return m_recent.mid(m_recent.size() - maxCount);
}

void LogManager::writeSystemLog(int level, const QString &category, const QString &line)
{
    Q_UNUSED(level);
    writeRotated(&m_sysGlobalFile, &m_sysGlobalDate, m_globalSystemDir, QString(), line);
    if (!m_sysProjectDir.isEmpty() && isProjectCategory(category))
        writeRotated(&m_sysProjectFile, &m_sysProjectDate, m_sysProjectDir, QString(), line);
}

void LogManager::writePacketLog(const QString &proto, const QString &line)
{
    if (proto == "104")
        writeRotated(&m_packet104File, &m_packet104Date, m_packetDir, "104", line);
    else
        writeRotated(&m_packetMmsFile, &m_packetMmsDate, m_packetDir, "mms", line);
}

void LogManager::writeRotated(QFile *file, QDate *fileDate, const QString &dir,
                              const QString &proto, const QString &line)
{
    if (dir.isEmpty())
        return;
    const QDate today = QDate::currentDate();
    const QString path = dir + "/" + today.toString("yyyyMMdd")
                       + (proto.isEmpty() ? QString() : "_" + proto) + ".log";

    // 跨天：关闭旧文件，按新日期路径重开
    if (*fileDate != today) {
        file->close();
        *fileDate = today;
    }
    if (!file->isOpen()) {
        file->setFileName(path);
        file->open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text);
    }
    // 大小轮转：保留 .1/.2 两份
    if (file->isOpen() && file->size() > kMaxLogBytes) {
        file->close();
        QFile::remove(path + ".2");
        QFile::rename(path + ".1", path + ".2");
        QFile::rename(path, path + ".1");
        file->open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text);
    }
    if (file->isOpen()) {
        file->write(line.toUtf8() + "\n");
        file->flush();
    }
}
