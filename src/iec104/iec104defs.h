#pragma once
#include <QtGlobal>

// Type Identification
constexpr quint8 M_SP_NA_1 = 1;    // 单点遥信
constexpr quint8 M_SP_TB_1 = 3;    // 单点遥信（带时标 CP56Time2a）
constexpr quint8 M_ME_NA_1 = 9;    // 归一化遥测
constexpr quint8 M_ME_NB_1 = 10;   // 归一化遥测（带品质）
constexpr quint8 M_ME_NC_1 = 13;   // 短浮点遥测（发送保持原值，现场已互通）
constexpr quint8 M_ME_TD_1 = 12;   // 归一化遥测（带时标）
constexpr quint8 M_ME_TE_1 = 13;   // 短浮点遥测（带时标，标准定义，与发送类型同号）
constexpr quint8 M_ME_TF_1 = 14;   // 短浮点遥测（带时标+品质）
constexpr quint8 C_SC_NA_1 = 45;   // 单点遥控
constexpr quint8 C_SE_NC_1 = 50;   // 短浮点设定命令（遥调）
constexpr quint8 C_IC_NA_1 = 100;  // 总召
constexpr quint8 C_CS_NA_1 = 103;  // 对时

// Cause of Transmission
constexpr quint8 COT_ACT      = 6;
constexpr quint8 COT_ACT_CON  = 7;
constexpr quint8 COT_DEACT    = 8;
constexpr quint8 COT_ACT_TERM = 10;
constexpr quint8 COT_SPONT    = 3;
constexpr quint8 COT_INTROGEN = 20;

// U帧控制字
constexpr quint8 U_STARTDT_ACT = 0x07;
constexpr quint8 U_STARTDT_CON = 0x0B;
constexpr quint8 U_STOPDT_ACT  = 0x13;
constexpr quint8 U_STOPDT_CON  = 0x23;
constexpr quint8 U_TESTFR_ACT  = 0x43;
constexpr quint8 U_TESTFR_CON  = 0x83;
