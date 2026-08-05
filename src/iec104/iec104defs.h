#pragma once
#include <QtGlobal>

// Type Identification
// 说明：13 在本工具与南瑞系装置的现场约定中用作“不带时标的短浮点遥测”
//      （与标准 IEC 60870-5-101 中 13=M_ME_NE_1“带时标”不同，现场已互通）；
//      严格标准类型 12/34/35/36 一并按标准定义提供解析支持。
constexpr quint8 M_SP_NA_1 = 1;    // 单点遥信（无时标）
constexpr quint8 M_DP_NA_1 = 3;    // 双点遥信（断路器/刀闸位置，无时标）
constexpr quint8 M_ME_NA_1 = 9;    // 归一化遥测（无品质，NVA=2 字节）
constexpr quint8 M_ME_NB_1 = 10;   // 归一化遥测（带品质）
constexpr quint8 M_ME_ND_1 = 12;   // 短浮点遥测（带品质，标准定义）
constexpr quint8 M_ME_NC_1 = 13;   // 短浮点遥测（现场互通约定，float+QDS）
constexpr quint8 M_SP_TB_1 = 30;   // 单点遥信（带时标 CP56Time2a）
constexpr quint8 M_DP_TB_1 = 31;   // 双点遥信（带时标 CP56Time2a）
constexpr quint8 M_ME_TD_1 = 34;   // 归一化遥测（带时标 CP56Time2a）
constexpr quint8 M_ME_TE_1 = 35;   // 标度化遥测（带时标 CP56Time2a）
constexpr quint8 M_ME_TF_1 = 36;   // 短浮点遥测（带时标 CP56Time2a）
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
