#include "iec104triage.h"

#include <QCoreApplication>

namespace Iec104Triage {
namespace {

constexpr qint64 interrogationSilenceMs = 15000;
/// 装置时标与本机时间的差值超过此阈值时提示核对。
constexpr qint64 staleTimestampThresholdMs = 5 * 60 * 1000;
/// 总召完成后观察自发上送的时间窗。
constexpr qint64 spontaneousWindowMs = 60 * 1000;
/// 限定于最近收到的数据，避免使用过期样本给出当前提示。
constexpr qint64 dataFlowFreshnessMs = 2 * 60 * 1000;

QString tr(const char *text)
{
    return QCoreApplication::translate("Iec104Triage", text);
}

QString durationText(qint64 milliseconds)
{
    if (milliseconds < 0)
        return {};
    if (milliseconds < 1000)
        return tr("%1 毫秒").arg(milliseconds);
    return tr("%1 秒").arg(QString::number(double(milliseconds) / 1000.0, 'f', 1));
}

QVector<Step> makeSteps(int failedIndex, const QString &failedText,
                        int doneCount, const QStringList &texts)
{
    QVector<Step> steps;
    steps.reserve(5);
    for (int index = 0; index < 5; ++index) {
        Step step;
        if (index == failedIndex) {
            step.state = StepState::Failed;
            step.text = failedText;
        } else if (index < doneCount) {
            step.state = StepState::Done;
            step.text = texts.value(index, QStringLiteral("—"));
        } else {
            step.state = StepState::Skipped;
            step.text = texts.value(index, QStringLiteral("—"));
        }
        steps.append(step);
    }
    return steps;
}

QVector<Step> pendingSteps(int runningIndex, const QString &runningText,
                           const QStringList &doneTexts = {})
{
    QVector<Step> steps;
    steps.reserve(5);
    for (int index = 0; index < 5; ++index) {
        Step step;
        if (index < runningIndex) {
            step.state = StepState::Done;
            step.text = doneTexts.value(index, QStringLiteral("—"));
        } else if (index == runningIndex) {
            step.state = StepState::Running;
            step.text = runningText;
        } else {
            step.state = StepState::Skipped;
            step.text = QStringLiteral("—");
        }
        steps.append(step);
    }
    return steps;
}

Verdict connectionFailed(const Input &input)
{
    Verdict verdict;
    verdict.sceneKey = QStringLiteral("connection-failed");
    verdict.severity = Severity::Critical;
    verdict.where = tr("连接未完成 · 阶段待确认");
    verdict.headline = tr("连接尝试失败，无法确认失败阶段");
    verdict.reason = tr("本次尝试收到 %1 个 104 帧，未进入 STARTDT 已确认状态。")
                         .arg(input.attemptReceivedFrames);
    if (input.attemptDurationMs >= 0)
        verdict.reason += tr(" 尝试耗时 %1。").arg(durationText(input.attemptDurationMs));
    if (!input.lastError.isEmpty())
        verdict.reason += tr(" 错误信息：%1").arg(input.lastError);
    verdict.actions = {tr("核对当前配置的目标地址、端口、本地网卡和装置监听状态。"),
                       tr("查看通信日志，并结合两端抓包确认 TCP 和 STARTDT 的实际进度。")};
    verdict.excluded = {{tr("连接尝试失败"), false}};
    verdict.steps = makeSteps(-1, {}, 0, {tr("待确认"), tr("待确认")});
    verdict.boundary = tr("本方缺少可区分 TCP 与 STARTDT 阶段的结构化证据；耗时和帧数不能确定失败原因。");
    return verdict;
}

Verdict tcpRefused(const Input &input)
{
    Verdict verdict = connectionFailed(input);
    verdict.sceneKey = QStringLiteral("tcp-refused");
    verdict.headline = tr("无法确认连接是否被拒绝");
    return verdict;
}

Verdict tcpTimeout(const Input &input)
{
    Verdict verdict = connectionFailed(input);
    verdict.sceneKey = QStringLiteral("tcp-timeout");
    verdict.headline = tr("无法确认 TCP 连接是否超时");
    return verdict;
}

Verdict startdt(const Input &input)
{
    Verdict verdict = connectionFailed(input);
    verdict.sceneKey = QStringLiteral("startdt");
    if (!input.tcpOpened) {
        verdict.headline = tr("无法确认连接是否停在 STARTDT 阶段");
        return verdict;
    }
    verdict.where = tr("TCP 已建立 · STARTDT 尚未确认");
    verdict.headline = tr("TCP 已建立，但未观察到 STARTDT 确认");
    verdict.reason = tr("本次连接尝试观察到 TCP 建立，结束前未进入 STARTDT 已确认状态。");
    if (!input.lastError.isEmpty())
        verdict.reason += tr(" 错误信息：%1").arg(input.lastError);
    verdict.actions = {tr("核对目标地址和端口，并查看本端通信日志。"),
                       tr("请对端核查是否收到 STARTDT，必要时结合两端抓包。")};
    verdict.excluded = {{tr("TCP 曾建立"), true}, {tr("未观察到 STARTDT 确认"), false}};
    verdict.steps = makeSteps(1, tr("未观察到确认"), 1, {tr("已建立")});
    verdict.boundary = tr("本方未观察到确认不能证明对端没有收到请求或没有发送响应。");
    return verdict;
}

Verdict giNone(const Input &input)
{
    Verdict verdict;
    verdict.sceneKey = QStringLiteral("gi-none");
    verdict.severity = Severity::Warning;
    verdict.where = tr("总召 · 等待或失败");
    if (input.interrogationConfirmation == InterrogationConfirmation::Negative) {
        verdict.headline = tr("观察到本次总召的激活否定确认");
        verdict.reason = tr("收到与本次总召请求关联的激活否定确认；拒绝原因需要对照装置侧记录。");
        verdict.steps = makeSteps(3, tr("激活被否定"), 3,
                                  {tr("已建立"), tr("已确认"), tr("已提交")});
    } else if (input.interrogationFailed) {
        verdict.headline = tr("总召未成功，原因待确认");
        verdict.reason = tr("总召请求返回了失败结果，当前证据不能确认是否收到否定确认。");
        if (!input.lastError.isEmpty())
            verdict.reason += tr(" 错误信息：%1").arg(input.lastError);
        verdict.steps = makeSteps(3, tr("失败"), 3,
                                  {tr("已建立"), tr("已确认"), tr("已发出")});
    } else {
        verdict.headline = tr("总召仍在进行，观察窗口内尚未收到数据");
        verdict.reason = tr("总召已等待 %1，当前总召观察窗口尚未收到业务数据。")
                             .arg(durationText(input.interrogationElapsedMs));
        verdict.steps = pendingSteps(3, tr("等待中"),
                                     {tr("已建立"), tr("已确认"), tr("已发出")});
    }
    verdict.actions = {tr("核对公共地址、装置通道与总召配置，并查看本次总召关联日志。"),
                       tr("需要确认对端是否收到请求时，请对端核查日志或抓包。")};
    verdict.excluded = {{tr("TCP / STARTDT 已建立"), true}};
    if (input.interrogationConfirmation == InterrogationConfirmation::Positive)
        verdict.reason += tr(" 已观察到本次请求的激活肯定确认。");
    verdict.boundary = tr("未收到过程数据不能证明没有激活确认；未观察到响应也不能证明对端未收到请求。");
    return verdict;
}

Verdict giAborted(const Input &input)
{
    Verdict verdict;
    verdict.sceneKey = QStringLiteral("gi-aborted");
    verdict.severity = Severity::Warning;
    verdict.where = tr("总召 · 请求超时");
    verdict.headline = tr("总召请求超时，未观察到完成结果");
    verdict.reason = tr("总召观察窗口收到 %1 个不同点，随后请求超时。")
                         .arg(input.giReceivedPoints);
    if (!input.lastError.isEmpty())
        verdict.reason += tr(" 错误信息：%1").arg(input.lastError);
    if (input.interrogationConfirmation == InterrogationConfirmation::Positive)
        verdict.reason += tr(" 已观察到本次请求的激活肯定确认。");
    else if (input.interrogationConfirmation == InterrogationConfirmation::Negative)
        verdict.reason += tr(" 已观察到本次请求的激活否定确认。");
    verdict.actions = {tr("查看本次总召关联日志，核对装置侧总召配置及超时参数。"),
                       tr("检查期间是否发生断链，并请对端核查请求和响应记录。")};
    verdict.excluded = {{tr("总召请求超时"), false}};
    verdict.steps = makeSteps(3, tr("超时"), 3,
                              {tr("已建立"), tr("已确认"), tr("已发出")});
    verdict.boundary = tr("本方超时不能证明对端未完成或未发送响应。");
    return verdict;
}

Verdict heartbeat(const Input &input)
{
    Verdict verdict;
    verdict.sceneKey = QStringLiteral("heartbeat");
    verdict.severity = Severity::Warning;
    verdict.where = tr("业务数据 · 尚未观察到");
    verdict.headline = tr("已连接，本次会话尚未收到业务数据");
    verdict.reason = tr("已观察到 STARTDT 确认；当前没有业务数据，不足以判断链路测试或装置采集状态。");
    verdict.actions = {tr("查看当前业务流程的收发日志，核对装置上送和公共地址配置。")};
    verdict.excluded = {{tr("STARTDT 已确认"), true}, {tr("尚未收到业务数据"), false}};
    verdict.steps = makeSteps(-1, {}, 2,
                              {tr("已建立"), tr("已确认"),
                               input.interrogationCompleted ? tr("已完成") : tr("未确认"),
                               input.interrogationCompleted ? tr("已完成") : tr("未确认"),
                               tr("尚未收到")});
    if (input.interrogationCompleted) {
        verdict.steps[2].state = StepState::Done;
        verdict.steps[3].state = StepState::Done;
    }
    verdict.boundary = tr("没有业务数据可能符合站点当前状态，不能据此认定故障或心跳正常。");
    return verdict;
}

Verdict dropLoop(const Input &input)
{
    Verdict verdict;
    verdict.sceneKey = QStringLiteral("drop-loop");
    verdict.severity = Severity::Warning;
    verdict.where = tr("连接组历史 · 反复断链");
    verdict.headline = tr("本连接组此前断开 %1 次").arg(input.disconnectCount);
    verdict.reason = tr("已建立的连接曾多次中断；断链次数不能说明原因或总召是否完成。");
    verdict.actions = {tr("核对两侧超时参数和连接配置，并查看每次断链前后的日志。"),
                       tr("需要区分对端关闭和链路中断时，请两端同时抓包。")};
    verdict.excluded = {{tr("曾发生多次断链"), false}};
    verdict.steps = makeSteps(-1, {}, 0, {});
    verdict.boundary = tr("历史断链不代表当前连接状态；原因需结合两端日志或抓包确认。");
    return verdict;
}

Verdict giPartial(const Input &input)
{
    Verdict verdict;
    verdict.sceneKey = QStringLiteral("gi-partial");
    verdict.severity = Severity::Warning;
    verdict.where = tr("总召观察窗口 · 与本地点表比较");
    verdict.headline = tr("本地点表中有 %1 个点未在观察窗口收到").arg(input.giMissingPoints);
    verdict.reason = tr("总召已完成，观察窗口收到 %1 个不同点；本地点表中有 %2 个可比较点。")
                         .arg(input.giReceivedPoints).arg(input.giDefinedPoints);
    if (!input.giMissingExamples.isEmpty())
        verdict.reason += tr(" 缺失示例（最多 3 个）：%1。")
                              .arg(input.giMissingExamples.mid(0, 3).join(QStringLiteral("、")));
    verdict.actions = {tr("将缺失示例和本地点表与装置实际配置、地址规划逐项核对。"),
                       tr("查看本次总召关联日志，必要时与装置侧记录比对。")};
    verdict.excluded = {{tr("总召已完成"), true}, {tr("存在本地点表比较基准"), true},
                        {tr("部分点未观察到"), false}};
    verdict.steps = makeSteps(-1, {}, 4,
                              {tr("已建立"), tr("已确认"), tr("已发出"),
                               tr("已完成"), tr("部分点未观察到")});
    verdict.boundary = tr("窗口也包含同期自发数据；本地点表可能与装置配置不同，不能据此判断丢帧或定责。");
    return verdict;
}

Verdict allInvalid(const Input &input)
{
    Verdict verdict;
    verdict.sceneKey = QStringLiteral("all-invalid");
    verdict.severity = Severity::Warning;
    verdict.where = tr("总召观察窗口 · 质量码");
    verdict.headline = tr("观察窗口中的样本质量码均非零");
    verdict.reason = tr("观察窗口收到 %1 个不同点；%2 条样本质量码非零，零质量码样本为 0。")
                         .arg(input.giReceivedPoints).arg(input.giInvalidQuality);
    verdict.actions = {tr("在数据表查看各点具体质量位，并与装置侧状态核对。"),
                       tr("必要时重新总召并对照装置日志。")};
    verdict.excluded = {{tr("总召已完成"), true}, {tr("存在非零质量码"), false}};
    verdict.steps = makeSteps(-1, {}, 4,
                              {tr("已建立"), tr("已确认"), tr("已发出"), tr("已完成"), tr("需核对质量位")});
    verdict.boundary = tr("非零质量码可能表示不同质量位，不能一概解释为无效或推断装置采集状态。");
    return verdict;
}

Verdict staleTimestamp(const Input &input)
{
    Verdict verdict;
    verdict.sceneKey = QStringLiteral("stale-data");
    verdict.severity = Severity::Warning;
    verdict.where = tr("数据核对 · 装置时标");
    verdict.headline = tr("最近收到的装置时标落后本机时间 %1").arg(durationText(input.lastTimestampAgeMs));
    verdict.reason = tr("最近收到的业务数据携带了较早的装置时标。时标可能与事件发生时间、设备时钟或时区有关，单条数据不能证明数据未刷新。");
    verdict.actions = {tr("对照设备时钟、时区和数据时标含义，观察同一点后续时标变化。")};
    verdict.excluded = {{tr("装置提供时标"), true}, {tr("时标早于本机时间"), false}};
    verdict.steps = makeSteps(-1, {}, 2, {tr("已建立"), tr("已确认"), {}, {}, tr("时标待核对")});
    verdict.boundary = tr("该比较依赖本机时钟，不能据此判断装置采集是否停止。");
    return verdict;
}

Verdict noSpontaneous(const Input &input)
{
    Verdict verdict;
    verdict.sceneKey = QStringLiteral("no-spontaneous");
    verdict.severity = Severity::Ok;
    verdict.where = tr("总召之后 · 自发上送观察");
    verdict.headline = tr("总召后 %1 内未收到自发数据").arg(durationText(input.giCompletedAgeMs));
    verdict.reason = tr("观察窗口没有收到 COT 3 自发数据；当前证据不能确认期间是否发生过变位。");
    verdict.actions = {tr("先核查现场变位记录及装置上送配置；如需模拟测试，按现场授权流程操作。"),
                       tr("结合两端日志或抓包核对已发生的变位是否上送。")};
    verdict.excluded = {{tr("总召已完成"), true}, {tr("观察窗口未收到自发数据"), false}};
    verdict.steps = makeSteps(-1, {}, 4,
                              {tr("已建立"), tr("已确认"), tr("已发出"), tr("已完成"), tr("未观察到自发数据")});
    verdict.boundary = tr("未收到自发数据不代表装置发生了变位，也不代表对端未发送。");
    return verdict;
}

Verdict idle()
{
    Verdict verdict;
    verdict.sceneKey = QStringLiteral("idle");
    verdict.severity = Severity::Ok;
    verdict.where = tr("尚未开始排查");
    verdict.headline = tr("还没有连接，没有可判定的通信过程");
    verdict.reason = tr("点「连接」后这里展示可观察到的状态、证据与下一步操作。"
                        "未连接时不会把“没有报文”当成异常。");
    // 未连接时没有任何步骤在执行：全部按"未开始"呈现，
    // 不能把第一步标成 running（界面会画成"正在建立连接"）。
    verdict.steps = makeSteps(-1, {}, 0, {tr("未开始")});
    verdict.boundary = tr("未发起连接时不下任何通信结论。");
    return verdict;
}

/// 用户主动断开或取消连接：会话正常结束，不能给出任何失败结论。
Verdict manualDisconnect()
{
    Verdict verdict;
    verdict.sceneKey = QStringLiteral("manual-disconnect");
    verdict.severity = Severity::Ok;
    verdict.where = tr("本次会话已结束");
    verdict.headline = tr("连接由你手动断开或取消，不做失败判定");
    verdict.reason = tr("上一次会话由用户主动结束；重新连接后这里会展示当前可观察到的状态。");
    verdict.actions = {tr("需要继续排查时从通道页面重新连接，按当前业务流程观察收发和排查结论。")};
    verdict.steps = makeSteps(-1, {}, 0, {});
    verdict.boundary = tr("主动断开不构成故障证据；该会话的收发记录仍保留在通信日志里。");
    return verdict;
}

/// 会话曾经建立、之后断开：这是掉线，不是"连接尝试失败"。
/// 反复掉线由 drop-loop 覆盖，这里只解释第一次中断。
Verdict linkLost()
{
    Verdict verdict;
    verdict.sceneKey = QStringLiteral("link-lost");
    verdict.severity = Severity::Warning;
    verdict.where = tr("连接中断（不落在单一步骤）");
    verdict.headline = tr("已建立的连接断开了");
    verdict.reason = tr("本次会话已经连上并进入数据传输，随后连接被断开。"
                        "断链本身不能说明原因：可能是对端关闭、网络中断，"
                        "也可能是两侧超时参数不一致导致对端回收。");
    verdict.actions = {tr("查看断链前后的通信日志，必要时通过两端抓包核对 FIN/RST 和确认情况。"),
                       tr("核对两侧 t1/t2/t3 与 k/w 等配置。"),
                       tr("需要恢复连接时从通道页面重新连接；反复断开再按“连上又断”排查。")};
    verdict.excluded = {{tr("TCP 曾建立"), true},
                        {tr("STARTDT 曾确认"), true},
                        {tr("会话已中断"), false}};
    verdict.steps = makeSteps(-1, {}, 2, {tr("已建立"), tr("已确认")});
    verdict.boundary = tr("本方只能观察到断开时刻；“对端主动关闭”与“链路中断”需两侧抓包区分。");
    return verdict;
}

Verdict connecting(const Input &input)
{
    Verdict verdict;
    verdict.sceneKey = QStringLiteral("connecting");
    verdict.severity = Severity::Ok;
    verdict.where = tr("正在进行第 1–2 步 · 建立连接");
    verdict.headline = tr("正在建立连接，尚无结论");
    if (input.tcpOpened) {
        verdict.reason = tr("已观察到 TCP 建立，等待 STARTDT 确认。");
        verdict.steps = pendingSteps(1, tr("等待确认"), {tr("已建立")});
    } else {
        verdict.reason = tr("等待连接结果；尚无 TCP 建立的观察证据。");
        verdict.steps = pendingSteps(0, tr("进行中"));
    }
    verdict.boundary = tr("连接过程中不下结论。");
    return verdict;
}

Verdict giRunning(const Input &input)
{
    Verdict verdict;
    verdict.sceneKey = QStringLiteral("gi-running");
    verdict.severity = Severity::Ok;
    verdict.where = tr("总召进行中");
    verdict.headline = tr("总召进行中，观察窗口收到 %1 个不同点").arg(input.giReceivedPoints);
    verdict.reason = tr("等待总召完成结果；观察窗口也包含同期自发数据。");
    if (input.interrogationConfirmation == InterrogationConfirmation::Positive)
        verdict.reason += tr(" 已观察到本次请求的激活肯定确认。");
    verdict.steps = pendingSteps(3, tr("进行中"), {tr("已建立"), tr("已确认"), tr("已提交")});
    verdict.boundary = input.interrogationConfirmation == InterrogationConfirmation::Positive
        ? tr("激活肯定确认不能证明总召已完成或设备内部状态正确。")
        : tr("当前没有足够证据判断激活确认或对端处理进度。");
    return verdict;
}

Verdict commandFailed(const Input &input)
{
    Verdict verdict;
    verdict.sceneKey = QStringLiteral("command-failed");
    verdict.severity = Severity::Warning;
    verdict.where = tr("命令执行");
    verdict.headline = input.lastCommandFailure.isEmpty()
        ? tr("最近一次控制命令执行失败") : input.lastCommandFailure;
    verdict.reason = tr("命令失败可能由否定、超时或本方校验等原因引起，具体以命令阶段反馈为准。");
    verdict.actions = {tr("在通信日志中核对该次命令的阶段反馈与失败原因。"),
                       tr("核对装置状态、命令类型与点号配置，必要时查看通信日志和装置记录。")};
    verdict.excluded = {{tr("命令未成功"), false}};
    verdict.steps = makeSteps(-1, {}, input.connected ? 2 : 0,
                              {input.connected ? tr("已建立") : tr("—"),
                               input.connected ? tr("已确认") : tr("—")});
    verdict.boundary = tr("仅能定位有明确关联的命令报文；具体原因以阶段反馈和装置侧记录为准。");
    return verdict;
}

Verdict healthy(const Input &input)
{
    Verdict verdict;
    verdict.sceneKey = QStringLiteral("healthy");
    verdict.severity = Severity::Ok;
    verdict.where = tr("已观察项目");
    verdict.headline = tr("已观察项目未发现异常");
    verdict.reason = tr("当前连接已进入 STARTDT 确认状态，本会话收到 %1 个不同业务点。")
                         .arg(input.receivedDataCount);
    if (input.lastDataAgeMs >= 0)
        verdict.reason += tr(" 最近收到业务数据距今 %1。").arg(durationText(input.lastDataAgeMs));
    if (input.disconnectCount > 0)
        verdict.reason += tr(" 本连接组此前断开 %1 次。").arg(input.disconnectCount);
    verdict.excluded = {{tr("STARTDT 已确认"), true}};
    verdict.steps = makeSteps(-1, {}, 2,
                              {tr("已建立"), tr("已确认"),
                               input.interrogationCompleted ? tr("已完成") : tr("未确认"),
                               input.interrogationCompleted ? tr("已完成") : tr("未确认"),
                               input.receivedDataCount > 0 ? tr("曾收到数据") : tr("未观察到")});
    if (input.interrogationCompleted) {
        verdict.steps[2].state = StepState::Done;
        verdict.steps[3].state = StepState::Done;
    }
    verdict.boundary = tr("缺少约定更新周期时，曾收到数据不能证明持续更新或对端设备状态正确。");
    return verdict;
}

Verdict masterKicked(const Input &input)
{
    Verdict verdict;
    verdict.sceneKey = QStringLiteral("master-kicked");
    verdict.applicability = Applicability::Insufficient;
    verdict.severity = Severity::Warning;
    verdict.where = tr("连接被占用 / 顶替（不落在步骤内）");
    verdict.headline = tr("本工具无法从本方日志判断是否挤掉了其他主站");
    verdict.reason = tr("本工具看不到装置侧其他主站连接和释放情况。若现场出现“本工具一连，后台主站就断”，可能与装置连接数限制有关。");
    verdict.actions = {tr("确认后台主站是否必须在线：调试应在停役或检修窗口做。"),
                       tr("若装置支持多连接，确认最大连接数与当前占用数。"),
                       tr("改用服务端模式在本机模拟，完全不占用装置端口。")};
    verdict.steps = makeSteps(-1, {}, input.connected ? 2 : 0,
                              {input.connected ? tr("已建立") : tr("—"),
                               input.connected ? tr("已确认") : tr("—"), {}, {}, {}});
    verdict.boundary = tr("装置侧连接数策略不可见，需要装置侧会话记录或抓包才能定论。");
    return verdict;
}

/// 仅对最近收到且带装置时标的数据提示核对，不推断周期或刷新状态。
bool staleDataApplies(const Input &input)
{
    return input.timestampFromDevice
        && input.lastTimestampAgeMs > staleTimestampThresholdMs
        && input.lastDataAgeMs >= 0
        && input.lastDataAgeMs <= dataFlowFreshnessMs;
}

bool sceneHolds(const QString &key, const Input &input)
{
    // 掉线（linkLost）时 attemptFailed 也为 true，且 attemptReceivedFrames 保留的是
    // 整个会话的收帧数：那不是"连接尝试"的证据，TCP 类失败场景一律不成立。
    const bool tcpFailure = !input.connected && !input.connecting && input.attemptFailed
        && !input.linkLost && !input.manualDisconnect;
    if (key == QLatin1String("connection-failed"))
        return tcpFailure;
    if (key == QLatin1String("tcp-refused") || key == QLatin1String("tcp-timeout"))
        return false;
    if (key == QLatin1String("startdt"))
        return tcpFailure && input.tcpOpened;
    if (key == QLatin1String("gi-none")) {
        if (!input.connected)
            return false;
        return input.interrogationConfirmation == InterrogationConfirmation::Negative
            || (input.interrogationFailed && !input.interrogationTimedOut)
            || (input.interrogationPending && input.giReceivedPoints == 0
                && input.interrogationElapsedMs >= interrogationSilenceMs);
    }
    if (key == QLatin1String("gi-aborted")) {
        return input.connected && input.interrogationFailed && input.interrogationTimedOut;
    }
    if (key == QLatin1String("heartbeat")) {
        return input.connected && input.receivedDataCount == 0 && !input.interrogationPending;
    }
    if (key == QLatin1String("gi-partial")) {
        return input.connected && input.interrogationCompleted
            && input.giDefinedPoints > 0 && input.giMissingPoints > 0;
    }
    if (key == QLatin1String("all-invalid")) {
        return input.connected && input.interrogationCompleted
            && input.giReceivedPoints > 0 && input.giInvalidQuality > 0
            && input.giValidQuality == 0;
    }
    if (key == QLatin1String("stale-data")) {
        return input.connected && input.receivedDataCount > 0
            && staleDataApplies(input);
    }
    if (key == QLatin1String("no-spontaneous")) {
        return input.connected && input.receivedDataCount > 0
            && input.giCompletedAgeMs >= spontaneousWindowMs
            && input.spontaneousSinceGi == 0;
    }
    if (key == QLatin1String("drop-loop")) {
        return !input.connected && !input.connecting && !input.manualDisconnect && input.disconnectCount >= 2;
    }
    if (key == QLatin1String("command-failed")) {
        // 命令失败是已发生的事实：即使之后掉线，手动查看也应成立（链路场景在自动判定中优先）。
        return input.lastCommandFailed;
    }
    if (key == QLatin1String("master-kicked")) {
        return false; // 只能给"证据不足"，不允许声称成立
    }
    if (key == QLatin1String("idle")) {
        return !input.connected && !input.connecting && !input.attemptFailed
            && !input.manualDisconnect && input.disconnectCount < 2;
    }
    if (key == QLatin1String("manual-disconnect")) {
        return !input.connected && !input.connecting && input.manualDisconnect;
    }
    if (key == QLatin1String("link-lost")) {
        return !input.connected && !input.connecting && !input.manualDisconnect
            && input.linkLost;
    }
    if (key == QLatin1String("connecting")) {
        return input.connecting && !input.connected && !input.attemptFailed;
    }
    if (key == QLatin1String("gi-running")) {
        return input.connected && input.interrogationPending
            && input.interrogationConfirmation != InterrogationConfirmation::Negative
            && !(input.interrogationElapsedMs >= interrogationSilenceMs
                 && input.giReceivedPoints == 0);
    }
    if (key == QLatin1String("healthy")) {
        return input.connected && !input.interrogationFailed && !input.interrogationPending;
    }
    return false;
}

Verdict buildScene(const QString &key, const Input &input)
{
    if (key == QLatin1String("connection-failed"))
        return connectionFailed(input);
    if (key == QLatin1String("tcp-refused"))
        return tcpRefused(input);
    if (key == QLatin1String("tcp-timeout"))
        return tcpTimeout(input);
    if (key == QLatin1String("startdt"))
        return startdt(input);
    if (key == QLatin1String("gi-none"))
        return giNone(input);
    if (key == QLatin1String("gi-aborted"))
        return giAborted(input);
    if (key == QLatin1String("heartbeat"))
        return heartbeat(input);
    if (key == QLatin1String("gi-partial"))
        return giPartial(input);
    if (key == QLatin1String("all-invalid"))
        return allInvalid(input);
    if (key == QLatin1String("stale-data"))
        return staleTimestamp(input);
    if (key == QLatin1String("no-spontaneous"))
        return noSpontaneous(input);
    if (key == QLatin1String("drop-loop"))
        return dropLoop(input);
    if (key == QLatin1String("master-kicked"))
        return masterKicked(input);
    if (key == QLatin1String("idle"))
        return idle();
    if (key == QLatin1String("manual-disconnect"))
        return manualDisconnect();
    if (key == QLatin1String("link-lost"))
        return linkLost();
    if (key == QLatin1String("connecting"))
        return connecting(input);
    if (key == QLatin1String("gi-running"))
        return giRunning(input);
    return healthy(input);
}

} // namespace

QStringList sceneKeys()
{
    // connecting / gi-running 也是 evaluate() 能给出的结论，必须出现在目录里：
    // 否则选择器找不到当前键，会把"正在连接"显示成"未连接 / 连不上"。
    return {QStringLiteral("idle"),
            QStringLiteral("manual-disconnect"), QStringLiteral("link-lost"),
            QStringLiteral("connecting"), QStringLiteral("gi-running"),
            QStringLiteral("connection-failed"),
            QStringLiteral("tcp-refused"), QStringLiteral("tcp-timeout"),
            QStringLiteral("startdt"), QStringLiteral("gi-none"),
            QStringLiteral("gi-aborted"), QStringLiteral("gi-partial"),
            QStringLiteral("all-invalid"), QStringLiteral("stale-data"),
            QStringLiteral("no-spontaneous"), QStringLiteral("heartbeat"),
            QStringLiteral("drop-loop"), QStringLiteral("master-kicked"),
            QStringLiteral("command-failed"), QStringLiteral("healthy")};
}

QString sceneTitle(const QString &sceneKey)
{
    if (sceneKey == QLatin1String("connection-failed"))
        return tr("连接失败，阶段待确认");
    if (sceneKey == QLatin1String("tcp-refused"))
        return tr("TCP 连接被拒绝");
    if (sceneKey == QLatin1String("tcp-timeout"))
        return tr("TCP 连接无响应");
    if (sceneKey == QLatin1String("startdt"))
        return tr("STARTDT 未确认");
    if (sceneKey == QLatin1String("gi-none"))
        return tr("总召等待或失败");
    if (sceneKey == QLatin1String("gi-aborted"))
        return tr("总召中断");
    if (sceneKey == QLatin1String("gi-partial"))
        return tr("总召部分数据");
    if (sceneKey == QLatin1String("all-invalid"))
        return tr("质量码非零");
    if (sceneKey == QLatin1String("stale-data"))
        return tr("装置时标待核对");
    if (sceneKey == QLatin1String("no-spontaneous"))
        return tr("未收到自发数据");
    if (sceneKey == QLatin1String("heartbeat"))
        return tr("尚未收到业务数据");
    if (sceneKey == QLatin1String("drop-loop"))
        return tr("连上又断");
    if (sceneKey == QLatin1String("master-kicked"))
        return tr("我一连主站就断");
    if (sceneKey == QLatin1String("idle"))
        return tr("未连接");
    if (sceneKey == QLatin1String("manual-disconnect"))
        return tr("已手动断开");
    if (sceneKey == QLatin1String("link-lost"))
        return tr("连接中断");
    if (sceneKey == QLatin1String("connecting"))
        return tr("正在连接");
    if (sceneKey == QLatin1String("gi-running"))
        return tr("总召进行中");
    if (sceneKey == QLatin1String("command-failed"))
        return tr("控制命令失败");
    return tr("已观察项目未发现异常");
}

bool isManualOnlyScene(const QString &sceneKey)
{
    return sceneKey == QLatin1String("master-kicked");
}

Verdict evaluate(const Input &input)
{
    // 断链反复时它是最需要先解决的问题，优先于其它判定。
    if (!input.connected && !input.connecting && !input.manualDisconnect && input.disconnectCount >= 2)
        return dropLoop(input);
    // 主动断开/取消连接不是失败：必须排在失败判定之前，否则会拿整个会话时长
    // 和清零后的收帧数判成"连接无响应"。
    if (!input.connected && !input.connecting && input.manualDisconnect)
        return manualDisconnect();
    // 会话曾建立后断开属掉线：不能退化成"连接无响应"（Core 已把收帧计数清零）。
    if (!input.connected && !input.connecting && !input.manualDisconnect && input.linkLost)
        return linkLost();
    if (!input.connected && input.attemptFailed)
        return input.tcpOpened ? startdt(input) : connectionFailed(input);
    if (input.connecting && !input.connected)
        return connecting(input);
    // 从未连接过：不能给"未发现异常"，那会把"还没开始"说成"一切正常"。
    if (!input.connected && !input.attemptFailed)
        return idle();
    if (input.connected) {
        if (input.interrogationConfirmation == InterrogationConfirmation::Negative)
            return giNone(input);
        if (input.interrogationFailed)
            return input.interrogationTimedOut ? giAborted(input) : giNone(input);
        if (input.interrogationPending) {
            if (input.interrogationElapsedMs >= interrogationSilenceMs
                && input.giReceivedPoints == 0) {
                return giNone(input);
            }
            return giRunning(input);
        }
        if (input.receivedDataCount == 0)
            return heartbeat(input);
        // 数据到了之后按"严重程度 → 完整性 → 新鲜度 → 自发上送"的顺序判定，
        // 一次只给一条结论，避免界面同时抛多个问题。
        if (input.interrogationCompleted && input.giReceivedPoints > 0
            && input.giInvalidQuality > 0 && input.giValidQuality == 0)
            return allInvalid(input);
        if (input.interrogationCompleted && input.giDefinedPoints > 0 && input.giMissingPoints > 0)
            return giPartial(input);
        if (staleDataApplies(input)) {
            return staleTimestamp(input);
        }
        // 命令失败优先于 healthy，但排在链路与数据核对之后：链路断了命令失败是必然，
        // 数据不完整比单次命令失败更根本，先修更底层的问题。
        if (input.lastCommandFailed)
            return commandFailed(input);
    }
    return healthy(input);
}

Verdict evaluateScene(const QString &sceneKey, const Input &input)
{
    Verdict verdict = buildScene(sceneKey, input);
    if (sceneKey == QLatin1String("master-kicked"))
        return verdict; // 永远只给"证据不足"
    if ((sceneKey == QLatin1String("tcp-refused") || sceneKey == QLatin1String("tcp-timeout")
         || (sceneKey == QLatin1String("startdt") && !input.tcpOpened))
        && !input.connected && !input.connecting && input.attemptFailed
        && !input.linkLost && !input.manualDisconnect) {
        verdict.applicability = Applicability::Insufficient;
        return verdict;
    }

    if (sceneHolds(sceneKey, input)) {
        verdict.applicability = Applicability::Holds;
        return verdict;
    }

    // 手动查看但不成立：保留五步骨架说明"这个场景对应哪几步"，但必须清掉
    // "假设成立时"的失败步骤与已排除结论——否则界面会同时出现绿色的
    // "本次会话不满足该情况"和红色的"第 1 步失败 / 端口无可用服务"。
    verdict.applicability = Applicability::DoesNotHold;
    verdict.severity = Severity::Ok;
    verdict.where = tr("手动查看 · 本次会话不成立");
    verdict.excluded.clear();
    for (Step &step : verdict.steps) {
        step.state = StepState::Skipped;
        step.text = QStringLiteral("—");
    }
    QString observed;
    if (input.connected) {
        observed = tr("本次会话已连接（STARTDT 已确认）");
        if (input.receivedDataCount > 0)
            observed += tr("，已收到 %1 个数据点").arg(input.receivedDataCount);
        else
            observed += tr("，尚未收到业务数据");
    } else if (input.attemptFailed) {
        observed = tr("本次会话的连接尝试已失败（收到 104 帧 %1）")
                       .arg(input.attemptReceivedFrames);
    } else if (input.connecting) {
        observed = tr("本次会话正在建立连接");
    } else {
        observed = tr("本次会话尚未发起连接");
    }
    verdict.headline = tr("本次会话不满足该情况");
    verdict.reason = tr("%1，因此当前不满足“%2”的判定条件。")
                         .arg(observed, sceneTitle(sceneKey));
    verdict.actions.clear();
    verdict.boundary = tr("手动查看只按该场景的规则重算，不借用自动判定的证据。");
    return verdict;
}

} // namespace Iec104Triage
