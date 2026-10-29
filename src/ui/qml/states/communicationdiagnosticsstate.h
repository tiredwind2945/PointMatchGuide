#pragma once
#include "communicationlogcontroller.h"
#include "simulation/iec104triage.h"
#include "store/pointdata/communicationpointrepository.h"
#include <powercomm/iec104/iec104client.h>
#include <powercomm/iec104/iec104monitor.h>
#include <QElapsedTimer>
#include <QFutureWatcher>
#include <QSet>
#include <array>

class CommunicationDiagnosticsState final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QObject *log READ log CONSTANT)
    Q_PROPERTY(int channel READ channel WRITE setChannel NOTIFY changed)
    Q_PROPERTY(QVariantMap triage READ triage NOTIFY changed)
    Q_PROPERTY(QVariantList scenes READ scenes NOTIFY changed)
    Q_PROPERTY(QString pointTableStatus READ pointTableStatus NOTIFY changed)
    Q_PROPERTY(bool triageSupported READ triageSupported NOTIFY changed)
    Q_PROPERTY(bool hasProject READ hasProject NOTIFY changed)
public:
    explicit CommunicationDiagnosticsState(QObject *parent = nullptr);
    ~CommunicationDiagnosticsState() override;
    QObject *log() { return &m_log; }
    CommunicationLogController *logs() { return &m_log; }
    const CommunicationLogController *logs() const { return &m_log; }
    int channel() const { return m_channel; }
    void setChannel(int channel);
    bool hasProject() const { return !m_directory.isEmpty(); }
    bool triageSupported() const { return hasProject() && m_mode != QStringLiteral("sequence_forwarding"); }
    QString pointTableStatus() const;
    QVariantMap triage() const;
    QVariantList scenes() const;
    Q_INVOKABLE QVariantMap evaluateScene(const QString &key) const;
    Q_INVOKABLE bool locateEvidence(const QString &scene = {});
    Q_INVOKABLE void showLogs() { emit openRequested(); }
    Q_INVOKABLE void copyConclusion(const QString &scene = {});
    Q_INVOKABLE bool copyMissingPoints(const QString &scene = {});
    void resetProject(const QString &directory, const QString &mode);
    void attachClient(int channel, PowerComm::Iec104::Iec104Client *client);
    void startAttempt(int channel, const QString &endpoint);
    void manualDisconnect();
    void interrogationSubmitted(int channel, quint64 request);
    // Value observations are also used by repeatable integration tests.
    void observeFrame(int channel, const PowerComm::Iec104::FrameObservation &frame);
    void observeDiagnostic(int channel, const PowerComm::Iec104::ProtocolDiagnostic &event);
signals:
    void changed();
    void projectReset();
    void openRequested();
private:
    struct Session {
        Iec104Triage::Input facts;
        QString id, endpoint, giCorrelation, commandCorrelation, comparisonStatus;
        quint64 coreId = 0, lastCoreId = 0, giRequest = 0;
        bool linkConfirmed = false;
        bool overflow = false;
        QElapsedTimer attempt, gi, receipt, giComplete;
        QDateTime deviceTimestamp;
        QSet<quint64> received, giReceived;
        QVector<CommunicationPointDefinition> expected;
    };
    bool valid(int channel) const;
    bool accepts(int channel, quint64 coreId);
    void finishInterrogation(int channel, quint64 request, const PowerComm::Error &error);
    void observeSample(int channel, const PowerComm::Iec104::PointSample &sample);
    void addEvent(int channel, const QString &text, const QString &severity = QStringLiteral("info"), const QString &correlation = {});
    Iec104Triage::Input input() const;
    QVariantMap toMap(const Iec104Triage::Verdict &verdict) const;
    void scheduleChanged();
    CommunicationLogController m_log;
    std::array<Session, 4> m_sessions;
    QFutureWatcher<CommunicationPointSnapshot> m_loader;
    CommunicationPointSnapshot m_points;
    QString m_directory, m_mode;
    quint64 m_generation = 0, m_loadGeneration = 0;
    int m_channel = 0;
    bool m_changePending = false;
    QTimer m_clock;
};
