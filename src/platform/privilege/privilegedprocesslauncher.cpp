#include "platform/privilege/privilegedprocesslauncher.h"

#include <QFileInfo>
#include <qglobal.h>

#ifdef Q_OS_UNIX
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
#ifdef Q_OS_UNIX
    return ::geteuid() == 0;
#else
    return false;
#endif
}

} // namespace PrivilegedProcessLauncher
