#pragma once
#include <QObject>
#include <QPointer>
#include "simulation/core/simu104commandpolicy.h"
namespace PowerComm::Iec104 { class Iec104Client; }
class ImportPageState;
class NetworkPageState;

// Owns only the operator's single-step command context; protocol sequencing stays in PowerComm.
class MasterStationCommandState final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool connected READ connected NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool prepared READ prepared NOTIFY changed)
    Q_PROPERTY(bool awaitingConfirmation READ awaitingConfirmation NOTIFY changed)
    Q_PROPERTY(QString summary READ summary NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
public:
    explicit MasterStationCommandState(ImportPageState *imports, QObject *parent);
    bool connected() const;
    bool busy() const { return m_context.ioa != 0; }
    bool prepared() const { return m_prepared.ioa != 0; }
    bool awaitingConfirmation() const { return m_draft.ioa != 0; }
    QString summary() const;
    QString message() const { return m_message; }
    Q_INVOKABLE void requestPreset(bool setpoint, const QString &ioa, const QString &value, bool offset);
    Q_INVOKABLE void confirmPreset(bool accepted);
    Q_INVOKABLE void execute();
    Q_INVOKABLE void cancel();
signals:
    void changed();
    void executionObserved(int pointType,quint32 ioa,const QString &value,bool success,const QString &description);
private:
    struct Command { quint32 ioa = 0; bool setpoint = false; float value = 0; };
    void synchronize();
    bool available();
    void send(Command command, bool preset, bool cancel);
    void finished(quint8 type, quint32 ioa, bool ok, const QString &description, bool sequenced);
    ImportPageState *m_imports;
    NetworkPageState *m_network;
    QPointer<PowerComm::Iec104::Iec104Client> m_client;
    QMetaObject::Connection m_resultConnection;
    Simu104CommandContext m_context;
    Command m_draft, m_inflight, m_prepared;
    QString m_message = QStringLiteral("预置确认通过后才能执行，执行使用已确认的地址和值。");
};
