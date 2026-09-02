#include "custom_widgets/apptheme.h"

QString appThemeId(AppTheme theme)
{
    switch (theme) {
    case AppTheme::Standard: return QStringLiteral("standard");
    case AppTheme::Light: return QStringLiteral("light");
    case AppTheme::Dark: return QStringLiteral("dark");
    }
    return {};
}

std::optional<AppTheme> appThemeFromId(const QString &id)
{
    for (const auto theme : {AppTheme::Standard,AppTheme::Light,AppTheme::Dark})
        if (id == appThemeId(theme)) return theme;
    return std::nullopt;
}
