#include "masterstationcommandstate.h"
#include "importpagestate.h"
#include "networkpagestate.h"
#include <cmath>
#include <limits>

using Client = PowerComm::Iec104::Iec104Client;
using PowerComm::Iec104::TypeId;
using PowerComm::Iec104::toValue;

MasterStationCommandState::MasterStationCommandState(ImportPageState *imports, QObject *parent)
    : QObject(parent), m_imports(imports), m_network(qobject_cast<NetworkPageState *>(imports->network()))
{
    connect(m_network, &NetworkPageState::changed, this, &MasterStationCommandState::synchronize);
    connect(imports, &ImportPageState::projectChanged, this, &MasterStationCommandState::synchronize);
}
bool MasterStationCommandState::connected() const
{
    return m_imports->hasProject() && m_imports->projectModeId() == QStringLiteral("master_station_simulation")
        && m_client && m_client == m_network->currentClient() && m_client->isConnected();
}
void MasterStationCommandState::synchronize()
{
    auto *client = m_network->currentClient();
    const bool switched = client != m_client;
    if (switched) {
        disconnect(m_resultConnection);
        m_client = client;
        if (client) m_resultConnection = connect(client, &Client::commandFinished, this, &MasterStationCommandState::finished);
    }
    if (switched || !connected()) {
        m_imports->accounts()->invalidate(this);
        if (busy() || prepared() || awaitingConfirmation()) m_message = QStringLiteral("通道已变化或断开，预置及待发送操作已失效；不会自动重发。");
        m_context.reset(); m_draft = {}; m_inflight = {}; m_prepared = {};
    }
    emit changed();
}
bool MasterStationCommandState::available()
{
    if (!connected()) m_message = QStringLiteral("请先连接当前 104 通道。");
    else if (busy() || m_client->isCommandBusy()) m_message = QStringLiteral("命令通道繁忙，请等待当前命令完成。");
    else return true;
    emit changed(); return false;
}
QString MasterStationCommandState::summary() const
{
    const auto &command = awaitingConfirmation() ? m_draft : busy() ? m_inflight : m_prepared;
    if (!command.ioa) return {};
    return QStringLiteral("远动机 %1 · %2 · 线上 IOA %3 · %4")
        .arg(m_network->fields().value("activeChannel").toInt()+1)
        .arg(command.setpoint ? QStringLiteral("遥调") : QStringLiteral("遥控"))
        .arg(command.ioa).arg(command.setpoint ? QString::number(command.value, 'g', 9)
                                              : command.value != 0 ? QStringLiteral("控合") : QStringLiteral("控分"));
}
void MasterStationCommandState::requestPreset(bool setpoint, const QString &ioa, const QString &value, bool offset)
{
    if (!m_imports->accounts()->check()) return;
    if (awaitingConfirmation() || !available()) return;
    bool ok = false;
    const int raw = ioa.trimmed().toInt(&ok);
    quint32 wire = 0;
    if (!ok || !simu104WireIoa(raw, offset, &wire)) {
        m_message = QStringLiteral("IOA 必须为 1–16777215，叠加偏移后也不得越界。"); emit changed(); return;
    }
    const double number = value.trimmed().toDouble(&ok);
    if (!ok || !std::isfinite(number) || std::abs(number) > std::numeric_limits<float>::max()
        || (!setpoint && number != 0 && number != 1)) {
        m_message = QStringLiteral("遥控值只能为 0/1；遥调值必须为有限的单精度数值。"); emit changed(); return;
    }
    m_draft = {wire, setpoint, float(number)};
    m_message = QStringLiteral("请核对当前通道、线上地址及目标值，再发送预置。"); emit changed();
}
void MasterStationCommandState::confirmPreset(bool accepted)
{
    if (!awaitingConfirmation()) return;
    const auto command = m_draft; m_draft = {};
    if (!accepted) { m_message = QStringLiteral("已取消发送预置。"); emit changed(); return; }
    if (available()) send(command, true, false);
}
void MasterStationCommandState::execute()
{
    if (awaitingConfirmation() || !available()) return;
    if (!prepared()) { m_message = QStringLiteral("请先预置并等待肯定确认。"); emit changed(); return; }
    send(m_prepared, false, false);
}
void MasterStationCommandState::cancel()
{
    if (awaitingConfirmation() || !available()) return;
    if (!prepared()) { m_message = QStringLiteral("当前没有可撤销的已确认预置。"); emit changed(); return; }
    send(m_prepared, false, true);
}
void MasterStationCommandState::send(Command command, bool preset, bool cancelCommand)
{
    if (!available()) return;
    const QString action=cancelCommand?"CANCEL_104_COMMAND":preset?"PRESET_104_COMMAND":"EXECUTE_104_COMMAND";
    const QString target=QStringLiteral("远动机 %1 · %2%3 · IOA %4 · 值 %5")
        .arg(m_network->fields().value("activeChannel").toInt()+1)
        .arg(command.setpoint ? QStringLiteral("遥调") : QStringLiteral("遥控"))
        .arg(cancelCommand ? QStringLiteral("撤销") : preset ? QStringLiteral("预置") : QStringLiteral("执行"))
        .arg(command.ioa).arg(command.value);
    if (!m_imports->accounts()->authorize(this,action,target,[this,command,preset,cancelCommand]{send(command,preset,cancelCommand);})) return;
    // Snapshot before calling the facade; never read mutable form fields during execution.
    m_inflight = command;
    m_context.begin(command.ioa, command.setpoint, preset, cancelCommand);
    m_prepared = {}; // One confirmed selection, matching the protocol facade. Never auto-retry execution.
    const bool accepted = cancelCommand
        ? m_client->sendRemoteCancel(command.ioa, toValue(command.setpoint ? TypeId::ShortFloatSetpoint : TypeId::SingleCommand))
        : command.setpoint ? m_client->sendSetpointCommand(command.ioa, command.value, preset)
        : preset ? m_client->sendRemoteSelect(command.ioa, command.value != 0)
                 : m_client->sendRemoteExecute(command.ioa, command.value != 0);
    if (!accepted) { m_context.reset(); m_inflight = {}; m_message = QStringLiteral("命令未发出，请检查连接或命令通道状态后重新预置。"); }
    else if (busy()) m_message = QStringLiteral("%1已提交，等待远动机确认。").arg(cancelCommand ? QStringLiteral("撤销") : preset ? QStringLiteral("预置") : QStringLiteral("执行"));
    emit changed();
}
void MasterStationCommandState::finished(quint8 type, quint32 ioa, bool ok, const QString &description, bool sequenced)
{
    if (sequenced || !connected() || (type != toValue(TypeId::SingleCommand) && type != toValue(TypeId::ShortFloatSetpoint))
        || !m_context.matches(ioa, type == toValue(TypeId::ShortFloatSetpoint))) return;
    const bool preset = m_context.isPreset, cancelled = m_context.isCancel;
    if (ok && preset) m_prepared = m_inflight;
    if(!preset&&!cancelled)emit executionObserved(m_inflight.setpoint?4:3,ioa,QString::number(m_inflight.value,'g',9),ok,description);
    m_context.reset(); m_inflight = {};
    m_message = QStringLiteral("%1%2：%3%4")
        .arg(cancelled ? QStringLiteral("撤销") : preset ? QStringLiteral("预置") : QStringLiteral("执行"))
        .arg(ok ? QStringLiteral("确认通过") : QStringLiteral("失败或未确认"))
        .arg(description).arg(ok && preset ? QStringLiteral("；可执行或撤销。") : QStringLiteral("；再次操作需重新预置。"));
    emit changed();
}
