#pragma once

namespace Ui { class MainWindow; }

struct BackendVerifyView;
struct ChannelConfigView;
struct ImportView;
struct MasterStationPointMatchView;
struct NetworkConfigView;
struct PointMatchStatusView;
struct ReportPageView;
struct SequenceForwardingView;
struct Simu104View;
struct Simu61850View;
struct StationRemoteCheckView;
struct ValidationView;

/// 把 uic 生成的主窗口成员转换为各 Controller 的最小 View。
/// 只有 App 组装层允许感知 Ui::MainWindow。
namespace MainWindowControllerBindings {
Simu104View simu104(Ui::MainWindow &ui);
Simu61850View simu61850(Ui::MainWindow &ui);
ImportView importPage(Ui::MainWindow &ui);
ValidationView validation(Ui::MainWindow &ui);
NetworkConfigView networkConfig(Ui::MainWindow &ui);
ChannelConfigView channelConfig(Ui::MainWindow &ui);
PointMatchStatusView pointMatchStatus(Ui::MainWindow &ui);
StationRemoteCheckView stationRemoteCheck(Ui::MainWindow &ui);
MasterStationPointMatchView masterStationPointMatch(Ui::MainWindow &ui);
SequenceForwardingView sequenceForwarding(Ui::MainWindow &ui);
BackendVerifyView backendVerify(Ui::MainWindow &ui);
ReportPageView reportPage(Ui::MainWindow &ui);
} // namespace MainWindowControllerBindings
