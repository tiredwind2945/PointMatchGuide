#pragma once
#include <QtGlobal>

// Type Identification
constexpr quint8 M_SP_NA_1 = 1;    // 单点遥信
constexpr quint8 M_ME_NA_1 = 9;    // 归一化遥测
constexpr quint8 M_ME_NC_1 = 13;   // 短浮点遥测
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
