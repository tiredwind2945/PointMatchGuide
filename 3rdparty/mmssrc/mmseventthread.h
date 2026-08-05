#ifndef MMSEVENTTHREAD_H
#define MMSEVENTTHREAD_H

#include <QObject>
#include <QThread>
#include <QMutex>

class MMSEventThread : public QThread
{
    Q_OBJECT
public:
    explicit MMSEventThread(QObject* parent = 0);
    bool IsStop();
    void SetStop(bool s);
signals:
    void DoEvent();
protected:
    virtual void run();
private:
    QMutex m_mutex;
    volatile bool m_stopFlag;
    int m_eventWait;
};

#endif // EVENTTHREAD_H
