#include "store/metadata/passwordsecurity.h"

#include <QByteArray>
#include <QCryptographicHash>
#include <QRandomGenerator>
#include <QStringList>

namespace {

constexpr int kIterations = 600000;
constexpr int kSaltSize = 16;
constexpr int kDerivedKeySize = 32;

QByteArray hmacSha256(QByteArray key, const QByteArray &message)
{
    constexpr int blockSize = 64;
    if (key.size() > blockSize)
        key = QCryptographicHash::hash(key, QCryptographicHash::Sha256);
    key = key.leftJustified(blockSize, '\0', true);

    QByteArray outer(blockSize, '\x5c');
    QByteArray inner(blockSize, '\x36');
    for (int index = 0; index < blockSize; ++index) {
        outer[index] = static_cast<char>(outer.at(index) ^ key.at(index));
        inner[index] = static_cast<char>(inner.at(index) ^ key.at(index));
    }
    const QByteArray innerHash = QCryptographicHash::hash(
        inner + message, QCryptographicHash::Sha256);
    return QCryptographicHash::hash(outer + innerHash, QCryptographicHash::Sha256);
}

QByteArray pbkdf2Sha256(const QByteArray &password, const QByteArray &salt,
                        int iterations, int outputSize)
{
    QByteArray result;
    for (quint32 block = 1; result.size() < outputSize; ++block) {
        QByteArray counter(4, '\0');
        counter[0] = static_cast<char>((block >> 24) & 0xff);
        counter[1] = static_cast<char>((block >> 16) & 0xff);
        counter[2] = static_cast<char>((block >> 8) & 0xff);
        counter[3] = static_cast<char>(block & 0xff);

        QByteArray value = hmacSha256(password, salt + counter);
        QByteArray accumulated = value;
        for (int iteration = 1; iteration < iterations; ++iteration) {
            value = hmacSha256(password, value);
            for (int index = 0; index < accumulated.size(); ++index)
                accumulated[index] = static_cast<char>(accumulated.at(index) ^ value.at(index));
        }
        result.append(accumulated);
    }
    return result.left(outputSize);
}

bool constantTimeEquals(const QByteArray &left, const QByteArray &right)
{
    if (left.size() != right.size())
        return false;
    unsigned char difference = 0;
    for (int index = 0; index < left.size(); ++index)
        difference |= static_cast<unsigned char>(left.at(index) ^ right.at(index));
    return difference == 0;
}

} // namespace

namespace PasswordSecurity {

QString hashPassword(const QString &password)
{
    QByteArray salt(kSaltSize, '\0');
    for (int index = 0; index < salt.size(); ++index)
        salt[index] = static_cast<char>(QRandomGenerator::system()->generate() & 0xff);
    const QByteArray derived = pbkdf2Sha256(password.toUtf8(), salt,
                                            kIterations, kDerivedKeySize);
    return QStringLiteral("pbkdf2-sha256$%1$%2$%3")
        .arg(kIterations)
        .arg(QString::fromLatin1(salt.toBase64(QByteArray::Base64UrlEncoding
                                               | QByteArray::OmitTrailingEquals)))
        .arg(QString::fromLatin1(derived.toBase64(QByteArray::Base64UrlEncoding
                                                  | QByteArray::OmitTrailingEquals)));
}

bool verifyPassword(const QString &password, const QString &encodedHash)
{
    const QStringList parts = encodedHash.split(QLatin1Char('$'));
    if (parts.size() != 4 || parts.at(0) != QLatin1String("pbkdf2-sha256"))
        return false;
    bool ok = false;
    const int iterations = parts.at(1).toInt(&ok);
    if (!ok || iterations < 100000 || iterations > 2000000)
        return false;
    const QByteArray salt = QByteArray::fromBase64(parts.at(2).toLatin1(),
                                                   QByteArray::Base64UrlEncoding);
    const QByteArray expected = QByteArray::fromBase64(parts.at(3).toLatin1(),
                                                       QByteArray::Base64UrlEncoding);
    if (salt.size() != kSaltSize || expected.size() != kDerivedKeySize)
        return false;
    return constantTimeEquals(pbkdf2Sha256(password.toUtf8(), salt, iterations,
                                           expected.size()), expected);
}

bool validateNewPassword(const QString &password, QString *error)
{
    if (password.size() < 10) {
        if (error) *error = QStringLiteral("密码至少需要10个字符");
        return false;
    }
    bool hasLetter = false;
    bool hasDigit = false;
    for (const QChar character : password) {
        hasLetter = hasLetter || character.isLetter();
        hasDigit = hasDigit || character.isDigit();
    }
    if (!hasLetter || !hasDigit) {
        if (error) *error = QStringLiteral("密码必须同时包含字母和数字");
        return false;
    }
    if (password.size() > 128) {
        if (error) *error = QStringLiteral("密码不能超过128个字符");
        return false;
    }
    return true;
}

} // namespace PasswordSecurity
