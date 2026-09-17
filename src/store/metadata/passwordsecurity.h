#pragma once

#include <QString>

namespace PasswordSecurity {

/// 生成带独立随机盐和工作因子的 PBKDF2-HMAC-SHA256 编码串。
QString hashPassword(const QString &password);

/// 常量时间校验编码串；仅接受当前 pbkdf2-sha256 格式。
bool verifyPassword(const QString &password, const QString &encodedHash);

/// 新建和修改用户时使用的最低口令要求。
bool validateNewPassword(const QString &password, QString *error = nullptr);

} // namespace PasswordSecurity
