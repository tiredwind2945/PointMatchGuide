#ifndef NETWORK_LINK_TEST_WIDGET_H
#define NETWORK_LINK_TEST_WIDGET_H

#include <QWidget>
#include <QStringList>

QT_BEGIN_NAMESPACE
namespace Ui {
class Network_LinkTest_Widget;
}
QT_END_NAMESPACE

class Network_LinkTest_Widget : public QWidget
{
    Q_OBJECT

public:
    explicit Network_LinkTest_Widget(QWidget *parent = nullptr);
    ~Network_LinkTest_Widget() override;

    void setConnected(bool connected);
    void setMacAddress(const QString &macAddress);
    void setSpeedText(const QString &speedText);
    void setSendCount(qint64 count);
    void setRecvCount(qint64 count);
    void setTargetItems(const QStringList &items);
    void setTargetIp(const QString &ip);
    void appendLog(const QString &line);
    void clearLog();

signals:
    void testRequested(const QString &targetText, const QString &ipAddress);

private:
    Ui::Network_LinkTest_Widget *ui;
};

#endif // NETWORK_LINK_TEST_WIDGET_H
