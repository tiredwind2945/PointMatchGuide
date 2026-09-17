#pragma once

#include <QString>

struct ReportSealResult
{
    QString sha256;
    QString manifestPath;
    QString error;
};

/// 对导出的最终报告生成 SHA-256 清单并设置只读属性。
class ReportIntegrity
{
public:
    static bool seal(const QString &reportPath, const QString &reportId,
                     const QString &signer, const QString &signedAt,
                     ReportSealResult *result = nullptr);
    static bool verify(const QString &reportPath, QString *error = nullptr);
};
