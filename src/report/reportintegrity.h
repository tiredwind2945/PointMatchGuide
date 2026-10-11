#pragma once

#include <QString>

struct ReportSealResult
{
    QString sha256;
    QString manifestPath;
    QString error;
};

struct ReportPublishResult
{
    enum Status { Published, ReportCopyFailed, ManifestCopyFailed } status = Published;
    bool cleanupComplete = true;
};

/// 报告的 SHA-256 封存、只读文件发布与校验；审计由导出用例负责。
class ReportIntegrity
{
public:
    static bool seal(const QString &reportPath, const QString &reportId,
                     const QString &signer, const QString &signedAt,
                     ReportSealResult *result = nullptr);
    static bool verify(const QString &reportPath, QString *error = nullptr);
    /// 复制已封存文件，不覆盖目标；清单复制失败时仅撤回本次报告。
    static ReportPublishResult publish(const QString &reportPath, const QString &destination,
                                       const QString &manifestPath);
    /// 审计失败后撤回本次发布的报告与清单，两者都尝试清理。
    static bool withdraw(const QString &reportPath);
};
