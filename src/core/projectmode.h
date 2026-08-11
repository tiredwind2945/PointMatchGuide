#pragma once

#include <QString>

/// 厂站端对点工作模式（按《主厂站自动化信息智能对点解决方案》划分）
///
/// 模式作为工程属性保存于工程目录 project_info.ini 的 Info/mode，
/// 打开工程时自动恢复；模式只驱动界面显隐（页面/通道），不做数据隔离。
namespace ProjectMode {

/// 站内远动校核（默认）：单机闭环全功能（主站模拟+装置模拟+自动对点+后台验证）
constexpr const char *kStation = "station";
/// 模拟主站对点（预验收）：隐藏“后台验证”页与后台 C 网通道
constexpr const char *kMasterSim = "master_sim";
/// 主厂站自动对点（正式验收）：全功能
constexpr const char *kFormal = "formal";

/// 模式显示名（界面展示用）
QString displayName(const QString &mode);
/// 模式说明（下拉 tooltip / 选择对话框说明）
QString description(const QString &mode);
/// 默认模式（站内远动校核）
QString defaultMode();

}  // namespace ProjectMode
