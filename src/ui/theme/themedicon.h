#pragma once

#include <QIcon>
#include <QString>

class QPalette;

/// 将单色 SVG 按控件色板生成普通、悬停和禁用状态图标。
QIcon createThemedIcon(const QString &resourcePath, const QPalette &palette);
