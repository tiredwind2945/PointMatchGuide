#pragma once
#include "custom_widgets/apptheme.h"
#include <QObject>

class QApplication;
class QSettings;
class ThemePreviewButton;

// App-lifetime UI service. Widgets emit requests; only this service applies/saves themes.
class ThemeManager : public QObject
{
    Q_OBJECT
public:
    ThemeManager(QApplication &application, QSettings &settings);
    static ThemeManager *applicationInstance();
    AppTheme currentTheme() const { return m_current; }
    bool restore();
    bool setTheme(AppTheme theme);
    void bind(ThemePreviewButton *button);
signals:
    void themeChanged(AppTheme theme);
    void themeChangeFailed(const QString &message);
private:
    bool apply(AppTheme theme, bool remember);
    QApplication &m_application;
    QSettings &m_settings;
    AppTheme m_current = AppTheme::Standard;
    bool m_applied = false;
};
