#pragma once

#include <QtGlobal>

// ====================================================================
// IEC 60870-5-103 协议常量定义（FT1.2 链路层 + ASDU 应用层）
//
// 说明：
//   - IEC103 是电力系统保护装置串行通信规约，物理层为 RS232/RS485/光纤，
//     链路层采用 FT1.2（固定帧 + 可变帧），应用层 ASDU 与 101/104 同源，
//     但差异显著：COT/公共地址均为 1 字节，信息对象采用 FUN+INF 作地址。
//   - 本文件只定义协议常量与字节布局相关 helper，不依赖任何 Qt 业务类型。
// ====================================================================

// ---- ASDU Type Identification（类型标识，TI）----
constexpr quint8 TYP_TIME_TAGGED = 1;    // 带时标的报文（时间标记报文）
constexpr quint8 TYP_TIME_SYNC   = 2;    // 时间同步
constexpr quint8 TYP_MEASURED    = 3;    // 测量值（遥测）
constexpr quint8 TYP_STATUS      = 4;    // 状态量（遥信/单点）
constexpr quint8 TYP_EVENT       = 5;    // 事件（带时标）
constexpr quint8 TYP_GENERIC_DATA = 6;   // 通用分类数据
constexpr quint8 TYP_GENERIC_CMD  = 7;   // 通用分类命令

// ---- Cause of Transmission（传送原因，COT，103 中为 1 字节）----
constexpr quint8 COT_PERIODIC          = 1;  // 周期
constexpr quint8 COT_BACKGROUND        = 2;  // 背景扫描
constexpr quint8 COT_SPONTANEOUS       = 3;  // 自发（突发）
constexpr quint8 COT_INITIALIZED       = 4;  // 初始化（总复位）
constexpr quint8 COT_REQUEST           = 5;  // 请求或被请求
constexpr quint8 COT_ACTIVATION        = 6;  // 激活
constexpr quint8 COT_ACTIVATION_CON    = 7;  // 激活确认
constexpr quint8 COT_DEACTIVATION      = 8;  // 撤销激活
constexpr quint8 COT_DEACTIVATION_CON  = 9;  // 撤销激活确认
constexpr quint8 COT_ACTIVATION_TERM   = 10; // 激活终止
constexpr quint8 COT_RETURN_REMOTE     = 11; // 远方命令返回信息
constexpr quint8 COT_RETURN_LOCAL      = 12; // 当地命令返回信息
constexpr quint8 COT_UNKNOWN_TYPE      = 44; // 未知类型标识
constexpr quint8 COT_UNKNOWN_COT       = 45; // 未知传送原因
constexpr quint8 COT_UNKNOWN_ADDR      = 46; // 未知公共地址
constexpr quint8 COT_UNKNOWN_FUN_INF   = 47; // 未知信息对象地址（FUN/INF）

// ---- FT1.2 控制域位定义 ----
// 控制域位布局（IEC 60870-5-2）：
//   bit6=PRM（主站标志，1=主站帧）；bit5=FCV；bit4-2=功能码(<<2)；
//   主站数据请求帧用 bit7=FCB（帧计数位，轮询交替翻转）；从站帧功能码直接编码于低 4 位。
constexpr quint8 CTRL_MASK_FC   = 0x1C;  // 功能码掩码（bit4-2，主站帧）
constexpr quint8 CTRL_FCB       = 0x80;  // 帧计数位（主站数据请求帧）
constexpr quint8 CTRL_FCV       = 0x20;  // 帧计数有效位
constexpr quint8 CTRL_PRM       = 0x40;  // 主站/从站标志（1=主站）

// ---- 主站→从站控制域（PRM=1）----
// 主站控制域 = 0x40(PRM) | (功能码<<2) | FCV(0x20) | FCB(0x80)。
// 注意：0x6C 既可能是 FC=11（链路状态请求，FCV=0），也可能是 FC=3（数据请求，FCV=1，FCB=0），
// 现场按数据请求处理（兼容多数装置）。
constexpr quint8 CTRL_RESET_LINK   = 0x40;  // FC=0 复位链路（FCV=0，FCB 无效）
constexpr quint8 CTRL_RESET_USER   = 0x44;  // FC=1 复位用户进程
constexpr quint8 CTRL_TEST_LINK    = 0x48;  // FC=2 链路测试
constexpr quint8 CTRL_REQ_DATA_0   = 0x4C;  // FC=3 数据请求（FCV=0，FCB=0）
constexpr quint8 CTRL_REQ_DATA_1   = 0xAC;  // FC=3 数据请求（FCV=0，FCB=1）
constexpr quint8 CTRL_REQ_DATA_V0  = 0x6C;  // FC=3 数据请求（FCV=1，FCB=0，与 FC=11 同字节）
constexpr quint8 CTRL_REQ_RESP_0   = 0x50;  // FC=4 数据请求（要求回答，FCB=0）
constexpr quint8 CTRL_REQ_RESP_1   = 0xB0;  // FC=4 数据请求（要求回答，FCB=1）
constexpr quint8 CTRL_REQ_RESP_V0  = 0x70;  // FC=4 数据请求（要求回答，FCV=1，FCB=0）
constexpr quint8 CTRL_RESET_FCB    = 0x64;  // FC=9 复位 FCB
constexpr quint8 CTRL_REQ_STATUS   = 0x6C;  // FC=11 链路状态请求

// ---- 从站→主站控制域（PRM=0）----
constexpr quint8 CTRL_ACK          = 0x00;  // FC=0 确认（无数据）
constexpr quint8 CTRL_LINK_CONFIRM = 0x04;  // FC=1 链路确认
constexpr quint8 CTRL_DATA         = 0x08;  // FC=8 数据
constexpr quint8 CTRL_NO_DATA      = 0x09;  // FC=9 无数据
constexpr quint8 CTRL_LINK_STATUS  = 0x0B;  // FC=11 链路状态
constexpr quint8 CTRL_UNSOLICITED  = 0x0D;  // FC=13 自发帧

// ---- FT1.2 帧起始/结束字符 ----
constexpr quint8 FRAME_START_FIXED    = 0x10;  // 固定帧起始
constexpr quint8 FRAME_START_VARIABLE = 0x68;  // 可变帧起始（前后各一个）
constexpr quint8 FRAME_END            = 0x16;  // 帧结束

// ---- 标准功能类型（FUN）----
// 测量/状态/事件的具体 FUN/INF 由各装置点表决定（见 iec103_point 表），
// 以下为规约约定的系统/通用/通用分类固定取值。
constexpr quint8 FUN_SYSTEM       = 240;  // 系统功能（总复位/总召唤/对时/测试/链路复位）
constexpr quint8 FUN_GENERAL      = 241;  // 通用功能（读事件/读测量/读状态/读通用分类）
constexpr quint8 FUN_GENERIC      = 254;  // 通用分类（数据/命令）
constexpr quint8 FUN_GENERIC_APP  = 255;  // 通用分类（装置专用）

// ---- 系统功能 INF（FUN=240）----
constexpr quint8 INF_SYS_INIT     = 0;    // 初始化（总复位）
constexpr quint8 INF_SYS_GI       = 1;    // 总召唤（GI）
constexpr quint8 INF_SYS_CLOCK    = 2;    // 时钟同步
constexpr quint8 INF_SYS_TEST     = 3;    // 测试
constexpr quint8 INF_SYS_LINK_RESET = 4;  // 链路复位
constexpr quint8 INF_SYS_RESET_PROC = 5;  // 复位进程

// ---- 通用功能 INF（FUN=241）----
constexpr quint8 INF_GEN_EVENTS   = 0;    // 读事件缓冲区
constexpr quint8 INF_GEN_MEASURE  = 1;    // 读测量值
constexpr quint8 INF_GEN_STATUS   = 2;    // 读状态量
constexpr quint8 INF_GEN_GENERIC  = 3;    // 读通用分类数据

// ---- 通用分类数据典型类型（TYP，GIN 数据描述字节）----
constexpr quint8 GEN_TYP_NVA      = 1;    // 归一化值（2 字节，有符号）
constexpr quint8 GEN_TYP_SCALED   = 2;    // 标度化值（2 字节，有符号）
constexpr quint8 GEN_TYP_FLOAT    = 3;    // IEEE754 短浮点（4 字节）
constexpr quint8 GEN_TYP_ASCII    = 4;    // ASCII 字符串（1 字节长度 + 字符）
constexpr quint8 GEN_TYP_INT32    = 5;    // 32 位有符号整数（4 字节，小端）
constexpr quint8 GEN_TYP_UINT32   = 6;    // 32 位无符号整数（4 字节，小端）
constexpr quint8 GEN_TYP_STATUS   = 7;    // 单点状态（1 字节）

/// IEC103 信息对象数据类型（与 ASDU TypeID 对应，供点模型 type 字段映射）
namespace Iec103ObjectType {
constexpr int Unknown      = 0;   // 未知
constexpr int Message      = 1;   // 报文（Type 1）
constexpr int TimeSync     = 2;   // 时间同步（Type 2）
constexpr int Measured     = 3;   // 测量值（Type 3）
constexpr int Status       = 4;   // 状态量（Type 4）
constexpr int Event        = 5;   // 事件（Type 5）
constexpr int GenericData  = 6;   // 通用分类数据（Type 6）
constexpr int GenericCmd   = 7;   // 通用分类命令（Type 7）
}

/// 构造主站数据请求控制域（FC=3，轮询时 FCB 交替翻转：0x4C / 0xAC）
constexpr quint8 masterRequestData(bool fcb)
{
    return fcb ? CTRL_REQ_DATA_1 : CTRL_REQ_DATA_0;
}

/// 解析控制域的功能码（返回 0-7）
constexpr int controlFunctionCode(quint8 ctrl)
{
    return (ctrl & CTRL_MASK_FC) >> 2;
}

/// 控制域是否为主站发来（PRM=1）
constexpr bool controlFromMaster(quint8 ctrl)
{
    return (ctrl & CTRL_PRM) != 0;
}
