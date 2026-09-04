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
private:
    void saveSnapshot(QWidget &widget, const QString &name);
    QString m_captureDir;
};
