#pragma once

#include <QDialog>
#include <QLineEdit>
#include <QComboBox>
#include <QTextEdit>
#include <QPushButton>

class QLabel;

class ProjectEditDialog : public QDialog
{
    Q_OBJECT
public:
    explicit ProjectEditDialog(QWidget *parent = nullptr);

    QString projectName() const;
    QString stationName() const;
    QString voltageLevel() const;
    QString description() const;
    QString scdFilePath() const { return m_scdPath; }

private slots:
    void onAccept();
    void onBrowseSCD();

private:
    void initUI();
    void fillFromScd(const QString &scdPath);

    QLineEdit  *m_editName       = nullptr;
    QLineEdit  *m_editStation    = nullptr;
    QComboBox  *m_cmbVoltage     = nullptr;
    QLineEdit  *m_editManufacturer = nullptr;
    QTextEdit  *m_editDesc       = nullptr;
    QLineEdit  *m_scdPathEdit    = nullptr;
    QPushButton *m_btnBrowseSCD  = nullptr;
    QLabel     *m_scdStatusLabel = nullptr;

    QString m_scdPath;
};
