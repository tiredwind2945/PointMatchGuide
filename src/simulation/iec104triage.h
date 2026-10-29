#pragma once

#include <QString>
#include <QStringList>
#include <QVector>

/// IEC104 客户端的"快速排查"判定：把当前会话状态收敛成一条可执行的结论。
/// 设计约束（由 PowerCommTools 客户端排查规则移植）：
///  - 固定五步骨架：TCP 建立 → STARTDT → 总召请求 → 总召过程 → 数据更新；
///  - 只做确定性判定，不解析报文、不读 QML、不依赖界面文案；
///  - 手动查看某个场景时必须重新判定"是否成立"，不允许借用别的场景的证据。
namespace Iec104Triage {

enum class Severity { Ok, Warning, Critical };
enum class StepState { Done, Failed, Skipped, Running };
/// 场景在本会话是否成立。手动查看时用它区分"确认成立 / 明确不成立 / 证据不足"。
enum class Applicability { Holds, DoesNotHold, Insufficient };
/// 仅在 Core 能将确认保守关联到当前请求时记录。
enum class InterrogationConfirmation { Unknown, Positive, Negative };

struct Input
{
    bool connecting = false;
    /// STARTDT 已确认（Core 的 Connected 状态）。
    bool connected = false;
    bool retryPending = false;
    /// 本次会话由用户主动结束（断开或取消连接）：不是连接失败，不能给失败结论。
    bool manualDisconnect = false;
    /// 会话曾建立、之后断开：属于"掉线"，不能按"连接尝试失败"解释。
    bool linkLost = false;
    /// 最近一次连接尝试是否以失败结束。
    bool attemptFailed = false;
    /// 本次尝试实际观察到 TCP 建立；不代表 STARTDT 已确认。
    bool tcpOpened = false;
    /// 该尝试从发起到失败（或到现在）的耗时。
    qint64 attemptDurationMs = -1;
    /// 该尝试中收到的 104 帧数；不能据此判定失败原因或阶段。
    quint32 attemptReceivedFrames = 0;

    bool interrogationPending = false;
    bool interrogationCompleted = false;
    bool interrogationFailed = false;
    bool interrogationTimedOut = false;
    InterrogationConfirmation interrogationConfirmation = InterrogationConfirmation::Unknown;
    qint64 interrogationElapsedMs = -1;

    int receivedDataCount = 0;
    /// 距最近一次业务数据的毫秒数；-1 表示本次会话从未收到。
    qint64 lastDataAgeMs = -1;
    int pointDefinitionCount = 0;
    /// 本次会话内"连上又断"的次数。
    int disconnectCount = 0;
    QString lastError;

    /// 最近一次控制命令是否失败且尚无后续命令动作。命令反馈不落在五步骨架内，单独成场景。
    bool lastCommandFailed = false;
    /// 命令失败的一句话摘要（含命令类型与阶段），控制器在失败时快照。
    QString lastCommandFailure;

    // --- 总召完整性（只在总召窗口内统计）---
    /// 本次总召收到的不同 IOA 数。
    int giReceivedPoints = 0;
    /// 点表里可参与总召的点数；0 表示未导入点表，无法判断完整性。
    int giDefinedPoints = 0;
    int giMissingPoints = 0;
    /// 缺失点的示例标识（如 "0x004003 主变油温"），供界面直接展示。
    QStringList giMissingExamples;

    // --- 质量码（总召观察窗口内按样本次数统计，同一 IOA 可重复）---
    int giValidQuality = 0;
    int giInvalidQuality = 0;

    // --- 时标新鲜度 ---
    /// 最近一条业务报文携带的装置时标距当前的毫秒数；-1 表示该报文没有时标。
    qint64 lastTimestampAgeMs = -1;
    bool timestampFromDevice = false;

    // --- 自发上送观察窗（总召完成之后）---
    /// 总召完成至今的毫秒数；-1 表示尚未完成总召。
    qint64 giCompletedAgeMs = -1;
    /// 观察窗内收到的自发上送（COT 3）点数。
    int spontaneousSinceGi = 0;
};

struct Excluded
{
    QString text;
    bool passed = true;
};

struct Step
{
    StepState state = StepState::Skipped;
    QString text;
};

struct Verdict
{
    QString sceneKey;
    Applicability applicability = Applicability::Holds;
    Severity severity = Severity::Ok;
    QString where;
    QString headline;
    QString reason;
    QStringList actions;
    QVector<Excluded> excluded;
    /// 固定 5 项，顺序为 TCP / STARTDT / 总召请求 / 总召过程 / 数据更新。
    QVector<Step> steps;
    QString boundary;
};

/// 自动判定可用的场景键（UI 用来预选下拉）。
QStringList sceneKeys();
QString sceneTitle(const QString &sceneKey);
/// 手动查看时该场景要求的步骤名称说明，供列表展示。
bool isManualOnlyScene(const QString &sceneKey);

/// 自动判定：按当前会话状态给出唯一结论；仅对已观察项目作结论。
Verdict evaluate(const Input &input);
/// 手动查看：按指定场景的规则重算，并标注成立 / 不成立 / 证据不足。
Verdict evaluateScene(const QString &sceneKey, const Input &input);

} // namespace Iec104Triage
