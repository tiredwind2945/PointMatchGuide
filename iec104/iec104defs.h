#pragma once
#include <QtGlobal>

// Type Identification
constexpr quint8 M_SP_NA_1 = 1;    // 单点遥信
constexpr quint8 M_ME_NA_1 = 9;    // 归一化遥测
constexpr quint8 C_SC_NA_1 = 45;   // 单点遥控
constexpr quint8 C_IC_NA_1 = 100;  // 总召
constexpr quint8 C_CS_NA_1 = 103;  // 对时

// Cause of Transmission
constexpr quint8 COT_ACT      = 6;
constexpr quint8 COT_ACT_CON  = 7;
constexpr quint8 COT_ACT_TERM = 10;
constexpr quint8 COT_SPONT    = 3;
constexpr quint8 COT_INTROGEN = 20;
