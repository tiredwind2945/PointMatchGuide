#pragma once
#include <QMetaType>
#include <QString>
#include <optional>

// Presentation-only theme identity; persisted IDs never depend on translated labels.
enum class AppTheme { Standard, Light, Dark };
Q_DECLARE_METATYPE(AppTheme)
QString appThemeId(AppTheme theme);
std::optional<AppTheme> appThemeFromId(const QString &id);
