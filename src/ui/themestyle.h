#pragma once
#include "custom_widgets/apptheme.h"
#include <QByteArray>
#include <QPalette>

struct ThemeStyle
{
    QString styleSheet;
    QPalette palette;
};

// Empty paletteJson means the unmodified standard theme. Conversion is atomic:
// incomplete palettes fail instead of leaving stray standard-blue backgrounds.
std::optional<ThemeStyle> composeThemeStyle(const QString &standardStyle,
    const QByteArray &paletteJson, const QString &overrides, QString *error = nullptr);
std::optional<ThemeStyle> loadThemeStyle(AppTheme theme, QString *error = nullptr);
