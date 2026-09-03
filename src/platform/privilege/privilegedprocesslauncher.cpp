#include "platform/privilege/privilegedprocesslauncher.h"

#include <QFileInfo>
#include <qglobal.h>

#ifdef Q_OS_WIN
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace PrivilegedProcessLauncher {

QString quoteForPosixShell(const QString &raw)
{
    QString escaped = raw;
    escaped.replace(QLatin1Char('\''), QStringLiteral("'\\''"));
    return QLatin1Char('\'') + escaped + QLatin1Char('\'');
}

QStringList buildPkexecArguments(const QString &appPath,
                                 const QString &modeArgument,
                                 const QString &requestFile)
{
    const QString binDir = QFileInfo(appPath).absolutePath();
    QString script;
    script += QStringLiteral("export LD_LIBRARY_PATH=%1\n")
                  .arg(quoteForPosixShell(binDir));
    script += QStringLiteral("export QT_QPA_PLATFORM_PLUGIN_PATH=%1\n")
                  .arg(quoteForPosixShell(binDir + QStringLiteral("/plugins")));
    script += QStringLiteral("exec %1 %2 %3")
                  .arg(quoteForPosixShell(appPath),
                       quoteForPosixShell(modeArgument),
                       quoteForPosixShell(requestFile));
    return {QStringLiteral("/bin/sh"), QStringLiteral("-c"), script};
}

QString tailOfText(const QString &text, int maxChars)
{
    const QString trimmed = text.trimmed();
    if (maxChars <= 0 || trimmed.size() <= maxChars)
        return trimmed;
    return QStringLiteral("…") + trimmed.right(maxChars);
}

bool hasElevatedPrivileges()
{
#ifdef Q_OS_WIN
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token))
        return false;
    TOKEN_ELEVATION elevation{};
    DWORD size = 0;
    const bool elevated = GetTokenInformation(
        token, TokenElevation, &elevation, sizeof(elevation), &size)
        && elevation.TokenIsElevated != 0;
    CloseHandle(token);
    return elevated;
#else
    return ::geteuid() == 0;
#endif
}

} // namespace PrivilegedProcessLauncher
