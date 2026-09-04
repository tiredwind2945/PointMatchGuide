#pragma once

#include <QObject>
#include <QDateTime>
#include <QDate>
#include <QQueue>
#include <QTimer>
#include <QString>
#include <QVector>
#include "asynclogwriter.h"

/// 日志管理器（Logger 核心，无 UI 依赖）
///
/// 职责：安装全局 Qt 消息处理器，按分类分流（系统/工程/通信报文/性能），
/// 格式化落盘（按天 + 按大小轮转），并向日志窗口发信号。
/// 不使用单例：实例由 MainWindow 持有，install() 注册到全局 handler。
class LogManager : public QObject
{
    Q_OBJECT
public:
    /// 一条系统日志（供日志窗口打开时回填历史）
    struct LogEntry {
        QDateTime time;
        int level = 0;      // 0=Debug 1=Info 2=Warning 3=Error
        QString category;
        QString text;
    };

    explicit LogManager(QObject *parent = nullptr);
    explicit LogManager(AsyncLogWriter::Sink sink, QObject *parent = nullptr);
    LogManager(AsyncLogWriter::Sink sink, AsyncLogWriter::Sink performanceSink,
               QObject *parent = nullptr);
    ~LogManager() override;

    /// 安装全局消息处理器（重复调用安全；析构自动卸载）
    void install();
    /// 卸载处理器并关闭所有日志文件
    void uninstall();

    /// 设置当前工程目录（打开工程时传入，关闭工程传空）
    void setProjectDir(const QString &dir);

    /// 加载 logging.ini 的 [rules] 段并应用到 QLoggingCategory 规则
    void loadRules(const QString &iniPath);

    /// 最近 N 条系统日志（会话内缓冲；日志窗口打开时用此回填，避免只显示打开后的消息）
    QVector<LogEntry> recentMessages(int maxCount = 2000) const;

signals:
    /// 系统日志消息（通信报文不发出此信号，避免刷屏）
    void messageLogged(const QDateTime &time, int level,
                       const QString &category, const QString &text);

private:
    friend void logMessageHandler(QtMsgType type,
                                  const QMessageLogContext &ctx, const QString &msg);
    void handleMessage(QtMsgType type, const QString &category, const QString &msg);
    void flushNotifications();

    QString m_globalSystemDir;
    QString m_globalPacketDir;
    QString m_globalPerformanceDir;
    QString m_sysProjectDir;    // 空表示无工程
    QString m_packetDir;        // 空或工程通信目录
    QString m_performanceProjectDir; // 空表示无工程
    /// 会话内最近日志环形缓冲（在 g_mutex 保护下读写）
    QQueue<LogEntry> m_recent;
    QQueue<LogEntry> m_notifications;
    QTimer m_notificationTimer;
    AsyncLogWriter::Sink m_sink;
    AsyncLogWriter::Sink m_performanceSink;
    std::shared_ptr<AsyncLogWriter> m_writer;
    /// 性能诊断不能与海量报文共享待写队列，否则最需要时可能被报文淘汰。
    std::shared_ptr<AsyncLogWriter> m_performanceWriter;
    quint64 m_reportedDrops = 0;
    quint64 m_reportedPerformanceDrops = 0;
    bool m_installed = false;
};
