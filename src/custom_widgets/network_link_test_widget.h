#ifndef NETWORK_LINK_TEST_WIDGET_H
#define NETWORK_LINK_TEST_WIDGET_H

#include <QWidget>
#include <QStringList>

QT_BEGIN_NAMESPACE
namespace Ui {
class NetworkLinkTestWidget;
}
QT_END_NAMESPACE

class NetworkLinkTestWidget : public QWidget
{
    Q_OBJECT

public:
    explicit NetworkLinkTestWidget(QWidget *parent = nullptr);
    ~NetworkLinkTestWidget() override;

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
    Ui::NetworkLinkTestWidget *ui;
};

#endif // NETWORK_LINK_TEST_WIDGET_H
