#pragma once
#include <QObject>
#include <QString>
class QWidget;

/// Real Designer forms rendered without product controllers or protocol services.
class UiStyleTest : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase();
    void formSnapshots();
    void typographyAndEditors();
    void projectDetailsAndSmallWindow();
    void importLayout();
    void stepBarBounds();
    void wrappingLabelTextAndResize();
    void smallMainPages();
    void buttonRolesOnForms();
    void buttonRoleStates_data();
    void buttonRoleStates();
    void themesAcrossForms();
    void projectMenuIconsFollowTheme();
    void themedButtonStates();
    void darkReferenceImportStates();
    // 窗口状态切换放在最后，避免 offscreen 平台的异步状态事件影响表单几何回归。
    void windowChromeState();
private:
    void saveSnapshot(QWidget &widget, const QString &name);
    QString m_captureDir;
};
