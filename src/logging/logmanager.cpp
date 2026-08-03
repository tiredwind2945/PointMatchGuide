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
QMutex g_mutex;                   // 消息处理器多线程安全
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
    QMutexLocker locker(&g_mutex);
    if (!g_logger) {
        // 未安装时退回标准错误输出，避免静默丢失
        fprintf(stderr, "%s\n", msg.toLocal8Bit().constData());
        return;
    }
    g_logger->handleMessage(type, ctx.category, msg);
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
    if (m_installed)
        return;

    // 全局日志目录（系统日志 + 通信报文兜底）
    const QString base = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    m_globalSystemDir = base + "/logs/system";
    m_globalPacketDir = base + "/logs/communication";
    QDir().mkpath(m_globalSystemDir);
    QDir().mkpath(m_globalPacketDir);

    // 发布版默认关闭 Debug（未显式配置 QT_LOGGING_RULES 时）；
    // 报文分类走 Info 级，不受此规则影响
#ifndef QT_DEBUG
    if (qEnvironmentVariableIsEmpty("QT_LOGGING_RULES"))
        QLoggingCategory::setFilterRules("log.*.debug=false");
#endif

    g_logger = this;
    qInstallMessageHandler(logMessageHandler);
    m_installed = true;
}

void LogManager::uninstall()
{
    if (m_installed) {
        qInstallMessageHandler(nullptr);
        g_logger = nullptr;
        m_installed = false;
    }
    m_sysGlobalFile.close();
    m_sysProjectFile.close();
    m_packet104File.close();
    m_packetMmsFile.close();
}

void LogManager::setProjectDir(const QString &dir)
{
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
    if (!rules.isEmpty())
        QLoggingCategory::setFilterRules(rules.join('\n'));
}

void LogManager::handleMessage(QtMsgType type, const QString &category, const QString &msg)
{
    // 通信报文：独立文件，不进系统日志，不刷普通日志窗口
    if (category == "log.comm.packet.104" || category == "log.comm.packet.mms") {
        const QString proto = category.endsWith("104") ? "104" : "mms";
        writePacketLog(proto, msg);
        return;
    }

    const int level = levelOf(type);
    const QDateTime now = QDateTime::currentDateTime();
    const QString line = now.toString("yyyy-MM-dd HH:mm:ss.zzz") + " "
                       + QString::fromLatin1(levelNameOf(type)) + " "
                       + category + " " + msg;
    writeSystemLog(level, category, line);

    // 写入会话内缓冲（此处已处于 g_mutex 保护下），供日志窗口回填历史
    if (m_recent.size() >= kRecentLogLimit)
        m_recent.remove(0);
    m_recent.append({now, level, category, msg});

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
