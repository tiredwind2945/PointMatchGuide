#pragma once

#include <QLoggingCategory>

namespace PointMatchGuide::Logging {

// 日志分类字符串使用 log.xxx；packet 分类只由协议层使用，报文默认走 Info 级，
// 保证发布版（Debug 默认关闭）也能记录完整报文。
Q_DECLARE_LOGGING_CATEGORY(appCategory)        // log.app        软件启动/关闭
Q_DECLARE_LOGGING_CATEGORY(projectCategory)    // log.project    工程管理
Q_DECLARE_LOGGING_CATEGORY(databaseCategory)   // log.db         SQLite 操作
Q_DECLARE_LOGGING_CATEGORY(importCategory)     // log.import     文件导入/解析
Q_DECLARE_LOGGING_CATEGORY(validationCategory) // log.validate   文件/一致性校验
Q_DECLARE_LOGGING_CATEGORY(communicationCategory) // log.comm    通信事件
Q_DECLARE_LOGGING_CATEGORY(iec104PacketCategory) // log.comm.packet.104 104 报文
Q_DECLARE_LOGGING_CATEGORY(iec103PacketCategory) // log.comm.packet.103 103 报文
Q_DECLARE_LOGGING_CATEGORY(mmsPacketCategory)    // log.comm.packet.mms MMS 报文
Q_DECLARE_LOGGING_CATEGORY(ntpPacketCategory)    // log.comm.packet.ntp SNTP/NTP 报文诊断
Q_DECLARE_LOGGING_CATEGORY(simulationCategory) // log.sim        模拟器业务层
Q_DECLARE_LOGGING_CATEGORY(pointMatchCategory) // log.ptm        自动对点
Q_DECLARE_LOGGING_CATEGORY(fileCategory)       // log.file       文件读写
Q_DECLARE_LOGGING_CATEGORY(userCategory)       // log.user       用户登录/退出
Q_DECLARE_LOGGING_CATEGORY(runtimePerformanceCategory) // log.performance.runtime
Q_DECLARE_LOGGING_CATEGORY(runtimePerformanceSummaryCategory) // log.performance.runtime.summary
Q_DECLARE_LOGGING_CATEGORY(iec61850PerformanceCategory) // log.performance.iec61850

} // namespace PointMatchGuide::Logging
