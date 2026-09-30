#pragma once
#include <QString>
class ReportAuditStore {
public:
    static QString record(const QString &configPath, const QString &reportId, const QString &signer,
                          const QString &reportPath, const QString &sha256, int userId = 0);
    static QString verify(const QString &configPath, const QString &reportId,
                          const QString &reportPath, const QString &sha256);
};
