#pragma once

#include <QDialog>

class QComboBox;
class QLineEdit;
class QCheckBox;

/// IEC 61850 协议配置弹窗（版本、MMS端口、GOOSE/SV发布开关）
class Protocol61850Dialog : public QDialog
{
    Q_OBJECT
public:
    explicit Protocol61850Dialog(QWidget *parent = nullptr);

    /// 协议版本（如 "Edition 2"）
    QString version() const;
    void setVersion(const QString &v);

    /// MMS 端口
    int mmsPort() const;
    void setMmsPort(int port);

    /// GOOSE / SV 发布开关
    bool gooseEnabled() const;
    void setGooseEnabled(bool on);
    bool svEnabled() const;
    void setSvEnabled(bool on);

private:
    QComboBox *m_versionCmb = nullptr;
    QLineEdit *m_portLe = nullptr;
    QCheckBox *m_gooseChk = nullptr;
    QCheckBox *m_svChk = nullptr;
};
