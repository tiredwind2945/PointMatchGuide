#include "communicationdiagnosticsstate.h"
#include "integration/powercomm/iec104logrecords.h"
#include <QClipboard>
#include <QGuiApplication>
#include <QUuid>
#include <QtConcurrentRun>
#include <limits>

using namespace PowerComm::Iec104;
namespace {
QString channelId(int channel) { return QStringLiteral("104-%1").arg(channel + 1); }
void increment(int &value) { if (value < std::numeric_limits<int>::max()) ++value; }
}
CommunicationDiagnosticsState::CommunicationDiagnosticsState(QObject *parent) : QObject(parent)
{
    m_log.setProtocolDisplayName(QStringLiteral("IEC 104 通信日志"));
    m_clock.setInterval(1000);
    connect(&m_clock, &QTimer::timeout, this, &CommunicationDiagnosticsState::scheduleChanged);
    connect(&m_loader, &QFutureWatcher<CommunicationPointSnapshot>::finished, this, [this] {
        if (m_loadGeneration == m_generation) { m_points = m_loader.result(); emit changed(); }
        else if (hasProject()) {
            const auto directory = m_directory; m_loadGeneration = m_generation;
            m_loader.setFuture(QtConcurrent::run([directory] { return CommunicationPointRepository::read(directory); }));
        }
    });
}
CommunicationDiagnosticsState::~CommunicationDiagnosticsState() { m_loader.waitForFinished(); }
bool CommunicationDiagnosticsState::valid(int channel) const { return channel >= 0 && channel < int(m_sessions.size()); }
void CommunicationDiagnosticsState::setChannel(int channel)
{
    if (!valid(channel) || channel == m_channel) return;
    m_channel = channel; emit changed();
}
void CommunicationDiagnosticsState::resetProject(const QString &directory, const QString &mode)
{
    ++m_generation; m_directory = directory; m_mode = mode; m_channel = 0;
    // Clear both displayed and queued evidence; a saved snapshot must not cross projects.
    m_log.resetProjectHistory();
    for (auto &session : m_sessions) {
        const auto last = qMax(session.coreId, session.lastCoreId);
        session = {}; session.lastCoreId = last;
    }
    m_points = {}; m_points.error = QStringLiteral("正在读取工程主站点表；本次总召以提交时已就绪的点表为准。");
    if (hasProject()) {
        m_clock.start();
        if (!m_loader.isRunning()) {
            m_loadGeneration = m_generation;
            m_loader.setFuture(QtConcurrent::run([directory] { return CommunicationPointRepository::read(directory); }));
        }
    } else { m_clock.stop(); m_points.error = QStringLiteral("未打开工程。"); }
    emit projectReset(); emit changed();
}
void CommunicationDiagnosticsState::startAttempt(int channel, const QString &endpoint)
{
    if (!valid(channel) || !hasProject()) return;
    auto &session = m_sessions[channel];
    const auto last = qMax(session.coreId, session.lastCoreId);
    const auto drops = session.endpoint == endpoint ? session.facts.disconnectCount : 0;
    session = {}; session.lastCoreId = last;
    session.facts.disconnectCount = drops;
    session.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    session.endpoint = endpoint; session.facts.connecting = true; session.attempt.start();
    addEvent(channel, QStringLiteral("开始连接 %1").arg(endpoint)); scheduleChanged();
}
void CommunicationDiagnosticsState::manualDisconnect()
{
    for (auto &s : m_sessions) if (!s.id.isEmpty()) s.facts.manualDisconnect = true;
    scheduleChanged();
}
bool CommunicationDiagnosticsState::accepts(int channel, quint64 coreId)
{
    if (!valid(channel) || !hasProject()) return false;
    auto &s = m_sessions[channel];
    if (s.id.isEmpty() || !coreId) return false;
    if (!s.coreId && coreId > s.lastCoreId && s.facts.connecting) s.coreId = coreId;
    return coreId == s.coreId;
}
void CommunicationDiagnosticsState::addEvent(int channel, const QString &text, const QString &severity, const QString &correlation)
{
    if (!valid(channel) || m_sessions[channel].id.isEmpty()) return;
    const auto &s = m_sessions[channel];
    m_log.enqueueEvent(Iec104Shared::makeEventRecord(
        Iec104Shared::LogEndpoint::client(channelId(channel), s.id, s.endpoint),
        severity, QStringLiteral("operation"), QStringLiteral("操作与结果"), text, correlation));
}
void CommunicationDiagnosticsState::attachClient(int channel, Iec104Client *client)
{
    if (!valid(channel) || !client) return;
    connect(client, &Iec104Client::frameObservedDetailed, this, [this, channel](const FrameObservation &frame) { observeFrame(channel, frame); });
    connect(client, &Iec104Client::diagnosticOccurred, this, [this, channel](const ProtocolDiagnostic &event) { observeDiagnostic(channel, event); });
    connect(client, &Iec104Client::pointSampleReceived, this, [this, channel](const PointSample &sample) { observeSample(channel, sample); });
    connect(client, &Iec104Client::generalInterrogationFinished, this, [this, channel](quint64 request, const PowerComm::Error &error) { finishInterrogation(channel, request, error); });
    connect(client, &Iec104Client::stateChanged, this, [this, channel](Iec104Client::ConnState state) {
        auto &s = m_sessions[channel]; if (s.id.isEmpty()) return;
        s.facts.connecting = state == Iec104Client::Connecting;
        s.facts.connected = state == Iec104Client::Connected;
        if (s.facts.connected) { s.linkConfirmed = true; s.facts.attemptFailed = false; s.facts.lastError.clear(); }
        if (state == Iec104Client::Disconnected) {
            // Core 主动断开时先递增代次，其诊断事件不再属于当前会话；在状态通知中保留断开结果。
            if (s.facts.manualDisconnect)
                addEvent(channel, QStringLiteral("已主动断开连接。"));
            s.facts.attemptDurationMs = s.attempt.isValid() ? s.attempt.elapsed() : -1;
            s.facts.linkLost = s.linkConfirmed && !s.facts.manualDisconnect;
            s.facts.attemptFailed = !s.linkConfirmed && !s.facts.manualDisconnect;
            if (s.facts.linkLost) increment(s.facts.disconnectCount);
        }
        scheduleChanged();
    });
    connect(client, &Iec104Client::errorOccurred, this, [this, channel](const PowerComm::Error &error) {
        auto &s = m_sessions[channel]; if (s.id.isEmpty()) return;
        s.facts.lastError = error.message;
        auto record = Iec104Shared::makeEventRecord(Iec104Shared::LogEndpoint::client(channelId(channel), s.id, s.endpoint),
            QStringLiteral("error"), QStringLiteral("error"), QStringLiteral("错误"), error.message);
        Iec104Shared::appendErrorMetadata(record, error); m_log.enqueueEvent(std::move(record)); scheduleChanged();
    });
    connect(client, &Iec104Client::commandFinished, this, [this, channel](quint8 type, quint32 ioa, bool ok, const QString &reason, bool) {
        auto &s = m_sessions[channel]; if (s.id.isEmpty()) return;
        s.facts.lastCommandFailed = !ok;
        s.facts.lastCommandFailure = QStringLiteral("TI=%1 · IOA=%2 · %3").arg(type).arg(ioa).arg(reason);
        addEvent(channel, s.facts.lastCommandFailure, ok ? QStringLiteral("info") : QStringLiteral("error"), s.commandCorrelation);
        scheduleChanged();
    });
}
void CommunicationDiagnosticsState::observeDiagnostic(int channel, const ProtocolDiagnostic &event)
{
    if (!accepts(channel, event.sessionId)) return;
    auto &s = m_sessions[channel];
    if (event.reason == DiagnosticReason::ClientTcpOpened) s.facts.tcpOpened = true;
    if (event.severity == DiagnosticSeverity::Error) s.facts.lastError = event.message;
    m_log.enqueueEvent(Iec104Shared::makeDiagnosticRecord(Iec104Shared::LogEndpoint::client(channelId(channel), s.id, s.endpoint), event));
    scheduleChanged();
}
void CommunicationDiagnosticsState::interrogationSubmitted(int channel, quint64 request)
{
    if (!valid(channel) || m_sessions[channel].id.isEmpty()) return;
    auto &s = m_sessions[channel];
    if (!request) { addEvent(channel, QStringLiteral("总召未提交：连接不可用、已有请求或发送失败。"), QStringLiteral("warning")); return; }
    if (s.giRequest == request) return;
    s.giRequest = request; s.giReceived.clear(); s.gi.start(); s.giComplete.invalidate(); s.expected = m_points.points; s.comparisonStatus = m_points.error;
    s.facts.interrogationPending = true; s.facts.interrogationCompleted = false;
    s.facts.interrogationFailed = false; s.facts.interrogationTimedOut = false;
    s.facts.interrogationConfirmation = Iec104Triage::InterrogationConfirmation::Unknown;
    s.facts.giReceivedPoints = 0; s.facts.giValidQuality = 0; s.facts.giInvalidQuality = 0;
    s.facts.giDefinedPoints = 0; s.facts.giMissingPoints = 0; s.facts.giMissingExamples.clear();
    s.facts.spontaneousSinceGi = 0;
    s.giCorrelation = Iec104Shared::clientRequestCorrelationId(Iec104Shared::LogEndpoint::client(channelId(channel), s.id), request);
    addEvent(channel, QStringLiteral("已提交总召请求 %1；等待协议收发，不代表对端已收到。%2").arg(request).arg(m_points.error), QStringLiteral("info"), s.giCorrelation);
    scheduleChanged();
}
void CommunicationDiagnosticsState::observeFrame(int channel, const FrameObservation &frame)
{
    if (!accepts(channel, frame.sessionId)) return;
    auto &s = m_sessions[channel];
    const auto endpoint = Iec104Shared::LogEndpoint::client(channelId(channel), s.id, s.endpoint);
    const auto &d = frame.description;
    if (!frame.sent && s.facts.attemptReceivedFrames < std::numeric_limits<quint32>::max()) ++s.facts.attemptReceivedFrames;
    if (frame.sent && frame.requestId && frame.exchangeKind == ExchangeKind::GeneralInterrogation)
        interrogationSubmitted(channel, frame.requestId);
    if (frame.sent && frame.exchangeKind == ExchangeKind::Command) {
        s.commandCorrelation = frame.requestId ? Iec104Shared::clientRequestCorrelationId(endpoint, frame.requestId)
            : Iec104Shared::exchangeCorrelationId(endpoint, frame.exchangeKind, frame.exchangeId);
        s.facts.lastCommandFailed = false; s.facts.lastCommandFailure.clear();
    }
    if (!frame.sent && s.facts.interrogationPending && frame.requestId && frame.requestId == s.giRequest
        && frame.exchangeKind == ExchangeKind::GeneralInterrogation && d.parseState == FrameParseState::Parsed
        && d.typeId == 100 && d.cause == 7 && !d.test)
        s.facts.interrogationConfirmation = d.negative ? Iec104Triage::InterrogationConfirmation::Negative : Iec104Triage::InterrogationConfirmation::Positive;
    m_log.enqueueFrame(Iec104Shared::makeObservedFrameRecord(endpoint, frame)); scheduleChanged();
}
void CommunicationDiagnosticsState::observeSample(int channel, const PointSample &sample)
{
    auto &s = m_sessions[channel];
    if (!s.facts.connected || sample.test || sample.negative) return;
    const int type = sample.typeId == 1 || sample.typeId == 2 || sample.typeId == 3 || sample.typeId == 4 || sample.typeId == 30 || sample.typeId == 31 ? 1
        : sample.typeId == 9 || sample.typeId == 10 || sample.typeId == 11 || sample.typeId == 12 || sample.typeId == 13 || sample.typeId == 14 || sample.typeId == 21
          || sample.typeId == 34 || sample.typeId == 35 || sample.typeId == 36 ? 2 : 0;
    if (!type) return;
    const auto key = (quint64(type) << 32) | sample.ioa;
    if (s.received.size() < 100000) s.received.insert(key); else if (!s.received.contains(key)) s.overflow = true;
    if (s.facts.interrogationPending) {
        if (s.giReceived.size() < 100000) s.giReceived.insert(key); else if (!s.giReceived.contains(key)) s.overflow = true;
        if (sample.qualityPresent) increment(sample.quality ? s.facts.giInvalidQuality : s.facts.giValidQuality);
    }
    if (s.giComplete.isValid() && sample.causeOfTransmission == 3) increment(s.facts.spontaneousSinceGi);
    s.receipt.restart(); s.deviceTimestamp = {};
    if (sample.timestamp.kind == TimestampKind::Cp56Time2a && !sample.timestamp.invalid)
        s.deviceTimestamp = QDateTime(sample.timestamp.date, sample.timestamp.time);
    scheduleChanged();
}
void CommunicationDiagnosticsState::finishInterrogation(int channel, quint64 request, const PowerComm::Error &error)
{
    auto &s = m_sessions[channel];
    // A late result from a former connection cannot settle this connection's window.
    if (!request || request != s.giRequest || !s.facts.interrogationPending) return;
    s.facts.interrogationPending = false;
    s.facts.interrogationFailed = error.isError(); s.facts.interrogationCompleted = !error.isError();
    s.facts.interrogationTimedOut = error.code == PowerComm::ErrorCode::Timeout;
    if (error.isError()) s.facts.lastError = error.message;
    else {
        s.giComplete.start();
        if (!s.overflow) {
            s.facts.giDefinedPoints = s.expected.size();
            for (const auto &point : s.expected) {
                if (s.giReceived.contains((quint64(point.type) << 32) | point.ioa)) continue;
                ++s.facts.giMissingPoints;
                if (s.facts.giMissingExamples.size() < 50)
                    s.facts.giMissingExamples.append(QStringLiteral("%1 · IOA %2 · %3").arg(point.type == 1 ? QStringLiteral("遥信") : QStringLiteral("遥测")).arg(point.ioa).arg(point.name));
            }
        }
    }
    addEvent(channel, error.isError() ? QStringLiteral("总召失败：%1").arg(error.message) : QStringLiteral("总召完成；观察窗口含同期自发数据，不能据此证明验收通过。"),
        error.isError() ? QStringLiteral("error") : QStringLiteral("info"), s.giCorrelation);
    scheduleChanged();
}
Iec104Triage::Input CommunicationDiagnosticsState::input() const
{
    const auto &s = m_sessions[m_channel]; auto result = s.facts;
    if (result.connecting && s.attempt.isValid()) result.attemptDurationMs = s.attempt.elapsed();
    result.receivedDataCount = s.received.size(); result.giReceivedPoints = s.giReceived.size();
    result.pointDefinitionCount = m_points.points.size();
    result.interrogationElapsedMs = s.gi.isValid() ? s.gi.elapsed() : -1;
    result.lastDataAgeMs = s.receipt.isValid() ? s.receipt.elapsed() : -1;
    result.giCompletedAgeMs = s.giComplete.isValid() ? s.giComplete.elapsed() : -1;
    result.timestampFromDevice = s.deviceTimestamp.isValid();
    result.lastTimestampAgeMs = s.deviceTimestamp.isValid() ? s.deviceTimestamp.msecsTo(QDateTime::currentDateTime()) : -1;
    return result;
}
QVariantMap CommunicationDiagnosticsState::toMap(const Iec104Triage::Verdict &v) const
{
    using namespace Iec104Triage;
    const auto &s = m_sessions[m_channel]; QVariantList steps, excluded, evidence;
    for (const auto &check : v.excluded)
        excluded.append(QVariantMap{{"text", check.text}, {"passed", check.passed}});
    const QStringList labels{QStringLiteral("TCP 建立"), QStringLiteral("STARTDT"), QStringLiteral("总召请求"), QStringLiteral("总召过程"), QStringLiteral("数据更新")};
    const bool taskMode = m_mode == QStringLiteral("master_station_point_match");
    for (int i = 0; i < v.steps.size(); ++i) {
        if (taskMode && (i == 2 || i == 3)) continue;
        const auto &step = v.steps[i];
        steps.append(QVariantMap{{"label", labels.value(i)}, {"text", step.text}, {"state", step.state == StepState::Done ? "done" : step.state == StepState::Failed ? "failed" : step.state == StepState::Running ? "running" : "skipped"}});
    }
    const bool showWindow = v.applicability != Applicability::DoesNotHold && (v.sceneKey.startsWith("gi-") || v.sceneKey == "all-invalid");
    const bool showCommand = v.applicability != Applicability::DoesNotHold && v.sceneKey == "command-failed";
    const auto correlation = showWindow ? s.giCorrelation : showCommand ? s.commandCorrelation : QString();
    if (!correlation.isEmpty())
        evidence.append(QVariantMap{{"summary", showWindow ? QStringLiteral("总召请求 %1 的关联报文").arg(s.giRequest) : QStringLiteral("最近控制命令的关联报文")},
                                    {"detail", QStringLiteral("%1 · 会话 %2 · %3").arg(channelId(m_channel), s.id, correlation)}});
    QString boundary = v.boundary + QStringLiteral("\n诊断不改变通信或任务状态，不作为对点、预验收或报告结论。");
    if (taskMode) boundary += QStringLiteral("\n当前模式由主站模块逐点下发，不要求主动总召。");
    if (s.overflow) boundary += QStringLiteral("\n点数超过诊断缓存上限，已停止缺失点判断。");
    return {{"sceneKey", v.sceneKey}, {"headline", v.headline}, {"reason", v.reason}, {"where", v.where},
        {"severity", v.severity == Severity::Critical ? "critical" : v.severity == Severity::Warning ? "warning" : "ok"},
        {"applicability", v.applicability == Applicability::Holds ? "holds" : v.applicability == Applicability::DoesNotHold ? "doesNotHold" : "insufficient"},
        {"actions", v.actions}, {"steps", steps}, {"excluded", excluded}, {"evidence", evidence}, {"boundary", boundary},
        {"received", showWindow ? s.giReceived.size() : 0}, {"defined", showWindow ? s.facts.giDefinedPoints : 0}, {"missing", showWindow ? s.facts.giMissingPoints : 0},
        {"missingExamples", showWindow ? s.facts.giMissingExamples : QStringList{}}, {"qualityZero", showWindow ? s.facts.giValidQuality : 0}, {"qualityNonzero", showWindow ? s.facts.giInvalidQuality : 0},
        {"endpoint", s.endpoint}, {"session", s.id}, {"channel", channelId(m_channel)}};
}
QString CommunicationDiagnosticsState::pointTableStatus() const
{
    const auto &s = m_sessions[m_channel];
    return s.giRequest ? s.comparisonStatus : m_points.error;
}
QVariantMap CommunicationDiagnosticsState::triage() const { return toMap(Iec104Triage::evaluate(input())); }
QVariantMap CommunicationDiagnosticsState::evaluateScene(const QString &key) const
{
    return toMap(key.isEmpty() ? Iec104Triage::evaluate(input()) : Iec104Triage::evaluateScene(key, input()));
}
QVariantList CommunicationDiagnosticsState::scenes() const
{
    QVariantList result;
    for (const auto &key : Iec104Triage::sceneKeys()) {
        if (m_mode == QStringLiteral("master_station_point_match") && (key.startsWith("gi-") || key == "all-invalid" || key == "no-spontaneous")) continue;
        result.append(QVariantMap{{"key", key}, {"title", Iec104Triage::sceneTitle(key)}});
    }
    return result;
}
bool CommunicationDiagnosticsState::locateEvidence(const QString &key)
{
    const auto &s = m_sessions[m_channel]; const auto verdict = key.isEmpty() ? Iec104Triage::evaluate(input()) : Iec104Triage::evaluateScene(key, input());
    const auto scene = verdict.sceneKey;
    if (verdict.applicability == Iec104Triage::Applicability::DoesNotHold
        || !(scene.startsWith("gi-") || scene == "all-invalid" || scene == "command-failed")) return false;
    const auto correlation = scene == "command-failed" ? s.commandCorrelation : s.giCorrelation;
    if (correlation.isEmpty()) return false;
    return m_log.navigateToRelatedFrames(QStringLiteral("IEC104"), channelId(m_channel), s.id, correlation);
}
void CommunicationDiagnosticsState::copyConclusion(const QString &scene)
{
    const auto result = evaluateScene(scene);
    QStringList lines{result.value("channel").toString(), result.value("endpoint").toString(), result.value("session").toString(),
        result.value("headline").toString(), result.value("reason").toString(), result.value("boundary").toString()};
    lines += result.value("actions").toStringList();
    lines += result.value("missingExamples").toStringList();
    lines += QStringLiteral("缺失点仅列示例，最多 50 条；本次示例 %1 条。").arg(result.value("missingExamples").toStringList().size());
    QGuiApplication::clipboard()->setText(lines.join(QLatin1Char('\n')));
}
bool CommunicationDiagnosticsState::copyMissingPoints(const QString &scene)
{
    const auto result = evaluateScene(scene);
    const auto examples = result.value("missingExamples").toStringList();
    if (result.value("sceneKey").toString() != QLatin1String("gi-partial") || examples.isEmpty()) return false;
    const auto header = QStringLiteral("%1 · %2\n缺失 %3 点，列示例 %4 条（最多 50 条）。\n")
        .arg(result.value("channel").toString(), result.value("endpoint").toString())
        .arg(result.value("missing").toInt()).arg(examples.size());
    QGuiApplication::clipboard()->setText(header + examples.join(QLatin1Char('\n')));
    return true;
}
void CommunicationDiagnosticsState::scheduleChanged()
{
    if (m_changePending) return; m_changePending = true;
    QTimer::singleShot(100, this, [this] { m_changePending = false; emit changed(); });
}
