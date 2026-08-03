#pragma once

#include <QVector>
#include "goose_types.h"
#include "parser/scdparser.h"

/// 将 SCD 解析结果（GSEControl + Communication/GSE）合并为 GOOSE 发布通道列表。
///
/// 匹配键为 (iedName, ldInst, cbName)；来自 Communication/GSE 的 MAC、APPID、
/// VLAN、MinTime/MaxTime 与 GSEControl 的 datSet/confRev/refs 合并到通道。
/// SCD 缺少 Communication/GSE 配置时按索引回退默认组播 MAC 与 APPID。
QVector<GooseChannel> buildGooseChannels(const QVector<GseControl> &gcb,
                                         const CommunicationInfo &comm,
                                         QString *errMsg);
