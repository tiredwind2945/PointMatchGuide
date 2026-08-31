#pragma once
#include <QObject>

/// Theme service regression independent of product startup, databases and protocols.
class ThemePreviewTest : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase();
    void cleanup();
    void resourcesAndDefaultSelection();
    void consolidatedResourceAliases();
    void unboundButtonOnlyRequestsTheme();
    void themeResources_data();
    void themeResources();
    void invalidPalette_data();
    void invalidPalette();
    void singlePassColorReplacement();
    void settingsAndBoundButtons();
    void invalidThemeDoesNotMutateApplication();
    void menuSmokeAndVisualCapture_data();
    void menuSmokeAndVisualCapture();
};
