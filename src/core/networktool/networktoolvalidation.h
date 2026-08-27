#pragma once
#include <QString>
namespace NetworkTool {
/// 校验 IPv4 或域名，避免将任意文本交给系统命令。
bool isValidTarget(const QString &target);
/// 生成场景抓包过滤建议。
QString captureFilter(const QString &target, quint16 port);
} // namespace NetworkTool
