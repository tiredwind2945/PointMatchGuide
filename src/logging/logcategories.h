#pragma once

#include <QLoggingCategory>

// 日志分类（与 docs/架构/log_design.md 对齐）
// 命名约定：log.xxx；packet 分类只由协议层使用，报文默认走 Info 级，
// 保证发布版（Debug 默认关闭）也能记录完整报文。
Q_DECLARE_LOGGING_CATEGORY(logApp)        // log.app        软件启动/关闭
Q_DECLARE_LOGGING_CATEGORY(logProject)    // log.project    工程管理
Q_DECLARE_LOGGING_CATEGORY(logDb)         // log.db         SQLite 操作
Q_DECLARE_LOGGING_CATEGORY(logImport)     // log.import     文件导入/解析
Q_DECLARE_LOGGING_CATEGORY(logValidate)   // log.validate   文件/一致性校验
Q_DECLARE_LOGGING_CATEGORY(logComm)       // log.comm       通信事件
Q_DECLARE_LOGGING_CATEGORY(logCommPacket104) // log.comm.packet.104 104 报文
Q_DECLARE_LOGGING_CATEGORY(logCommPacket103) // log.comm.packet.103 103 报文
Q_DECLARE_LOGGING_CATEGORY(logCommPacketMms) // log.comm.packet.mms MMS 报文
Q_DECLARE_LOGGING_CATEGORY(logCommPacketNtp) // log.comm.packet.ntp SNTP/NTP 报文诊断
Q_DECLARE_LOGGING_CATEGORY(logSim)        // log.sim        模拟器业务层
Q_DECLARE_LOGGING_CATEGORY(logPtm)        // log.ptm        自动对点
Q_DECLARE_LOGGING_CATEGORY(logFile)       // log.file       文件读写
Q_DECLARE_LOGGING_CATEGORY(logUser)       // log.user       用户登录/退出
Q_DECLARE_LOGGING_CATEGORY(logPerformanceRuntime) // log.performance.runtime 进程与主线程
Q_DECLARE_LOGGING_CATEGORY(logPerformanceRuntimeSummary) // log.performance.runtime.summary 全局周期汇总
Q_DECLARE_LOGGING_CATEGORY(logPerformance61850)   // log.performance.iec61850 服务端性能
