#pragma once
#include <QDateTime>
#include <QMap>
#include <QVariantMap>

// 纯观测规则：elapsedMs 由调用方单调时钟提供，不依赖系统时间跳变。
class YxAutoResetPolicy final
{
public:
    static QString validate(int delayMs, int toleranceMs, int skewMs, int holdMs, int timeoutMs);
    void begin(const QVariantList& channels, const QDateTime& trigger,
               int delayMs, int toleranceMs, int skewMs, int holdMs, int timeoutMs, bool actionValue = true);
    void receive(const QVariantMap& sample);
    QVariantMap assess(qint64 elapsedMs) const;
private:
    QVariantList m_channels;
    QDateTime m_trigger;
    QMap<int, QVariantMap> m_actions, m_resets;
    QString m_error;
    bool m_actionValue = true;
    int m_delay = 0, m_tolerance = 0, m_skew = 0, m_hold = 0, m_timeout = 0;
};
