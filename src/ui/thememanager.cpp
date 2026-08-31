#include "thememanager.h"
#include "themestyle.h"
#include "custom_widgets/themepreviewbutton.h"
#include <QApplication>
#include <QDebug>
#include <QSettings>

ThemeManager::ThemeManager(QApplication &application, QSettings &settings)
    : QObject(&application), m_application(application), m_settings(settings)
{
    setObjectName(QStringLiteral("app_theme_manager"));
    qRegisterMetaType<AppTheme>();
}

ThemeManager *ThemeManager::applicationInstance()
{
    return qApp ? qApp->findChild<ThemeManager *>(QStringLiteral("app_theme_manager"),
                                                Qt::FindDirectChildrenOnly) : nullptr;
}

bool ThemeManager::restore()
{
    const auto saved = appThemeFromId(m_settings.value("appearance/theme","standard").toString());
    return apply(saved.value_or(AppTheme::Standard),false);
}

bool ThemeManager::setTheme(AppTheme theme)
{
    return apply(theme,true);
}

bool ThemeManager::apply(AppTheme theme, bool remember)
{
    if (m_applied && theme == m_current && (!remember ||
        m_settings.value("appearance/theme").toString() == appThemeId(theme)))
        return true;
    QString error;
    const auto style = loadThemeStyle(theme,&error);
    if (!style) {
        qWarning().noquote() << error;
        emit themeChangeFailed(error);
        return false;
    }
    // One application sheet updates existing and future windows. No dialog-local copies.
    m_application.setPalette(style->palette);
    m_application.setStyleSheet(style->styleSheet);
    m_current = theme;
    m_applied = true;
    m_application.setProperty("appTheme",appThemeId(theme));
    if (remember) {
        m_settings.setValue("appearance/theme",appThemeId(theme));
        m_settings.sync();
        if (m_settings.status() != QSettings::NoError)
            emit themeChangeFailed(tr("主题已切换，但无法保存主题设置"));
    }
    emit themeChanged(theme);
    return true;
}

void ThemeManager::bind(ThemePreviewButton *button)
{
    if (!button) return;
    button->setCurrentTheme(m_current);
    connect(button,&ThemePreviewButton::themeRequested,this,[this,button](AppTheme theme) {
        if (!setTheme(theme)) button->setCurrentTheme(m_current);
    });
    connect(this,&ThemeManager::themeChanged,button,&ThemePreviewButton::setCurrentTheme);
}
